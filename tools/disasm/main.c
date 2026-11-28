/*
 * valis2_disasm: disassembles and analyses the game's 68000 programs.
 *
 * Without arguments the tool reads the disk images of the "rom" directory
 * (found in the current directory, next to the executable or in one of its
 * parents) and writes its results to an "analysis" directory beside it:
 *
 *   report.txt      what the programs use: system calls, vectors, registers...
 *   events.tsv      every analysis event, one per line
 *   symbols.tsv     every label of every program
 *   NAME.lst        annotated disassembly of each program
 *   asm/NAME.s      reassemblable source of each program (vasm, Motorola syntax)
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
#include "disasm/disasm.h"
#include "disk/disk_set.h"
#include "v2_version.h"

#define LOG_TAG "disasm"
#define LOG_FILE_NAME "valis2_disasm.log"
#define TOOL_NAME "valis2_disasm"
#define HINTS_PATH "tools/disasm/valis2.hints"
#define SOURCE_DIR "asm"

enum { MAX_COVERAGE = 32 };

typedef struct options {
    const char *rom_dir;
    const char *output;
    const char *hints;
    const char *log_path;
    v2_log_level log_level;
    bool speculate;
    bool sources;
    bool pause;
    const char *raw_path; /* --raw: linear disassembly of a memory image */
    uint32_t raw_base;
    uint32_t raw_start;
    uint32_t raw_end;
    const char *coverage[MAX_COVERAGE]; /* --coverage: execution traces */
    unsigned coverage_count;
} options;

typedef enum parse_result { PARSE_OK, PARSE_EXIT, PARSE_ERROR } parse_result;

static void print_usage(void)
{
    printf("%s %s - 68000 program analyser\n"
           "\n"
           "Usage: " TOOL_NAME " [options] [ROM_DIRECTORY]\n"
           "\n"
           "Disassembles the game's programs (VBOOT, GLANG, SND_XDRV, VAL1 and the overlays)\n"
           "straight from the disk images, follows their control flow, and reports the\n"
           "system calls, exception vectors and hardware registers they use. Also writes a\n"
           "reassemblable source of each program (see valis2_reasm).\n"
           "\n"
           "Without ROM_DIRECTORY, the images are taken from a \"rom\" directory found in the\n"
           "current directory, next to the executable or in one of its parents.\n"
           "\n"
           "  -o, --output DIR   output directory (default: \"analysis\" beside the rom\n"
           "                     directory); the sources go to its \"" SOURCE_DIR "\" subdirectory\n"
           "  --hints FILE       analysis hints (default: " HINTS_PATH " in the\n"
           "                     project, when found)\n"
           "  --no-speculate     follow proven control flow only (no code pointer search)\n"
           "  --no-sources       do not write the reassemblable sources\n"
           "  --no-pause         never wait for Enter before closing\n"
           "  --coverage TRACE   also read an execution trace of valis2 (repeatable) and\n"
           "                     write coverage.txt (what ran of what the analysis found)\n"
           "                     and codemap.tsv (the reference code map)\n"
           "  --log FILE         log file (default: " LOG_FILE_NAME " next to the executable)\n"
           "  --log-level LEVEL  trace, debug, info, warn, error or off (default: info)\n"
           "  --raw FILE BASE START END\n"
           "                     instead: disassemble a memory image (FILE holds the bytes\n"
           "                     from address BASE) linearly from START to END, hexadecimal\n"
           "                     addresses, to the standard output\n"
           "  --version          show the version\n"
           "  --help             show this help\n",
           V2_PROJECT_TITLE, V2_VERSION_STRING);
}

