/*
 * valis2_reasm: rebuilds the game's programs from their sources and checks
 * them against the originals.
 *
 * The sources are the ones valis2_disasm writes to analysis/asm. Each is
 * assembled with vasm (Motorola syntax) into a program file in
 * analysis/build, which must be identical, byte for byte, to the program on
 * the disks: the .X or .Z file itself, or the unpacked contents of a packed
 * .A68 file. Before that, every 68000 encoding the decoder accepts goes
 * through the same text-and-back trip (see selftest.c).
 *
 * vasm is a development tool, provided locally: by default it is looked for
 * in third_party/vbcc/bin of the project, then in the PATH.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <io.h>
#include <windows.h>
#endif

#include "base/compiler.h"
#include "base/fs.h"
#include "base/log.h"
#include "common/process.h"
#include "game/programs.h"
#include "disk/disk_set.h"
#include "formats/human_exe.h"
#include "reasm/reasm.h"
#include "v2_version.h"

#define LOG_TAG "reasm"
#define LOG_FILE_NAME "valis2_reasm.log"
#define TOOL_NAME "valis2_reasm"
#define SOURCE_DIR "analysis/asm"
#define BUILD_DIR "analysis/build"
#if defined(_WIN32)
#define VASM_NAME "vasmm68k_mot.exe"
#else
#define VASM_NAME "vasmm68k_mot"
#endif
#define VASM_PROJECT_PATH "third_party/vbcc/bin/" VASM_NAME

enum { MAX_SELECTED = 16, MAX_DIFFERENCES_SHOWN = 8, MAX_MESSAGE_LINES = 20 };

typedef struct options {
    const char *rom_dir;
    const char *sources;
    const char *output;
    const char *vasm;
    const char *log_path;
    const char *selected[MAX_SELECTED];
    size_t selected_count;
    v2_log_level log_level;
    bool self_test;
    bool pause;
} options;

typedef enum parse_result { PARSE_OK, PARSE_EXIT, PARSE_ERROR } parse_result;

static void print_usage(void)
{
    printf("%s %s - program rebuilder\n"
           "\n"
           "Usage: " TOOL_NAME " [options] [ROM_DIRECTORY]\n"
           "\n"
           "Assembles the sources written by valis2_disasm with vasm, and checks that\n"
           "every rebuilt program is identical, byte for byte, to the original on the\n"
           "disks (unpacked for .A68 files). Before that, every 68000 encoding the\n"
           "decoder accepts is written as text and assembled back the same way.\n"
           "\n"
           "Without ROM_DIRECTORY, the images are taken from a \"rom\" directory found in the\n"
           "current directory, next to the executable or in one of its parents.\n"
           "\n"
           "  -s, --sources DIR  sources (default: " SOURCE_DIR " beside the rom directory)\n"
           "  -o, --output DIR   rebuilt programs and vasm messages (default:\n"
           "                     " BUILD_DIR " beside the rom directory)\n"
           "  --vasm FILE        vasm, Motorola syntax (default: " VASM_PROJECT_PATH "\n"
           "                     in the project, then " VASM_NAME " in the PATH)\n"
           "  --program NAME     rebuild this program only (can be repeated)\n"
           "  --no-self-test     skip the instruction set check\n"
           "  --no-pause         never wait for Enter before closing\n"
           "  --log FILE         log file (default: " LOG_FILE_NAME " next to the executable)\n"
           "  --log-level LEVEL  trace, debug, info, warn, error or off (default: info)\n"
           "  --version          show the version\n"
           "  --help             show this help\n"
           "\n"
           "Exit code: 0 when every program is identical, 1 otherwise, 2 for bad arguments.\n",
           V2_PROJECT_TITLE, V2_VERSION_STRING);
}

static parse_result parse_options(int argc, char **argv, options *opt)
{
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        const char *value = (i + 1 < argc) ? argv[i + 1] : NULL;

        if (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0) {
            print_usage();
            return PARSE_EXIT;
        } else if (strcmp(arg, "--version") == 0) {
            printf("%s %s\n", TOOL_NAME, V2_VERSION_STRING);
            return PARSE_EXIT;
        } else if (strcmp(arg, "--no-self-test") == 0) {
            opt->self_test = false;
        } else if (strcmp(arg, "--no-pause") == 0) {
            opt->pause = false;
        } else if (strcmp(arg, "-s") == 0 || strcmp(arg, "--sources") == 0 ||
                   strcmp(arg, "-o") == 0 || strcmp(arg, "--output") == 0 ||
                   strcmp(arg, "--vasm") == 0 || strcmp(arg, "--program") == 0 ||
                   strcmp(arg, "--log") == 0 || strcmp(arg, "--log-level") == 0) {
            if (value == NULL) {
                fprintf(stderr, "error: %s needs a value\n", arg);
                return PARSE_ERROR;
            }
            ++i;
            if (strcmp(arg, "-s") == 0 || strcmp(arg, "--sources") == 0) {
                opt->sources = value;
            } else if (strcmp(arg, "-o") == 0 || strcmp(arg, "--output") == 0) {
                opt->output = value;
            } else if (strcmp(arg, "--vasm") == 0) {
                opt->vasm = value;
            } else if (strcmp(arg, "--program") == 0) {
                if (game_program_find(value) == NULL) {
                    fprintf(stderr, "error: unknown program '%s'\n", value);
                    return PARSE_ERROR;
                }
                if (opt->selected_count == MAX_SELECTED) {
                    fprintf(stderr, "error: too many --program options\n");
                    return PARSE_ERROR;
                }
                opt->selected[opt->selected_count++] = value;
            } else if (strcmp(arg, "--log") == 0) {
                opt->log_path = value;
            } else if (!v2_log_parse_level(value, &opt->log_level)) {
                fprintf(stderr, "error: unknown log level '%s'\n", value);
                return PARSE_ERROR;
            }
        } else if (arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "error: unknown option '%s' (see --help)\n", arg);
            return PARSE_ERROR;
        } else if (opt->rom_dir == NULL) {
            opt->rom_dir = arg;
        } else {
            fprintf(stderr, "error: only one ROM directory can be given\n");
            return PARSE_ERROR;
        }
    }
    return PARSE_OK;
}

static void open_log(const options *opt)
{
    char path[V2_PATH_CAPACITY];
    char dir[V2_PATH_CAPACITY];

    if (opt->log_path != NULL) {
        snprintf(path, sizeof path, "%s", opt->log_path);
    } else if (!v2_fs_executable_dir(dir, sizeof dir) ||
               !v2_path_join(path, sizeof path, dir, LOG_FILE_NAME)) {
        snprintf(path, sizeof path, "%s", LOG_FILE_NAME);
    }
    v2_log_set_level(opt->log_level);
    if (!v2_log_open(path) && !v2_log_open(LOG_FILE_NAME)) {
        V2_LOGW(LOG_TAG, "cannot open a log file (tried '%s'), logging to stderr only", path);
    }
}

/* Absolute form of an option value, or the default path below the project directory. */
static void resolve_dir(char *out, size_t capacity, const char *value, const char *project,
                        const char *relative)
{
    if (value != NULL) {
        if (!v2_fs_absolute(value, out, capacity)) {
            snprintf(out, capacity, "%s", value);
        }
    } else if (!v2_path_join(out, capacity, project, relative)) {
        snprintf(out, capacity, "%s", relative);
    }
}

