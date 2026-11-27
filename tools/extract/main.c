/*
 * valis2_extract: lists and extracts the contents of the game's disk images.
 *
 * Without arguments the tool looks for a "rom" directory in the current
 * directory, then next to the executable and in its parent directories, and
 * writes to an "extracted" directory beside it.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* localtime_r */
#endif

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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
#include "disk/disk_set.h"
#include "extract/extract.h"
#include "extract/inventory.h"
#include "v2_version.h"

#define LOG_TAG "extract"
#define LOG_FILE_NAME "valis2_extract.log"
#define TOOL_NAME "valis2_extract"

enum { MAX_ARGUMENTS = 64, MAX_IMAGES = 64 };

typedef struct options {
    const char *inputs[MAX_ARGUMENTS];
    size_t input_count;
    const char *output;
    const char *log_path;
    v2_log_level log_level;
    bool list_only;
    bool recover;
    bool pause;
} options;

typedef enum parse_result { PARSE_OK, PARSE_EXIT, PARSE_ERROR } parse_result;

typedef struct image_list {
    char paths[MAX_IMAGES][V2_PATH_CAPACITY];
    size_t count;
    bool overflow;
} image_list;

static void print_usage(void)
{
    printf("%s %s - disk image extractor\n"
           "\n"
           "Usage: " TOOL_NAME " [options] [IMAGE|DIRECTORY]...\n"
           "\n"
           "Lists and extracts every file of the game's disk images (.dim or .xdf), decodes\n"
           "the packed .A68 files, converts the Shift-JIS texts to UTF-8, recovers deleted\n"
           "files and writes an inventory with CRC32 and SHA-1 fingerprints.\n"
           "\n"
           "Without IMAGE or DIRECTORY, the images are taken from a \"rom\" directory found in\n"
           "the current directory, next to the executable or in one of its parents.\n"
           "\n"
           "  -o, --output DIR   output directory (default: \"extracted\" beside the rom\n"
           "                     directory, or in the current directory)\n"
           "  --list             print the contents, write nothing\n"
           "  --no-recover       skip deleted files and free space\n"
           "  --no-pause         never wait for Enter before closing\n"
           "  --log FILE         log file (default: " LOG_FILE_NAME " next to the executable)\n"
           "  --log-level LEVEL  trace, debug, info, warn, error or off (default: info)\n"
           "  --version          show the version\n"
           "  --help             show this help\n",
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
        } else if (strcmp(arg, "--list") == 0) {
            opt->list_only = true;
        } else if (strcmp(arg, "--no-recover") == 0) {
            opt->recover = false;
        } else if (strcmp(arg, "--no-pause") == 0) {
            opt->pause = false;
        } else if (strcmp(arg, "-o") == 0 || strcmp(arg, "--output") == 0 ||
                   strcmp(arg, "--log") == 0 || strcmp(arg, "--log-level") == 0) {
            if (value == NULL) {
                fprintf(stderr, "error: %s needs a value\n", arg);
                return PARSE_ERROR;
            }
            ++i;
            if (strcmp(arg, "--log") == 0) {
                opt->log_path = value;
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
        } else {
            if (opt->input_count == MAX_ARGUMENTS) {
                fprintf(stderr, "error: too many inputs\n");
                return PARSE_ERROR;
            }
            opt->inputs[opt->input_count++] = arg;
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

static bool add_image(image_list *list, const char *path)
{
    if (list->count == MAX_IMAGES) {
        list->overflow = true;
        return false;
    }
    snprintf(list->paths[list->count++], V2_PATH_CAPACITY, "%s", path);
    return true;
}

static int ascii_lower(int c)
{
    return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
}

static bool is_image_name(const char *name)
{
    const size_t length = strlen(name);
    const char *ext = name + (length >= 4 ? length - 4 : length);
    char lower[5] = {0};

    for (size_t i = 0; i < 4 && ext[i] != '\0'; ++i) {
        lower[i] = (char)ascii_lower((unsigned char)ext[i]);
    }
    return length > 4 && (strcmp(lower, ".dim") == 0 || strcmp(lower, ".xdf") == 0);
}

typedef struct dir_scan {
    char names[MAX_IMAGES][256];
    size_t count;
    bool overflow;
} dir_scan;

static bool collect_name(void *context, const char *name, bool is_dir)
{
    dir_scan *scan = context;

    if (is_dir || !is_image_name(name)) {
        return true;
    }
    if (scan->count == MAX_IMAGES) {
        scan->overflow = true;
        return false;
    }
    snprintf(scan->names[scan->count++], sizeof scan->names[0], "%s", name);
    return true;
}

static int compare_names(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

static bool add_directory(image_list *list, const char *dir)
{
    dir_scan *scan = calloc(1, sizeof *scan);
    bool ok;

    if (scan == NULL) {
        return false;
    }
    ok = v2_fs_list_dir(dir, collect_name, scan);
    if (!ok) {
        V2_LOGE(LOG_TAG, "cannot list %s: %s", dir, strerror(errno));
    } else {
        qsort(scan->names, scan->count, sizeof scan->names[0], compare_names);
        if (scan->count == 0) {
            V2_LOGW(LOG_TAG, "no .dim or .xdf image in %s", dir);
        }
        for (size_t i = 0; i < scan->count; ++i) {
            char path[V2_PATH_CAPACITY];

            if (v2_path_join(path, sizeof path, dir, scan->names[i])) {
                add_image(list, path);
            }
        }
        list->overflow = list->overflow || scan->overflow;
    }
    free(scan);
    return ok;
}

/* Finds the default "rom" directory; also proposes the default output directory beside it. */
static bool find_rom_dir(char *rom, size_t rom_capacity, char *output, size_t output_capacity)
{
    char parent[V2_PATH_CAPACITY];

    return v2_disk_set_find_rom_dir(rom, rom_capacity) &&
           v2_path_parent(parent, sizeof parent, rom) &&
           v2_path_join(output, output_capacity, parent, "extracted");
}

static void local_time_text(char *out, size_t capacity)
{
    const time_t now = time(NULL);
    struct tm local;

#if defined(_WIN32)
    const bool ok = localtime_s(&local, &now) == 0;
#else
    const bool ok = localtime_r(&now, &local) != NULL;
#endif
    if (!ok || strftime(out, capacity, "%Y-%m-%d %H:%M:%S", &local) == 0) {
        snprintf(out, capacity, "unknown");
    }
}

static int run(int argc, char **argv, bool *pause)
{
    options opt;
    image_list *images = NULL;
    inventory inv;
    extract_source *sources = NULL;
    extract_options extract;
    char rom_dir[V2_PATH_CAPACITY] = "";
    char default_output[V2_PATH_CAPACITY] = "";
    char output[V2_PATH_CAPACITY] = "";
    size_t readable = 0;
    int code = 0;

    memset(&opt, 0, sizeof opt);
    opt.log_level = V2_LOG_INFO;
    opt.recover = true;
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
    for (int i = 1; i < argc; ++i) {
        V2_LOGD(LOG_TAG, "argument %d: %s", i, argv[i]);
    }

    images = calloc(1, sizeof *images);
    if (images == NULL) {
        V2_LOGE(LOG_TAG, "out of memory");
        v2_log_close();
        return 1;
    }
    if (opt.input_count == 0) {
        if (!find_rom_dir(rom_dir, sizeof rom_dir, default_output, sizeof default_output)) {
            V2_LOGE(LOG_TAG, "no \"rom\" directory found in the current directory or near the "
                             "executable; give the disk images or their directory as arguments");
            free(images);
            v2_log_close();
            return 1;
        }
        V2_LOGI(LOG_TAG, "input directory: %s", rom_dir);
        add_directory(images, rom_dir);
    } else {
        for (size_t i = 0; i < opt.input_count; ++i) {
            if (v2_fs_is_dir(opt.inputs[i])) {
                add_directory(images, opt.inputs[i]);
            } else {
                add_image(images, opt.inputs[i]);
            }
        }
        snprintf(default_output, sizeof default_output, "extracted");
    }
    if (images->overflow) {
        V2_LOGW(LOG_TAG, "more than %d images: the extra ones are ignored", MAX_IMAGES);
    }
    if (images->count == 0) {
        V2_LOGE(LOG_TAG, "no disk image to read");
        free(images);
        v2_log_close();
        return 1;
    }

    if (!inventory_init(&inv, images->count) ||
        (sources = calloc(images->count, sizeof *sources)) == NULL) {
        V2_LOGE(LOG_TAG, "out of memory");
        inventory_free(&inv);
        free(images);
        v2_log_close();
        return 1;
    }
    local_time_text(inv.started, sizeof inv.started);

    for (size_t i = 0; i < images->count; ++i) {
        if (extract_open(&inv, i, images->paths[i], &sources[i])) {
            ++readable;
        }
    }
    if (!extract_assign_numbers(&inv, sources)) {
        V2_LOGE(LOG_TAG, "cannot number the disks");
        code = 1;
    }
    for (size_t i = 0; i < inv.disk_count; ++i) {
        const inv_disk *d = &inv.disks[i];

        if (!d->readable) {
            inventory_warn(&inv, (int)i, "%s: %s", d->image_path, d->error);
            code = 1;
        }
    }

    extract.output_dir = NULL;
    extract.recover = opt.recover;
    if (!opt.list_only) {
        const char *target = (opt.output != NULL) ? opt.output : default_output;

        if (!v2_fs_absolute(target, output, sizeof output)) {
            snprintf(output, sizeof output, "%s", target);
        }
        if (!v2_fs_make_dirs(output)) {
            V2_LOGE(LOG_TAG, "cannot create the output directory %s: %s", output, strerror(errno));
            code = 1;
            goto done;
        }
        snprintf(inv.output_dir, sizeof inv.output_dir, "%s", output);
        extract.output_dir = output;
        V2_LOGI(LOG_TAG, "output directory: %s", output);
    }

    for (size_t i = 0; i < inv.disk_count; ++i) {
        if (inv.disks[i].readable) {
            extract_contents(&inv, i, &sources[i], &extract);
        }
    }

    if (opt.list_only) {
        inventory_print_listing(&inv, stdout);
        fflush(stdout);
    } else {
        char path[V2_PATH_CAPACITY];

        if (!v2_path_join(path, sizeof path, output, "inventory.txt") ||
            !inventory_write_text(&inv, path)) {
            V2_LOGE(LOG_TAG, "cannot write %s: %s", path, strerror(errno));
            code = 1;
        } else {
            V2_LOGI(LOG_TAG, "inventory: %s", path);
        }
        if (!v2_path_join(path, sizeof path, output, "inventory.tsv") ||
            !inventory_write_tsv(&inv, path)) {
            V2_LOGE(LOG_TAG, "cannot write %s: %s", path, strerror(errno));
            code = 1;
        }
    }

    {
        unsigned files = 0;
        unsigned deleted = 0;
        unsigned recovered = 0;
        unsigned packed = 0;
        unsigned programs = 0;
        unsigned texts = 0;
        unsigned written = 0;
        unsigned long long bytes = 0;

        for (size_t i = 0; i < inv.disk_count; ++i) {
            const inv_disk *d = &inv.disks[i];

            files += d->stats.files;
            deleted += d->stats.deleted;
            recovered += d->recovered_full;
            packed += d->packed;
            programs += d->programs;
            texts += d->texts;
            written += d->files_written;
            bytes += d->bytes_written;
        }
        V2_LOGI(LOG_TAG,
                "%zu of %zu images read: %u files, %u deleted entries (%u fully recovered), %u "
                "packed files decoded, %u programs, %u texts",
                readable, inv.disk_count, files, deleted, recovered, packed, programs, texts);
        if (!opt.list_only) {
            V2_LOGI(LOG_TAG, "%u files written (%llu bytes)", written, bytes);
        }
        V2_LOGI(LOG_TAG, "%zu warning%s%s", inv.warning_count, inv.warning_count == 1 ? "" : "s",
                inv.warning_count > 0 && !opt.list_only
                    ? " (also listed at the end of inventory.txt)"
                    : "");
    }

done:
    for (size_t i = 0; i < inv.disk_count; ++i) {
        extract_close(&sources[i]);
    }
    free(sources);
    inventory_free(&inv);
    free(images);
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