/* --raw: linear disassembly of a memory image; returns the exit code. */
static int disassemble_raw(const options *opt)
{
    uint8_t *data = NULL;
    size_t size = 0;
    uint32_t pc = opt->raw_start;

    if (!v2_fs_read_file(opt->raw_path, 64u * 1024u * 1024u, &data, &size)) {
        fprintf(stderr, "error: cannot read %s\n", opt->raw_path);
        return 1;
    }
    while (pc < opt->raw_end && pc >= opt->raw_base && pc - opt->raw_base < size) {
        const size_t offset = pc - opt->raw_base;
        v2_m68k_insn insn;
        char text[160];
        char bytes[32];
        size_t length = 0;

        v2_m68k_decode(data + offset, size - offset, pc, &insn);
        for (unsigned i = 0; i < insn.length && offset + i < size && length + 3 < sizeof bytes;
             i += 2) {
            length += (size_t)snprintf(bytes + length, sizeof bytes - length, "%02X%02X ",
                                       data[offset + i], data[offset + i + 1]);
        }
        if (insn.mnemonic == V2_OP_INVALID) {
            snprintf(text, sizeof text, "dc.w $%02X%02X", data[offset], data[offset + 1]);
        } else {
            v2_m68k_format(&insn, text, sizeof text, NULL, NULL);
        }
        printf("%06X  %-24s %s\n", pc, bytes, text);
        pc += insn.length;
    }
    free(data);
    return 0;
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
        } else if (strcmp(arg, "--no-speculate") == 0) {
            opt->speculate = false;
        } else if (strcmp(arg, "--no-sources") == 0) {
            opt->sources = false;
        } else if (strcmp(arg, "--no-pause") == 0) {
            opt->pause = false;
        } else if (strcmp(arg, "--raw") == 0) {
            if (i + 4 >= argc) {
                fprintf(stderr, "error: --raw needs FILE BASE START END\n");
                return PARSE_ERROR;
            }
            opt->raw_path = argv[i + 1];
            opt->raw_base = (uint32_t)strtoul(argv[i + 2], NULL, 16);
            opt->raw_start = (uint32_t)strtoul(argv[i + 3], NULL, 16);
            opt->raw_end = (uint32_t)strtoul(argv[i + 4], NULL, 16);
            i += 4;
        } else if (strcmp(arg, "-o") == 0 || strcmp(arg, "--output") == 0 ||
                   strcmp(arg, "--hints") == 0 || strcmp(arg, "--log") == 0 ||
                   strcmp(arg, "--log-level") == 0 || strcmp(arg, "--coverage") == 0) {
            if (value == NULL) {
                fprintf(stderr, "error: %s needs a value\n", arg);
                return PARSE_ERROR;
            }
            ++i;
            if (strcmp(arg, "--coverage") == 0) {
                if (opt->coverage_count == MAX_COVERAGE) {
                    fprintf(stderr, "error: at most %d traces\n", MAX_COVERAGE);
                    return PARSE_ERROR;
                }
                opt->coverage[opt->coverage_count++] = value;
            } else if (strcmp(arg, "--log") == 0) {
                opt->log_path = value;
            } else if (strcmp(arg, "--hints") == 0) {
                opt->hints = value;
            } else if (strcmp(arg, "--log-level") == 0) {
                if (!v2_log_parse_level(value, &opt->log_level)) {
                    fprintf(stderr, "error: unknown log level '%s'\n", value);
                    return PARSE_ERROR;
                }
            } else {
                opt->output = value;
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

/* Reassemblable sources, in the asm subdirectory of the output directory. */
static bool write_sources(const analysis *a, const char *output, unsigned *warnings)
{
    char dir[V2_PATH_CAPACITY];
    char path[V2_PATH_CAPACITY];
    unsigned written = 0;
    unsigned problems = 0;
    bool ok = true;

    if (!v2_path_join(dir, sizeof dir, output, SOURCE_DIR) || !v2_fs_make_dirs(dir)) {
        V2_LOGE(LOG_TAG, "cannot create the source directory %s: %s", dir, strerror(errno));
        return false;
    }
    for (size_t i = 0; i < a->module_count; ++i) {
        char name[MODULE_NAME_CAPACITY + 8];
        unsigned module_problems = 0;

        if (!a->modules[i].present) {
            continue;
        }
        snprintf(name, sizeof name, "%s.s", a->modules[i].name);
        if (!v2_path_join(path, sizeof path, dir, name) ||
            !source_write(a, i, path, &module_problems)) {
            V2_LOGE(LOG_TAG, "cannot write %s: %s", path, strerror(errno));
            ok = false;
            continue;
        }
        ++written;
        problems += module_problems;
    }
    *warnings += problems;
    V2_LOGI(LOG_TAG, "sources: %u written to %s, %u problem%s", written, dir, problems,
            problems == 1 ? "" : "s");
    return ok;
}

static bool write_outputs(const analysis *a, const v2_disk_set *set, const char *output)
{
    char path[V2_PATH_CAPACITY];
    bool ok = true;

    for (size_t i = 0; i < a->module_count; ++i) {
        char name[MODULE_NAME_CAPACITY + 8];

        if (!a->modules[i].present) {
            continue;
        }
        snprintf(name, sizeof name, "%s.lst", a->modules[i].name);
        if (!v2_path_join(path, sizeof path, output, name) || !listing_write(a, i, path)) {
            V2_LOGE(LOG_TAG, "cannot write %s: %s", path, strerror(errno));
            ok = false;
        }
    }
    if (!v2_path_join(path, sizeof path, output, "symbols.tsv") ||
        !listing_write_symbols(a, path)) {
        V2_LOGE(LOG_TAG, "cannot write %s: %s", path, strerror(errno));
        ok = false;
    }
    if (!v2_path_join(path, sizeof path, output, "events.tsv") || !report_write_events(a, path)) {
        V2_LOGE(LOG_TAG, "cannot write %s: %s", path, strerror(errno));
        ok = false;
    }
    if (!v2_path_join(path, sizeof path, output, "report.txt") || !report_write(a, set, path)) {
        V2_LOGE(LOG_TAG, "cannot write %s: %s", path, strerror(errno));
        ok = false;
    } else {
        V2_LOGI(LOG_TAG, "report: %s", path);
    }
    return ok;
}

/* --coverage: reads the traces, writes coverage.txt and codemap.tsv. */
static bool write_coverage(analysis *a, const options *opt, const char *output, unsigned *warnings)
{
    coverage_input input;
    char path[V2_PATH_CAPACITY];
    bool ok = true;

    memset(&input, 0, sizeof input);
    for (unsigned i = 0; i < opt->coverage_count; ++i) {
        if (!coverage_read(a, opt->coverage[i], &input)) {
            V2_LOGW(LOG_TAG, "cannot read the trace %s: %s", opt->coverage[i], strerror(errno));
            ++*warnings;
        }
    }
    V2_LOGI(LOG_TAG, "traces: %u read, %u executed addresses (%u of unknown programs, %u outside "
                     "their program)",
            input.files, input.lines, input.unknown, input.outside);
    if (!v2_path_join(path, sizeof path, output, "coverage.txt") ||
        !coverage_write_report(a, &input, path)) {
        V2_LOGE(LOG_TAG, "cannot write %s: %s", path, strerror(errno));
        ok = false;
    } else {
        V2_LOGI(LOG_TAG, "coverage report: %s", path);
    }
    if (!v2_path_join(path, sizeof path, output, "codemap.tsv") || !coverage_write_map(a, path)) {
        V2_LOGE(LOG_TAG, "cannot write %s: %s", path, strerror(errno));
        ok = false;
    } else {
        V2_LOGI(LOG_TAG, "code map: %s", path);
    }
    return ok;
}

static void load_hints(analysis *a, const options *opt, const char *rom_dir)
{
    char path[V2_PATH_CAPACITY];
    char project[V2_PATH_CAPACITY];
    unsigned applied = 0;

    if (opt->hints != NULL) {
        snprintf(path, sizeof path, "%s", opt->hints);
    } else if (!v2_path_parent(project, sizeof project, rom_dir) ||
               !v2_path_join(path, sizeof path, project, HINTS_PATH) || !v2_fs_is_file(path)) {
        V2_LOGI(LOG_TAG, "no hints file");
        return;
    }
    if (!modules_read_hints(a, path, &applied)) {
        V2_LOGW(LOG_TAG, "cannot read the hints file %s: %s", path, strerror(errno));
        return;
    }
    V2_LOGI(LOG_TAG, "hints: %s (%u applied)", path, applied);
}

static int run(int argc, char **argv, bool *pause)
{
    options opt;
    char rom_dir[V2_PATH_CAPACITY];
    char output[V2_PATH_CAPACITY];
    char parent[V2_PATH_CAPACITY];
    v2_disk_set *set = NULL;
    analysis *a = NULL;
    size_t mounted;
    size_t loaded;
    int code = 0;
    unsigned warnings = 0;

    memset(&opt, 0, sizeof opt);
    opt.log_level = V2_LOG_INFO;
    opt.speculate = true;
    opt.sources = true;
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
    if (opt.raw_path != NULL) {
        *pause = false;
        return disassemble_raw(&opt);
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
    V2_LOGI(LOG_TAG, "input directory: %s", rom_dir);

    set = calloc(1, sizeof *set);
    a = calloc(1, sizeof *a);
    if (set == NULL || a == NULL) {
        V2_LOGE(LOG_TAG, "out of memory");
        free(set);
        free(a);
        v2_log_close();
        return 1;
    }
    mounted = v2_disk_set_open_dir(set, rom_dir);
    for (size_t i = 0; i < set->count; ++i) {
        const v2_game_disk *d = &set->disks[i];

        if (d->mounted) {
            V2_LOGI(LOG_TAG, "disk %u: %s%s", d->number, v2_path_file_name(d->path),
                    d->numbered_by_position ? " (no DISKNO.TXT, numbered by position)" : "");
        } else {
            ++warnings;
        }
    }
    if (mounted == 0) {
        V2_LOGE(LOG_TAG, "no readable disk image in %s", rom_dir);
        code = 1;
        goto done;
    }

    a->speculate = opt.speculate;
    loaded = modules_load(a, set);
    for (size_t i = 0; i < a->module_count; ++i) {
        warnings += a->modules[i].present ? 0u : 1u;
    }
    if (loaded == 0) {
        V2_LOGE(LOG_TAG, "none of the game's programs could be read");
        code = 1;
        goto done;
    }
    load_hints(a, &opt, rom_dir);
    analyze_all(a);
    modules_apply_names(a);

    if (opt.output != NULL) {
        if (!v2_fs_absolute(opt.output, output, sizeof output)) {
            snprintf(output, sizeof output, "%s", opt.output);
        }
    } else if (!v2_path_parent(parent, sizeof parent, rom_dir) ||
               !v2_path_join(output, sizeof output, parent, "analysis")) {
        snprintf(output, sizeof output, "analysis");
    }
    if (!v2_fs_make_dirs(output)) {
        V2_LOGE(LOG_TAG, "cannot create the output directory %s: %s", output, strerror(errno));
        code = 1;
        goto done;
    }
    V2_LOGI(LOG_TAG, "output directory: %s", output);
    if (!write_outputs(a, set, output)) {
        code = 1;
    }
    if (opt.sources && !write_sources(a, output, &warnings)) {
        code = 1;
    }
    if (opt.coverage_count != 0 && !write_coverage(a, &opt, output, &warnings)) {
        code = 1;
    }
    {
        unsigned counts[CONF_LEVELS] = {0};

        for (size_t i = 0; i < a->module_count; ++i) {
            for (unsigned level = 0; level < CONF_LEVELS; ++level) {
                counts[level] += a->modules[i].insns[level];
            }
        }
        V2_LOGI(LOG_TAG,
                "%zu programs analysed: %u instructions proven, %u through guessed tables, %u "
                "through code pointers; %zu events",
                loaded, counts[CONF_PROVEN], counts[CONF_TABLE], counts[CONF_POINTER],
                a->event_count);
    }
    V2_LOGI(LOG_TAG, "%u warning%s", warnings, warnings == 1 ? "" : "s");

done:
    modules_free(a);
    v2_disk_set_close(set);
    free(a);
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