/*
 * vasm: the option, the project's third_party directory, near the executable,
 * then the PATH. Returns false when a given path names no file.
 */
static bool find_vasm(const options *opt, const char *project, char *out, size_t capacity)
{
    static const char *const relative[] = {"", "../", "../../", "../../../", "../../../../"};
    char dir[V2_PATH_CAPACITY];
    char candidate[V2_PATH_CAPACITY];

    if (opt->vasm != NULL) {
        if (!v2_fs_absolute(opt->vasm, out, capacity)) {
            snprintf(out, capacity, "%s", opt->vasm);
        }
        return v2_fs_is_file(out);
    }
    if (v2_path_join(out, capacity, project, VASM_PROJECT_PATH) && v2_fs_is_file(out)) {
        return true;
    }
    if (v2_fs_executable_dir(dir, sizeof dir)) {
        for (size_t i = 0; i < V2_ARRAY_COUNT(relative); ++i) {
            char base[V2_PATH_CAPACITY];

            if (v2_path_join(base, sizeof base, dir, relative[i]) &&
                v2_path_join(candidate, sizeof candidate, base, VASM_PROJECT_PATH) &&
                v2_fs_is_file(candidate)) {
                if (!v2_fs_absolute(candidate, out, capacity)) {
                    snprintf(out, capacity, "%s", candidate);
                }
                return true;
            }
        }
    }
    V2_LOGW(LOG_TAG, "vasm is not in the project (%s), looking for %s in the PATH",
            VASM_PROJECT_PATH, VASM_NAME);
    snprintf(out, capacity, "%s", VASM_NAME);
    return true;
}

bool reasm_assemble(const char *vasm, const char *source, const char *output,
                    const char *messages, const char *const *format_args,
                    unsigned *message_lines)
{
    const char *argv[16];
    size_t argc = 0;
    static const char *const common[] = {REASM_VASM_COMMON};
    char error[256];
    int code = 0;
    bool started;

    *message_lines = 0;
    argv[argc++] = vasm;
    for (size_t i = 0; i < V2_ARRAY_COUNT(common); ++i) {
        argv[argc++] = common[i];
    }
    for (size_t i = 0; format_args[i] != NULL && argc + 4 < V2_ARRAY_COUNT(argv); ++i) {
        argv[argc++] = format_args[i];
    }
    argv[argc++] = "-o";
    argv[argc++] = output;
    argv[argc++] = source;
    argv[argc] = NULL;
    (void)v2_fs_remove_file(output);
    started = tool_run_process(argv, messages, &code, error, sizeof error);
    if (!started) {
        V2_LOGE(LOG_TAG, "cannot run vasm: %s", error);
        return false;
    }
    {
        FILE *f = v2_fs_open(messages, "rb");
        char line[512];

        while (f != NULL && fgets(line, sizeof line, f) != NULL) {
            size_t n = strlen(line);

            while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
                line[--n] = '\0';
            }
            if (n == 0) {
                continue;
            }
            if (*message_lines < MAX_MESSAGE_LINES) {
                V2_LOGW(LOG_TAG, "vasm: %s", line);
            }
            ++*message_lines;
        }
        if (f != NULL) {
            fclose(f);
        }
        if (*message_lines > MAX_MESSAGE_LINES) {
            V2_LOGW(LOG_TAG, "vasm: ... %u lines in all, see %s", *message_lines, messages);
        }
        if (*message_lines == 0) {
            (void)v2_fs_remove_file(messages);
        }
    }
    if (code != 0) {
        V2_LOGE(LOG_TAG, "vasm failed on %s (exit code %d)", source, code);
        return false;
    }
    return true;
}

/* Where a file offset of a program lies, for the difference report. */
static void describe_offset(const game_program *p, const v2_exe_info *exe, size_t offset,
                            char *out, size_t capacity)
{
    const size_t header = exe->format == V2_EXE_X ? V2_EXE_X_HEADER_SIZE : V2_EXE_Z_HEADER_SIZE;
    const size_t sections = header + exe->text_size + exe->data_size;
    const uint32_t base = exe->format == V2_EXE_X ? p->analysis_base : exe->base;

    if (offset < header) {
        snprintf(out, capacity, "header +$%zX", offset);
    } else if (offset < sections) {
        snprintf(out, capacity, "%s $%06X",
                 offset < header + exe->text_size ? "text" : "data",
                 (unsigned)(base + (offset - header)));
    } else if (exe->format == V2_EXE_X && offset < sections + exe->reloc_size) {
        snprintf(out, capacity, "relocation table +$%zX", offset - sections);
    } else {
        snprintf(out, capacity, "file offset $%zX", offset);
    }
}

static bool compare(const game_program *p, const uint8_t *original, size_t original_size,
                    const uint8_t *rebuilt, size_t rebuilt_size)
{
    v2_exe_info exe;
    size_t differing = 0;
    size_t shown = 0;
    const size_t common = original_size < rebuilt_size ? original_size : rebuilt_size;

    memset(&exe, 0, sizeof exe);
    (void)v2_exe_parse(original, original_size, &exe);
    for (size_t i = 0; i < common; ++i) {
        if (original[i] == rebuilt[i]) {
            continue;
        }
        ++differing;
        if (shown < MAX_DIFFERENCES_SHOWN) {
            char where[64];

            describe_offset(p, &exe, i, where, sizeof where);
            V2_LOGW(LOG_TAG, "%s: offset $%06zX (%s): $%02X in the original, $%02X rebuilt",
                    p->name, i, where, original[i], rebuilt[i]);
            ++shown;
        }
    }
    if (original_size != rebuilt_size) {
        V2_LOGW(LOG_TAG, "%s: %zu bytes rebuilt, %zu in the original", p->name, rebuilt_size,
                original_size);
    }
    if (differing > 0) {
        V2_LOGW(LOG_TAG, "%s: %zu differing bytes", p->name, differing);
    }
    return differing == 0 && original_size == rebuilt_size;
}

typedef enum outcome { OUTCOME_IDENTICAL, OUTCOME_DIFFERENT, OUTCOME_FAILED } outcome;

static outcome rebuild(const game_program *p, const v2_disk_set *set, const char *vasm,
                       const char *sources, const char *output)
{
    static const char *const z_args[] = {"-Fbin", NULL};
    static const char *const x_args[] = {"-nosym", "-Fxfile", NULL};
    char source[V2_PATH_CAPACITY];
    char rebuilt_path[V2_PATH_CAPACITY];
    char messages[V2_PATH_CAPACITY];
    char name[64];
    char error[160];
    uint8_t *original = NULL;
    size_t original_size = 0;
    uint8_t *rebuilt = NULL;
    size_t rebuilt_size = 0;
    unsigned lines = 0;
    v2_exe_format format;
    outcome result = OUTCOME_FAILED;

    snprintf(name, sizeof name, "%s.s", p->name);
    if (!v2_path_join(source, sizeof source, sources, name) || !v2_fs_is_file(source)) {
        V2_LOGE(LOG_TAG, "%s: no source %s (run valis2_disasm first)", p->name, source);
        return OUTCOME_FAILED;
    }
    if (!game_program_read(p, set, &original, &original_size, error, sizeof error)) {
        V2_LOGE(LOG_TAG, "%s: cannot read the original: %s", p->name, error);
        return OUTCOME_FAILED;
    }
    format = v2_exe_detect(original, original_size);
    if (format == V2_EXE_UNKNOWN) {
        V2_LOGE(LOG_TAG, "%s: the original is not a program file", p->name);
        free(original);
        return OUTCOME_FAILED;
    }
    snprintf(name, sizeof name, "%s.%s", p->name, format == V2_EXE_X ? "X" : "Z");
    if (!v2_path_join(rebuilt_path, sizeof rebuilt_path, output, name)) {
        free(original);
        return OUTCOME_FAILED;
    }
    snprintf(name, sizeof name, "%s.vasm.txt", p->name);
    if (!v2_path_join(messages, sizeof messages, output, name)) {
        free(original);
        return OUTCOME_FAILED;
    }
    if (reasm_assemble(vasm, source, rebuilt_path, messages, format == V2_EXE_X ? x_args : z_args,
                       &lines)) {
        if (!v2_fs_read_file(rebuilt_path, 64u * 1024 * 1024, &rebuilt, &rebuilt_size)) {
            V2_LOGE(LOG_TAG, "%s: cannot read %s: %s", p->name, rebuilt_path, strerror(errno));
        } else if (compare(p, original, original_size, rebuilt, rebuilt_size)) {
            result = OUTCOME_IDENTICAL;
        } else {
            result = OUTCOME_DIFFERENT;
        }
    }
    switch (result) {
    case OUTCOME_IDENTICAL:
        V2_LOGI(LOG_TAG, "%-8s identical: %s, %zu bytes%s", p->name, rebuilt_path, rebuilt_size,
                game_program_packed(p) ? " (unpacked .A68)" : "");
        break;
    case OUTCOME_DIFFERENT:
        V2_LOGE(LOG_TAG, "%-8s DIFFERENT from the original: %s", p->name, rebuilt_path);
        break;
    case OUTCOME_FAILED:
        V2_LOGE(LOG_TAG, "%-8s not rebuilt", p->name);
        break;
    }
    if (lines > 0 && result == OUTCOME_IDENTICAL) {
        V2_LOGW(LOG_TAG, "%s: vasm printed %u line%s (see %s)", p->name, lines,
                lines == 1 ? "" : "s", messages);
    }
    free(original);
    free(rebuilt);
    return result;
}

static bool selected(const options *opt, const game_program *p)
{
    if (opt->selected_count == 0) {
        return true;
    }
    for (size_t i = 0; i < opt->selected_count; ++i) {
        if (game_program_find(opt->selected[i]) == p) {
            return true;
        }
    }
    return false;
}

static int run(int argc, char **argv, bool *pause)
{
    options opt;
    char rom_dir[V2_PATH_CAPACITY];
    char project[V2_PATH_CAPACITY];
    char sources[V2_PATH_CAPACITY];
    char output[V2_PATH_CAPACITY];
    char vasm[V2_PATH_CAPACITY];
    v2_disk_set *set = NULL;
    unsigned identical = 0;
    unsigned checked = 0;
    unsigned warnings = 0;
    int code = 0;

    memset(&opt, 0, sizeof opt);
    opt.log_level = V2_LOG_INFO;
    opt.self_test = true;
    opt.pause = true;
    switch (parse_options(argc, argv, &opt)) {
    case PARSE_EXIT:
        *pause = false;
        return 0;
    case PARSE_ERROR:
        *pause = false;
        return 2;
    case PARSE_OK:
        break;
    }
    *pause = opt.pause;

    open_log(&opt);
    V2_LOGI(LOG_TAG, "%s %s (%s build, %s)", TOOL_NAME, V2_VERSION_STRING, V2_BUILD_TYPE,
            V2_COMPILER_NAME);
    if (opt.rom_dir != NULL) {
        if (!v2_fs_absolute(opt.rom_dir, rom_dir, sizeof rom_dir)) {
            snprintf(rom_dir, sizeof rom_dir, "%s", opt.rom_dir);
        }
    } else if (!v2_disk_set_find_rom_dir(rom_dir, sizeof rom_dir)) {
        V2_LOGE(LOG_TAG, "no \"rom\" directory found in the current directory or near the "
                         "executable; give the directory of the disk images as argument");
        v2_log_close();
        return 1;
    }
    if (!v2_path_parent(project, sizeof project, rom_dir)) {
        snprintf(project, sizeof project, ".");
    }
    resolve_dir(sources, sizeof sources, opt.sources, project, SOURCE_DIR);
    resolve_dir(output, sizeof output, opt.output, project, BUILD_DIR);
    V2_LOGI(LOG_TAG, "input directory: %s", rom_dir);
    V2_LOGI(LOG_TAG, "sources: %s", sources);
    V2_LOGI(LOG_TAG, "output directory: %s", output);

    set = calloc(1, sizeof *set);
    if (set == NULL) {
        V2_LOGE(LOG_TAG, "out of memory");
        v2_log_close();
        return 1;
    }
    if (v2_disk_set_open_dir(set, rom_dir) == 0) {
        V2_LOGE(LOG_TAG, "no readable disk image in %s", rom_dir);
        code = 1;
        goto done;
    }
    for (size_t i = 0; i < set->count; ++i) {
        warnings += set->disks[i].mounted ? 0u : 1u;
    }
    if (!find_vasm(&opt, project, vasm, sizeof vasm)) {
        V2_LOGE(LOG_TAG, "vasm not found: %s", vasm);
        code = 1;
        goto done;
    }
    V2_LOGI(LOG_TAG, "vasm: %s", vasm);
    if (!v2_fs_make_dirs(output)) {
        V2_LOGE(LOG_TAG, "cannot create the output directory %s: %s", output, strerror(errno));
        code = 1;
        goto done;
    }

    if (opt.self_test) {
        unsigned instructions = 0;

        if (selftest_run(vasm, output, &instructions)) {
            V2_LOGI(LOG_TAG, "instruction set: %u encodings, all assembled back identically",
                    instructions);
        } else {
            V2_LOGE(LOG_TAG, "instruction set: vasm does not give back every encoding (%u "
                             "checked)",
                    instructions);
            code = 1;
        }
    }

    for (size_t i = 0; i < game_program_count(); ++i) {
        const game_program *p = game_program_at(i);

        if (!selected(&opt, p)) {
            continue;
        }
        ++checked;
        if (rebuild(p, set, vasm, sources, output) == OUTCOME_IDENTICAL) {
            ++identical;
        } else {
            code = 1;
        }
    }
    if (identical == checked) {
        V2_LOGI(LOG_TAG, "%u of %u programs rebuilt identical to the originals", identical,
                checked);
    } else {
        V2_LOGE(LOG_TAG, "%u of %u programs rebuilt identical to the originals", identical,
                checked);
    }
    if (warnings > 0) {
        V2_LOGW(LOG_TAG, "%u disk image%s not mounted", warnings, warnings == 1 ? "" : "s");
    }

done:
    v2_disk_set_close(set);
    free(set);
    V2_LOGI(LOG_TAG, "exit code %d", code);
    v2_log_close();
    return code;
}

#if defined(_WIN32)

/* True when the console window belongs to this process alone (started by a double click). */
static bool owns_console(void)
{
    DWORD processes[2];

    return GetConsoleProcessList(processes, 2) == 1 && _isatty(_fileno(stdin));
}

int wmain(int argc, wchar_t **wide_argv);

int wmain(int argc, wchar_t **wide_argv)
{
    char **argv = calloc((size_t)argc + 1, sizeof *argv);
    const UINT previous_code_page = GetConsoleOutputCP();
    bool pause = false;
    int code;

    if (argv == NULL) {
        return 1;
    }
    for (int i = 0; i < argc; ++i) {
        argv[i] = v2_fs_utf8_from_wide(wide_argv[i]);
        if (argv[i] == NULL) {
            fprintf(stderr, "error: argument %d is not valid text\n", i);
            return 2;
        }
    }
    SetConsoleOutputCP(CP_UTF8);
    code = run(argc, argv, &pause);
    if (pause && owns_console()) {
        fputs("\nPress Enter to close this window.\n", stderr);
        (void)getchar();
    }
    if (previous_code_page != 0) {
        SetConsoleOutputCP(previous_code_page);
    }
    for (int i = 0; i < argc; ++i) {
        free(argv[i]);
    }
    free(argv);
    return code;
}

#else

int main(int argc, char **argv)
{
    bool pause = false;

    return run(argc, argv, &pause);
}

#endif
