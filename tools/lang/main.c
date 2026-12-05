/*
 * valis2_lang: writes the language directories of the game.
 *
 * lang/ja holds the texts of the original game, read from the disk images;
 * with the English translation patch (an IPS patch of disk 1, given with
 * --patch), lang/en holds its English. The patch is applied in memory only.
 * Its loader (the patched VBOOT.X) unpacks VAL1.Z, an archive of the original
 * main program, a list of changes to it, code of its own and the English
 * scripts; the tool unpacks it the same way and reads the texts where the
 * patched program has them.
 *
 * Without arguments the tool looks for a "rom" directory in the current
 * directory, then next to the executable and in its parent directories, and
 * writes to a "lang" directory beside it.
 */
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
#include "base/crc32.h"
#include "base/fs.h"
#include "base/log.h"
#include "disk/disk_set.h"
#include "formats/human_exe.h"
#include "game/patch.h"
#include "game/programs.h"
#include "lang/ending.h"
#include "lang/images.h"
#include "lang/lang.h"
#include "lang/scripts.h"
#include "lang/texts.h"
#include "lang/hlzd.h"
#include "v2_version.h"

#define LOG_TAG "lang"
#define LOG_FILE_NAME "valis2_lang.log"
#define TOOL_NAME "valis2_lang"

/* The English translation patch this tool knows (CRC32 of the IPS file). */
static const uint32_t ENGLISH_PATCH_CRC = 0x9D69656Fu;

/* What the archive of the patched VAL1.Z holds (entry numbers). */
enum {
    ENTRY_PROGRAM = 0, /* the original VAL1, packed */
    ENTRY_CHANGES = 9, /* "PATCH": the changes to VAL1 */
    ENTRY_CODE = 10,   /* the code of the patch, copied to $110000 */
    CODE_BASE = 0x110000
};

typedef struct options {
    const char *rom_dir;
    const char *output;
    const char *patch_path;
    const char *log_path;
    v2_log_level log_level;
    bool pause;
} options;

typedef enum parse_result { PARSE_OK, PARSE_EXIT, PARSE_ERROR } parse_result;

/* A program's memory image (text and data) and where it is loaded. */
typedef struct image {
    uint8_t *data;
    size_t size;
    uint32_t base;
} image;

static void print_usage(void)
{
    printf("%s %s - language files\n"
           "\n"
           "Usage: " TOOL_NAME " [options] [ROM_DIRECTORY]\n"
           "\n"
           "Writes the directories of the game's languages: ja, the texts of the original\n"
           "game read from the disk images, and with --patch en, the texts of the English\n"
           "translation patch (applied in memory, the images are never modified). A new\n"
           "language starts as a copy of one of them (see README.txt in the output).\n"
           "\n"
           "Without ROM_DIRECTORY, the images are taken from a \"rom\" directory found in\n"
           "the current directory, next to the executable or in one of its parents.\n"
           "\n"
           "  -o, --output DIR   output directory (default: \"lang\" beside the rom directory)\n"
           "  --patch FILE       the English translation patch of disk 1 (IPS file)\n"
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
        } else if (strcmp(arg, "--no-pause") == 0) {
            opt->pause = false;
        } else if (strcmp(arg, "-o") == 0 || strcmp(arg, "--output") == 0 ||
                   strcmp(arg, "--patch") == 0 || strcmp(arg, "--log") == 0 ||
                   strcmp(arg, "--log-level") == 0) {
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
            } else if (strcmp(arg, "--patch") == 0) {
                opt->patch_path = value;
            } else {
                opt->output = value;
            }
        } else if (arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "error: unknown option '%s' (see --help)\n", arg);
            return PARSE_ERROR;
        } else if (opt->rom_dir == NULL) {
            opt->rom_dir = arg;
        } else {
            fprintf(stderr, "error: one disk image directory only\n");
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

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)(p[0] << 8 | p[1]);
}

/* The bytes of an image at an address, NULL when out of it. */
static const uint8_t *image_at(const image *im, uint32_t address, size_t n)
{
    if (address < im->base || address - im->base > im->size ||
        n > im->size - (address - im->base)) {
        return NULL;
    }
    return im->data + (address - im->base);
}

/* The memory image of a .Z program of disk 1 (text and data). */
static bool read_program(const v2_disk_set *set, const char *name, image *out)
{
    uint8_t *file = NULL;
    size_t size = 0;
    const char *why = NULL;
    v2_exe_info info;

    memset(out, 0, sizeof *out);
    if (!v2_disk_set_read(set, 1, name, &file, &size, &why)) {
        V2_LOGE(LOG_TAG, "%s cannot be read from disk 1: %s", name, why != NULL ? why : "?");
        return false;
    }
    if (v2_exe_detect(file, size) != V2_EXE_Z || v2_exe_parse(file, size, &info) != V2_EXE_OK) {
        V2_LOGE(LOG_TAG, "%s of disk 1 is not the .Z program of the original game", name);
        free(file);
        return false;
    }
    out->size = info.text_size + info.data_size;
    out->data = malloc(out->size);
    if (out->data == NULL) {
        free(file);
        return false;
    }
    memcpy(out->data, file + info.image_offset, out->size);
    out->base = info.base;
    free(file);
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * Checking the catalogue against the original program
 */

/* Value k of a layout as the program's code sets it; false when the code is not there. */
static bool layout_from_code(const image *im, const v2_layout *l, unsigned k, uint16_t *value)
{
    const uint32_t at = l->code + 8u * k;
    const uint8_t *p = image_at(im, at, 8);

    /* MOVE.W #n,(abs).L */
    if (p == NULL || be16(p) != 0x33FC) {
        return false;
    }
    *value = be16(p + 2);
    return true;
}

static bool check_catalogue(const image *original)
{
    bool ok = true;

    if (original->base != V2_TEXTS_PROGRAM_BASE) {
        V2_LOGE(LOG_TAG, "VAL1 is not loaded at $%06X: not the original game",
                (unsigned)V2_TEXTS_PROGRAM_BASE);
        return false;
    }
    for (unsigned i = 0; i < V2_TEXT_COUNT; ++i) {
        const v2_text *t = &v2_texts[i];
        v2_text_bytes bytes;
        char **lines = NULL;
        size_t count = 0;

        if (!v2_text_original(t, original->data, original->size, original->base, &bytes)) {
            V2_LOGE(LOG_TAG, "%s: not found at $%06X of VAL1", t->id, (unsigned)t->address);
            ok = false;
            continue;
        }
        if (!v2_text_decode(t, &bytes, &lines, &count)) {
            V2_LOGE(LOG_TAG, "%s: the text at $%06X cannot be written as lines of a language file",
                    t->id, (unsigned)t->address);
            ok = false;
        }
        v2_text_lines_free(lines, count);
        v2_text_bytes_free(&bytes);
    }
    for (unsigned i = 0; i < V2_LAYOUT_COUNT; ++i) {
        const v2_layout *l = &v2_layouts[i];

        for (unsigned k = 0; k < l->count; ++k) {
            uint16_t value;

            if (!layout_from_code(original, l, k, &value) || value != (uint16_t)l->original[k]) {
                V2_LOGE(LOG_TAG, "%s: value %u is not set by the code at $%06X of VAL1", l->id,
                        k + 1, (unsigned)(l->code + 8u * k));
                ok = false;
            }
        }
    }
    return ok;
}

/* ---------------------------------------------------------------------------------------------
 * Writing a language
 */

/* The texts and layouts of a language, made from program images. */
typedef struct language_texts {
    v2_text_bytes bytes[V2_TEXT_COUNT];
    bool have[V2_TEXT_COUNT];
    uint16_t layout[V2_LAYOUT_COUNT][V2_LAYOUT_VALUES];
} language_texts;

static void free_texts(language_texts *lt)
{
    for (unsigned i = 0; i < V2_TEXT_COUNT; ++i) {
        v2_text_bytes_free(&lt->bytes[i]);
    }
}

static const char *kind_note(const v2_text *t, char *out, size_t capacity)
{
    switch (t->kind) {
    case V2_TEXT_WRITTEN:
        return "written: shown full-width (an ASCII character stands for its full-width form); "
               "a window wraps a full line by itself";
    case V2_TEXT_PRINTED:
        snprintf(out, capacity, "printed: one line of %u characters at most", t->width - 1u);
        return out;
    case V2_TEXT_LINES:
        snprintf(out, capacity, "lines: %u lines of %u characters at most (half-width)", t->count,
                 t->width - 1u);
        return out;
    case V2_TEXT_RECORDS:
        snprintf(out, capacity, "records: %u lines of %u full-width characters", t->count,
                 t->width / 2u);
        return out;
    case V2_TEXT_LIST:
        snprintf(out, capacity, "list: %u lines at most", t->count);
        return out;
    }
    return "";
}

/* "# ..." lines of a note, cut at about 96 columns. */
static void write_comment(FILE *f, const char *text)
{
    const char *s = text;

    while (*s != '\0') {
        size_t n = strlen(s);

        if (n > 94) {
            n = 94;
            while (n > 0 && s[n] != ' ') {
                --n;
            }
            if (n == 0) {
                n = 94;
            }
        }
        fprintf(f, "# %.*s\n", (int)n, s);
        s += n;
        while (*s == ' ') {
            ++s;
        }
    }
}

static bool write_language_file(const char *dir, const char *name, const char *credits)
{
    char path[V2_PATH_CAPACITY];
    FILE *f;

    if (!v2_path_join(path, sizeof path, dir, "language.txt") || (f = fopen(path, "wb")) == NULL) {
        V2_LOGE(LOG_TAG, "cannot write %s", path);
        return false;
    }
    fputs("# Valis II: the language of this directory (see ../README.txt).\n\n", f);
    fputs("name = ", f);
    v2_lang_write_quoted(f, name);
    fputs("\ncredits = ", f);
    v2_lang_write_quoted(f, credits);
    fputs("\n", f);
    return fclose(f) == 0;
}

static bool write_val1_file(const char *dir, const char *language, const char *source,
                            const language_texts *lt)
{
    char path[V2_PATH_CAPACITY];
    char note[160];
    FILE *f;
    bool ok = true;

    if (!v2_path_join(path, sizeof path, dir, "val1.txt") || (f = fopen(path, "wb")) == NULL) {
        V2_LOGE(LOG_TAG, "cannot write %s", path);
        return false;
    }
    fprintf(f, "# Valis II, %s: the texts of the main program (VAL1).\n", language);
    fprintf(f, "# Made by " TOOL_NAME " from %s; see ../README.txt for the format.\n", source);
    for (unsigned i = 0; i < V2_TEXT_COUNT; ++i) {
        const v2_text *t = &v2_texts[i];
        char **lines = NULL;
        size_t count = 0;

        if (!lt->have[i]) {
            continue;
        }
        if (!v2_text_decode(t, &lt->bytes[i], &lines, &count)) {
            V2_LOGE(LOG_TAG, "%s (%s): the text cannot be written as lines of a language file",
                    t->id, language);
            ok = false;
            continue;
        }
        fputs("\n", f);
        write_comment(f, t->about);
        write_comment(f, kind_note(t, note, sizeof note));
        if (count == 1) {
            fprintf(f, "%s = ", t->id);
            v2_lang_write_quoted(f, lines[0]);
            fputs("\n", f);
        } else {
            fprintf(f, "%s =\n", t->id);
            for (size_t k = 0; k < count; ++k) {
                fputs("    ", f);
                v2_lang_write_quoted(f, lines[k]);
                fputs("\n", f);
            }
        }
        v2_text_lines_free(lines, count);
    }
    fputs("\n# Places on the screen (characters: 64 columns, 32 rows).\n", f);
    for (unsigned i = 0; i < V2_LAYOUT_COUNT; ++i) {
        const v2_layout *l = &v2_layouts[i];

        fputs("\n", f);
        write_comment(f, l->about);
        fprintf(f, "%s =", l->id);
        for (unsigned k = 0; k < l->count; ++k) {
            fprintf(f, " %u", lt->layout[i][k]);
        }
        fputs("\n", f);
    }
    if (fclose(f) != 0) {
        ok = false;
    }
    return ok;
}

static bool make_dir(const char *root, const char *code, char *out, size_t capacity)
{
    if (!v2_path_join(out, capacity, root, code) || !v2_fs_make_dirs(out)) {
        V2_LOGE(LOG_TAG, "cannot create the directory %s", out);
        return false;
    }
    return true;
}

/* The texts of the original game. */
static bool texts_of_original(const image *original, language_texts *lt)
{
    memset(lt, 0, sizeof *lt);
    for (unsigned i = 0; i < V2_TEXT_COUNT; ++i) {
        lt->have[i] = v2_text_original(&v2_texts[i], original->data, original->size, original->base,
                                       &lt->bytes[i]);
    }
    for (unsigned i = 0; i < V2_LAYOUT_COUNT; ++i) {
        for (unsigned k = 0; k < v2_layouts[i].count; ++k) {
            lt->layout[i][k] = (uint16_t)v2_layouts[i].original[k];
        }
    }
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * The English translation patch
 */

/* An entry of the patch's archive: offsets from a table of longs at its start. */
static bool archive_entry(const uint8_t *archive, size_t size, unsigned n, const uint8_t **data,
                          size_t *entry_size)
{
    uint32_t count;
    uint32_t start;
    uint32_t end;

    if (size < 4) {
        return false;
    }
    count = be32(archive) / 4u;
    if (count == 0 || (size_t)count * 4u > size || n >= count) {
        return false;
    }
    start = be32(archive + 4u * n);
    end = n + 1 < count ? be32(archive + 4u * (n + 1)) : (uint32_t)size;
    if (start > end || end > size) {
        return false;
    }
    *data = archive + start;
    *entry_size = end - start;
    return true;
}

/* Applies the "PATCH" list of changes (offset from base on 3 bytes, length, bytes; "EOF" ends). */
static bool apply_changes(const uint8_t *changes, size_t size, image *im, unsigned *count)
{
    size_t at = 5;

    *count = 0;
    if (size < 8 || memcmp(changes, "PATCH", 5) != 0) {
        return false;
    }
    for (;;) {
        uint32_t offset;
        size_t length;

        if (at + 3 > size) {
            return false;
        }
        offset = (uint32_t)changes[at] << 16 | (uint32_t)changes[at + 1] << 8 | changes[at + 2];
        at += 3;
        if (offset == 0x454F46u) { /* "EOF" */
            return true;
        }
        if (at + 2 > size) {
            return false;
        }
        length = be16(changes + at);
        at += 2;
        if (at + length > size || offset > im->size || length > im->size - offset) {
            return false;
        }
        memcpy(im->data + offset, changes + at, length);
        at += length;
        ++*count;
    }
}

/* The long at an address of the patched program or of the patch's code. */
static bool long_at(const image *program, const image *code, uint32_t address, uint32_t *value)
{
    const uint8_t *p = image_at(address >= CODE_BASE ? code : program, address, 4);

    if (p == NULL) {
        return false;
    }
    *value = be32(p);
    return true;
}

/*
 * The English of a text: at the original's place, unless the patch moved it
 * (then where its code now points); the labels of the equipment screen are a
 * message of the patch.
 */
static bool english_text(unsigned i, const image *program, const image *code, v2_text_bytes *out)
{
    v2_text t = v2_texts[i];
    const image *from = program;
    uint32_t pointer = 0;

    switch (i) {
    case V2_TEXT_DISK_ASK:
        /* MOVE.W D0,(abs).L writes the disk letter and the drive digit. */
        if (!long_at(program, code, 0x0912C2, &t.field_at[0]) ||
            !long_at(program, code, 0x0912D2, &t.field_at[1])) {
            return false;
        }
        break;
    case V2_TEXT_EQUIPMENT_TRAP:
        pointer = 0x0883DE; /* MOVE.L #text,V_TEXT */
        break;
    case V2_TEXT_EQUIPMENT_TRAP_ITEM:
        pointer = 0x088448;
        break;
    case V2_TEXT_EQUIPMENT_TRAP_VALIA:
        pointer = 0x110462; /* the patch's routine called in place of that MOVE.L */
        break;
    case V2_TEXT_EQUIPMENT_LABELS: {
        /* The patch prints message 18 in their place: six lines from column 1 of row 5. */
        const uint32_t message = v2_texts[V2_TEXT_MESSAGE_FIRST + 18].address;

        for (unsigned k = 0; k < 6; ++k) {
            t.lines[k] = message + 31u * k;
        }
        break;
    }
    default:
        break;
    }
    if (pointer != 0) {
        if (!long_at(program, code, pointer, &t.address)) {
            return false;
        }
        if (t.address >= CODE_BASE) {
            from = code;
        }
    }
    return v2_text_original(&t, from->data, from->size, from->base, out);
}

static bool english_layout(unsigned i, const image *program, uint16_t values[V2_LAYOUT_VALUES])
{
    const v2_layout *l = &v2_layouts[i];

    if (i == V2_LAYOUT_EQUIPMENT_LABELS_AT) {
        values[0] = 1; /* where message 18 is printed */
        values[1] = 5;
        return true;
    }
    for (unsigned k = 0; k < l->count; ++k) {
        if (!layout_from_code(program, l, k, &values[k])) {
            return false;
        }
    }
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * Scripts
 */

static const char *const k_visual_help[] = {
    "# One command per line (a letter, then its numbers), the dialogue between quotes.",
    "# Consecutive quoted lines make one string of dialogue: \\n starts a new line of",
    "# the window. In half-width dialogue (ASCII), = is a pause drawn as nothing, & puts",
    "# the next character in a new sprite, % clears the window, _ is a voiced space,",
    "# {,} a comma without its pause, {x N} goes on at column N, {hh} is the byte hh;",
    "# \\\" \\\\ \\{ are a double quote, a backslash, a brace. See ../README.txt.",
};

/* A script's language file in dir, from its bytes. */
static bool write_script_file(const char *dir, const v2_script *s, const uint8_t *bytes,
                              size_t size, bool half_width, const char *language)
{
    char path[V2_PATH_CAPACITY];
    char why[160];
    char *text = NULL;
    FILE *f;
    bool ok;

    if (!v2_script_decode(s, bytes, size, half_width, &text, why, sizeof why)) {
        V2_LOGE(LOG_TAG, "%s (%s): the script cannot be written as a language file: %s", s->file,
                language, why);
        return false;
    }
    if (!v2_path_join(path, sizeof path, dir, s->file) || (f = fopen(path, "wb")) == NULL) {
        V2_LOGE(LOG_TAG, "cannot write %s", path);
        free(text);
        return false;
    }
    if (s->kind == V2_SCRIPT_VISUAL) {
        fprintf(f, "# Valis II, %s: %s.\n", language, s->about);
        for (size_t i = 0; i < V2_ARRAY_COUNT(k_visual_help); ++i) {
            fprintf(f, "%s\n", k_visual_help[i]);
        }
        fputs("\n", f);
    }
    fputs(text, f);
    ok = fclose(f) == 0;
    free(text);
    return ok;
}

/* ---------------------------------------------------------------------------------------------
 * The ending
 */

/* An entry of lines ("id =" then a quoted line each). */
static void write_lines_entry(FILE *f, const char *id, char **lines, size_t count)
{
    fprintf(f, "%s =\n", id);
    for (size_t k = 0; k < count; ++k) {
        fputs("    ", f);
        v2_lang_write_quoted(f, lines[k]);
        fputs("\n", f);
    }
}

static void write_numbers_entry(FILE *f, const char *id, const uint16_t *values, size_t count)
{
    unsigned column = (unsigned)strlen(id) + 2;

    fprintf(f, "%s =", id);
    for (size_t i = 0; i < count; ++i) {
        char number[8];
        const int n = snprintf(number, sizeof number, " %u", values[i]);

        if (column + (unsigned)n > 96) {
            fputs("\n   ", f);
            column = 3;
        }
        fputs(number, f);
        column += (unsigned)n;
    }
    fputs("\n", f);
}

/* What an ending file holds, made from the program's bytes. */
typedef struct ending_source {
    const uint8_t *subtitles; /* strings ended by 0 */
    size_t subtitles_size;
    const uint8_t *voices; /* words: voice, offset; $FFFF */
    size_t voices_size;
    const uint8_t *timing; /* words: key, action; $FFFF $FFFF */
    size_t timing_size;
    uint16_t countdown[2], steps[2];
    const uint8_t *credits; /* words up to $FFFF */
    size_t credits_size;
    const uint8_t *contest;
    size_t contest_size;
    bool contest_half_width;
} ending_source;

static bool write_ending_file(const char *dir, const char *language, const ending_source *e)
{
    char path[V2_PATH_CAPACITY];
    char **lines = NULL;
    size_t count = 0;
    size_t starts[256];
    size_t subtitle_count = 0;
    FILE *f;
    bool ok = true;

    if (!v2_path_join(path, sizeof path, dir, "ending.txt") || (f = fopen(path, "wb")) == NULL) {
        V2_LOGE(LOG_TAG, "cannot write %s", path);
        return false;
    }
    fprintf(f, "# Valis II, %s: the texts of the ending (ENDING); see ../README.txt.\n", language);
    if (e->subtitles != NULL) {
        fputs("\n# The subtitles, from the language of the subtitles (--subtitles): ASCII, drawn\n"
              "# half-width in sprites, shown in turn as the ending plays. Each quoted line is a\n"
              "# line of the window; {at X Y} goes on at column X (1-9) of row Y; {{ is a brace.\n",
              f);
        for (size_t at = 0; at < e->subtitles_size && subtitle_count < 256;) {
            const uint8_t *end = memchr(e->subtitles + at, 0, e->subtitles_size - at);
            const size_t n = end != NULL ? (size_t)(end - (e->subtitles + at)) : 0;
            char id[32];

            if (end == NULL) {
                break;
            }
            starts[subtitle_count] = at;
            snprintf(id, sizeof id, "subtitle.%02u", (unsigned)subtitle_count);
            if (!v2_ending_subtitle_lines(e->subtitles + at, n, &lines, &count)) {
                V2_LOGE(LOG_TAG, "ending (%s): subtitle %u cannot be written", language,
                        (unsigned)subtitle_count);
                ok = false;
                break;
            }
            write_lines_entry(f, id, lines, count);
            v2_text_lines_free(lines, count);
            ++subtitle_count;
            at += n + 1;
        }
        if (ok) {
            uint16_t pairs[256];
            size_t n = 0;

            for (size_t i = 0; i + 3 < e->voices_size && n + 1 < 256; i += 4) {
                const uint16_t voice = (uint16_t)(e->voices[i] << 8 | e->voices[i + 1]);
                const uint16_t offset = (uint16_t)(e->voices[i + 2] << 8 | e->voices[i + 3]);
                size_t k = 0;

                if (voice == 0xFFFF) {
                    break;
                }
                while (k < subtitle_count && starts[k] != offset) {
                    ++k;
                }
                if (k == subtitle_count || voice < 0x300) {
                    V2_LOGE(LOG_TAG, "ending (%s): voice $%04X starts no subtitle", language,
                            voice);
                    ok = false;
                    break;
                }
                pairs[n++] = (uint16_t)(voice - 0x300u);
                pairs[n++] = (uint16_t)k;
            }
            fputs("\n# The subtitle each voice starts with: pairs of a voice (from $300) and a "
                  "subtitle.\n",
                  f);
            write_numbers_entry(f, "voices", pairs, n);
        }
        if (ok) {
            uint16_t *pairs = malloc(e->timing_size);
            size_t n = 0;

            for (size_t i = 0; pairs != NULL && i + 3 < e->timing_size; i += 4) {
                const uint16_t key = (uint16_t)(e->timing[i] << 8 | e->timing[i + 1]);

                if (key == 0xFFFF) {
                    break;
                }
                pairs[n++] = key;
                pairs[n++] = (uint16_t)(e->timing[i + 2] << 8 | e->timing[i + 3]);
            }
            fputs("\n# The next subtitle during the scenes: pairs of a step (the step of the scene\n"
                  "# times 64, plus the scene) and 1 for the next subtitle, 0 for the window "
                  "cleared.\n",
                  f);
            write_numbers_entry(f, "timing", pairs, n);
            free(pairs);
            fputs("\n# The next subtitle at these frames left of the wait after voice $312, and at\n"
                  "# these steps of the fade before it.\n",
                  f);
            write_numbers_entry(f, "countdown", e->countdown, 2);
            write_numbers_entry(f, "steps", e->steps, 2);
        }
    }
    if (ok && e->credits != NULL) {
        if (!v2_ending_credits_lines(e->credits, e->credits_size, &lines, &count)) {
            V2_LOGE(LOG_TAG, "ending (%s): the cast cannot be written", language);
            ok = false;
        } else {
            fputs("\n# The cast: four lines a page, each centred; full-width (an ASCII character\n"
                  "# stands for its full-width form).\n",
                  f);
            write_lines_entry(f, "credits", lines, count);
            v2_text_lines_free(lines, count);
        }
    }
    if (ok && e->contest != NULL) {
        if (!v2_ending_contest_lines(e->contest, e->contest_size, e->contest_half_width, &lines,
                                     &count)) {
            V2_LOGE(LOG_TAG, "ending (%s): the ticker cannot be written", language);
            ok = false;
        } else {
            fputs(e->contest_half_width
                      ? "\n# The ticker of the contest screen: ASCII, half-width; # is a pause, the "
                        "last\n# capital X where the clear number goes; each line break is two "
                        "spaces.\n"
                      : "\n# The ticker of the contest screen: full-width; Ｗ is a pause; the "
                        "lines are\n# joined as they are.\n",
                  f);
            write_lines_entry(f, "contest", lines, count);
            v2_text_lines_free(lines, count);
        }
    }
    if (fclose(f) != 0) {
        ok = false;
    }
    return ok;
}

/* The ending's file read back: what it makes must be the program's bytes. */
static bool check_ending_file(const char *dir, const char *language, const ending_source *e)
{
    char path[V2_PATH_CAPACITY];
    v2_lang_file file;
    v2_ending_data d;
    bool ok;

    if (!v2_path_join(path, sizeof path, dir, "ending.txt") ||
        !v2_lang_file_load(&file, path, NULL, NULL)) {
        return false;
    }
    ok = v2_ending_encode(&file, &d, NULL, NULL);
    v2_lang_file_free(&file);
    if (!ok) {
        return false;
    }
    if (e->subtitles != NULL) {
        ok = d.subtitles_size <= e->subtitles_size &&
             memcmp(d.subtitles, e->subtitles, d.subtitles_size) == 0 && d.have_timings &&
             d.countdown[0] == e->countdown[0] && d.countdown[1] == e->countdown[1] &&
             d.steps[0] == e->steps[0] && d.steps[1] == e->steps[1] &&
             d.timing_count * 4 + 4 <= e->timing_size;
        for (size_t i = 0; ok && i < d.voice_count; ++i) {
            ok = (uint16_t)(0x300u + d.voices[2 * i]) == be16(e->voices + 4 * i) &&
                 d.subtitle_at[d.voices[2 * i + 1]] == be16(e->voices + 4 * i + 2);
        }
        for (size_t i = 0; ok && i < 2 * d.timing_count; ++i) {
            ok = d.timing[i] == be16(e->timing + 2 * i);
        }
    }
    if (ok && e->credits != NULL) {
        /* The program's lines may end by CR LF where the file's end by 0. */
        ok = d.credits_size == e->credits_size;
        for (size_t i = 0; ok && i + 1 < e->credits_size; i += 2) {
            const uint16_t w = be16(e->credits + i);

            ok = be16(d.credits + i) == (w == 0x0D0A ? 0 : w);
        }
    }
    if (ok && e->contest != NULL) {
        ok = d.contest_size == e->contest_size && memcmp(d.contest, e->contest, d.contest_size) == 0;
    }
    v2_ending_data_free(&d);
    if (!ok) {
        V2_LOGE(LOG_TAG, "ending (%s): ending.txt does not give the texts back", language);
    }
    return ok;
}

/* The original cast and ticker, from the overlay ENDING. */
static bool original_ending(const v2_disk_set *set, const char *dir)
{
    const game_program *p = game_program_find("ENDING");
    uint8_t *file = NULL;
    size_t size = 0;
    char why[160];
    v2_exe_info info;
    ending_source e = {0};
    const uint8_t *image;
    size_t image_size;
    size_t at;
    bool ok;

    if (p == NULL || !game_program_read(p, set, &file, &size, why, sizeof why) ||
        v2_exe_parse(file, size, &info) != V2_EXE_OK) {
        V2_LOGE(LOG_TAG, "ENDING cannot be read from the disks");
        free(file);
        return false;
    }
    image = file + info.image_offset;
    image_size = info.text_size + info.data_size;
    e.credits = image + (V2_ENDING_CAST - info.base);
    for (at = V2_ENDING_CAST - info.base; at + 1 < image_size && be16(image + at) != 0xFFFF;
         at += 2) {
    }
    e.credits_size = at + 2 - (V2_ENDING_CAST - info.base);
    e.contest = image + (V2_ENDING_TICKER - info.base);
    for (at = V2_ENDING_TICKER - info.base;
         at + 1 < image_size && be16(image + at) != V2_ENDING_TICKER_END; at += 2) {
    }
    e.contest_size = at + 2 - (V2_ENDING_TICKER - info.base);
    ok = write_ending_file(dir, "Japanese (the original game)", &e) &&
         check_ending_file(dir, "Japanese", &e);
    free(file);
    return ok;
}

/* The patch's subtitles, their tables, its cast and ticker (in its archive and its code). */
static bool english_ending(const uint8_t *archive, size_t archive_size, const image *code,
                           const char *dir)
{
    ending_source e = {0};
    const uint8_t *p;
    size_t at;

    if (!archive_entry(archive, archive_size, 6, &e.subtitles, &e.subtitles_size) ||
        !archive_entry(archive, archive_size, 7, &e.voices, &e.voices_size) ||
        !archive_entry(archive, archive_size, 8, &e.timing, &e.timing_size)) {
        V2_LOGE(LOG_TAG, "the patch's archive has no subtitles of the ending");
        return false;
    }
    /* The waits and steps where its code shows the next subtitle (CMPI.W #n / CMP.W #n). */
    if ((p = image_at(code, 0x1105B8, 2)) == NULL) {
        return false;
    }
    e.countdown[0] = be16(p);
    e.countdown[1] = be16(image_at(code, 0x1105C2, 2));
    e.steps[0] = be16(image_at(code, 0x1105AA, 2));
    e.steps[1] = be16(image_at(code, 0x1105B0, 2));
    /* Its cast and its ticker, in its code. */
    e.credits = image_at(code, 0x11148A, 2);
    for (at = 0x11148A; image_at(code, at, 2) != NULL && be16(image_at(code, at, 2)) != 0xFFFF;
         at += 2) {
    }
    e.credits_size = at + 2 - 0x11148A;
    e.contest = image_at(code, 0x110EF6, 1);
    for (at = 0x110EF6; image_at(code, at, 1) != NULL && *image_at(code, at, 1) != 0; ++at) {
    }
    e.contest_size = at + 1 - 0x110EF6;
    e.contest_half_width = true;
    if (e.credits == NULL || e.contest == NULL) {
        return false;
    }
    return write_ending_file(dir, "English", &e) && check_ending_file(dir, "English", &e);
}

/* ---------------------------------------------------------------------------------------------
 * Pictures
 */

/* A picture's bitmap in dir/images, from its file (read back: it must give the file again). */
static bool write_image_file(const char *dir, const v2_image *im, const uint8_t *file, size_t size,
                             const uint8_t *palette, const char *language)
{
    char images[V2_PATH_CAPACITY];
    char path[V2_PATH_CAPACITY];
    uint8_t *bmp = NULL;
    size_t bmp_size = 0;
    uint8_t *again = NULL;
    char why[160];
    bool ok;

    if (!v2_path_join(images, sizeof images, dir, "images") || !v2_fs_make_dirs(images) ||
        !v2_path_join(path, sizeof path, images, im->file)) {
        V2_LOGE(LOG_TAG, "cannot create %s", images);
        return false;
    }
    if (!v2_image_to_bmp(im, file, size, palette, &bmp, &bmp_size)) {
        V2_LOGE(LOG_TAG, "%s (%s): the picture cannot be made", im->file, language);
        return false;
    }
    ok = v2_image_from_bmp(im, bmp, bmp_size, file, size, palette, &again, why, sizeof why) &&
         memcmp(again, file, size) == 0;
    if (!ok) {
        V2_LOGE(LOG_TAG, "%s (%s): the bitmap does not give the picture back", im->file, language);
    } else if (!v2_fs_write_file(path, bmp, bmp_size)) {
        V2_LOGE(LOG_TAG, "cannot write %s", path);
        ok = false;
    }
    free(again);
    free(bmp);
    return ok;
}

/* The pictures of the original game; with `changes` (a "PATCH" list of the status bar), the
 * translation's. */
static bool write_images(const v2_disk_set *set, const char *dir, const uint8_t *changes,
                         size_t changes_size, const char *language)
{
    for (unsigned i = 0; i < V2_IMAGE_COUNT; ++i) {
        const v2_image *im = &v2_images[i];
        uint8_t *file = NULL;
        uint8_t *palette = NULL;
        size_t size = 0;
        size_t palette_size = 0;
        const char *reason = NULL;
        bool ok;

        if (!v2_disk_set_read(set, im->disk, im->name, &file, &size, &reason) ||
            !v2_disk_set_read(set, im->disk, im->palette, &palette, &palette_size, &reason) ||
            palette_size < 32) {
            V2_LOGE(LOG_TAG, "%s: %s or %s cannot be read from disk %u", im->file, im->name,
                    im->palette, im->disk);
            free(file);
            free(palette);
            return false;
        }
        ok = true;
        if (changes != NULL && i == V2_IMAGE_STATUS_BAR) {
            image patched = {file, size, 0};
            unsigned count = 0;

            ok = apply_changes(changes, changes_size, &patched, &count);
            if (!ok) {
                V2_LOGE(LOG_TAG, "%s (%s): the patch's changes cannot be applied", im->file,
                        language);
            }
        }
        ok = ok && write_image_file(dir, im, file, size, palette, language);
        free(file);
        free(palette);
        if (!ok) {
            return false;
        }
    }
    return true;
}

/* The scripts of the original game, from the disk images. */
static bool original_scripts(const v2_disk_set *set, const char *dir)
{
    for (unsigned i = 0; i < V2_SCRIPT_COUNT; ++i) {
        const v2_script *s = &v2_scripts[i];
        uint8_t *bytes = NULL;
        size_t size = 0;
        char why[160];
        bool ok;

        if (!v2_script_original(s, set, &bytes, &size, why, sizeof why)) {
            V2_LOGE(LOG_TAG, "%s: %s", s->file, why);
            return false;
        }
        ok = write_script_file(dir, s, bytes, size, false, "Japanese (the original game)");
        free(bytes);
        if (!ok) {
            return false;
        }
    }
    return true;
}

/* What the patch's archive holds of the scripts (entry numbers). */
enum { ENTRY_CUTSCENE_1 = 1, ENTRY_VISUAL_3 = 3 };

/* The size of a half-width visual script up to its '!' (the bytes after it left out). */
static size_t visual_script_size(const v2_script *s, const uint8_t *p, size_t size)
{
    for (size_t at = 1; at <= size; ++at) {
        char *text = NULL;
        char why[160];

        if (p[at - 1] != '!') {
            continue;
        }
        if (v2_script_decode(s, p, at, true, &text, why, sizeof why)) {
            free(text);
            return at;
        }
    }
    return 0;
}

/* The scripts of the English patch: its opening on disk 1, the others in its archive. */
static bool english_scripts(const v2_disk_set *set, const uint8_t *archive, size_t archive_size,
                            const char *dir)
{
    const char *language = "English";

    for (unsigned i = 0; i < V2_SCRIPT_COUNT; ++i) {
        const v2_script *s = &v2_scripts[i];
        const uint8_t *entry = NULL;
        size_t size = 0;
        uint8_t *bytes = NULL;
        char why[160];
        bool ok;

        if (i == V2_SCRIPT_OPENING) {
            if (!v2_script_original(s, set, &bytes, &size, why, sizeof why)) {
                V2_LOGE(LOG_TAG, "%s (%s): %s", s->file, language, why);
                return false;
            }
            ok = write_script_file(dir, s, bytes, size, true, language);
            free(bytes);
        } else {
            const unsigned n = s->kind == V2_SCRIPT_TEXT
                                   ? ENTRY_CUTSCENE_1 + (i - V2_SCRIPT_CUTSCENE_1)
                                   : ENTRY_VISUAL_3 + (i - V2_SCRIPT_VISUAL_3);

            if (!archive_entry(archive, archive_size, n, &entry, &size)) {
                V2_LOGE(LOG_TAG, "%s (%s): no entry %u in the patch's archive", s->file,
                        language, n);
                return false;
            }
            if (s->kind == V2_SCRIPT_TEXT) {
                const uint8_t *end = memchr(entry, 0x1A, size);

                if (end != NULL) {
                    size = (size_t)(end - entry);
                }
            } else {
                size = visual_script_size(s, entry, size);
            }
            ok = size != 0 && write_script_file(dir, s, entry, size, true, language);
        }
        if (!ok) {
            return false;
        }
    }
    return true;
}

static bool english_from_patch(v2_disk_set *set, const char *patch_path, const image *original,
                               language_texts *lt, const char *dir)
{
    uint8_t *patch = NULL;
    size_t patch_size = 0;
    char why[160];
    const char *reason = NULL;
    game_patch_result result;
    uint8_t *packed = NULL;
    size_t packed_size = 0;
    uint8_t *archive = NULL;
    size_t archive_size = 0;
    uint8_t *program_bytes = NULL;
    size_t program_size = 0;
    const uint8_t *entry;
    size_t entry_size;
    image program = {0};
    image code = {0};
    unsigned changes = 0;
    bool ok = false;

    memset(lt, 0, sizeof *lt);
    if (!v2_fs_read_file(patch_path, 16u * 1024u * 1024u, &patch, &patch_size)) {
        V2_LOGE(LOG_TAG, "the patch %s cannot be read", patch_path);
        return false;
    }
    if (v2_crc32(patch, patch_size) != ENGLISH_PATCH_CRC) {
        V2_LOGE(LOG_TAG, "%s is not the English translation patch this tool knows (CRC32 %08X)",
                patch_path, (unsigned)ENGLISH_PATCH_CRC);
        free(patch);
        return false;
    }
    if (!game_patch_disk(set, 1, patch, patch_size, &result, why, sizeof why)) {
        V2_LOGE(LOG_TAG, "the patch cannot be applied to disk 1: %s", why);
        free(patch);
        return false;
    }
    free(patch);
    if (!v2_disk_set_read(set, 1, "VAL1.Z", &packed, &packed_size, &reason)) {
        V2_LOGE(LOG_TAG, "the patched VAL1.Z cannot be read: %s", reason != NULL ? reason : "?");
        return false;
    }
    if (!hlzd_unpack(packed, packed_size, &archive, &archive_size, &reason)) {
        V2_LOGE(LOG_TAG, "the patched VAL1.Z cannot be unpacked: %s", reason);
        goto done;
    }
    V2_LOGI(LOG_TAG, "the patched VAL1.Z holds an archive of %zu bytes", archive_size);
    if (!archive_entry(archive, archive_size, ENTRY_PROGRAM, &entry, &entry_size) ||
        !hlzd_unpack(entry, entry_size, &program_bytes, &program_size, &reason)) {
        V2_LOGE(LOG_TAG, "the archive's program cannot be unpacked: %s",
                reason != NULL ? reason : "no such entry");
        goto done;
    }
    if (program_size < original->size ||
        memcmp(program_bytes, original->data, original->size) != 0) {
        V2_LOGE(LOG_TAG, "the archive's program is not the original VAL1 (%zu bytes)",
                program_size);
        goto done;
    }
    program.data = program_bytes;
    program.size = original->size;
    program.base = original->base;
    program_bytes = NULL;
    if (!archive_entry(archive, archive_size, ENTRY_CHANGES, &entry, &entry_size) ||
        !apply_changes(entry, entry_size, &program, &changes)) {
        V2_LOGE(LOG_TAG, "the archive's changes to VAL1 cannot be applied");
        goto done;
    }
    if (!archive_entry(archive, archive_size, ENTRY_CODE, &entry, &entry_size)) {
        V2_LOGE(LOG_TAG, "the archive has no code of the patch");
        goto done;
    }
    code.data = malloc(entry_size);
    if (code.data == NULL) {
        goto done;
    }
    memcpy(code.data, entry, entry_size);
    code.size = entry_size;
    code.base = CODE_BASE;
    V2_LOGI(LOG_TAG, "VAL1 with the %u changes of the patch, its code at $%06X (%zu bytes)",
            changes, (unsigned)CODE_BASE, code.size);
    ok = true;
    for (unsigned i = 0; i < V2_TEXT_COUNT; ++i) {
        lt->have[i] = english_text(i, &program, &code, &lt->bytes[i]);
        if (!lt->have[i]) {
            V2_LOGE(LOG_TAG, "%s: not found in the patched program", v2_texts[i].id);
            ok = false;
        }
    }
    for (unsigned i = 0; i < V2_LAYOUT_COUNT; ++i) {
        if (!english_layout(i, &program, lt->layout[i])) {
            V2_LOGE(LOG_TAG, "%s: not found in the patched program", v2_layouts[i].id);
            ok = false;
        }
    }
    /* The status bar's changes: a "PATCH" list in its code, applied to file 301 once read. */
    if (ok && (!english_scripts(set, archive, archive_size, dir) ||
               !english_ending(archive, archive_size, &code, dir) ||
               image_at(&code, 0x111FFA, 8) == NULL ||
               !write_images(set, dir, image_at(&code, 0x111FFA, 8),
                             code.size - (0x111FFA - CODE_BASE), "English"))) {
        ok = false;
    }
done:
    free(program.data);
    free(program_bytes);
    free(code.data);
    free(archive);
    free(packed);
    return ok;
}

/* ---------------------------------------------------------------------------------------------
 * README.txt
 */

static const char k_readme[] =
    "Valis II - languages\n"
    "====================\n"
    "\n"
    "Each directory here is a language, named by its code (ja, en, fr, pt-br...).\n"
    "The game takes the language given with --lang CODE (default: en); a language\n"
    "it cannot find, or a text a language leaves out, is the original Japanese.\n"
    "\n"
    "  ja   the texts of the original game, read from the disk images\n"
    "  en   the English translation patch (M.I.J.E.T., 2009), read from the patch\n"
    "\n"
    "Both are written by valis2_lang from the disk images and the patch, which\n"
    "stay as they are: never edit them, they are written again by each build.\n"
    "The others were made by hand (fr: French, made from en), and so was the\n"
    "program's tutorial, tutorial.txt (in en and fr; other languages show the\n"
    "English one).\n"
    "\n"
    "A new language\n"
    "--------------\n"
    "\n"
    "Copy the directory en (or ja) to a new one named by the language's code,\n"
    "give its name and your credits in language.txt, translate the texts, and\n"
    "start the game with --lang CODE. The log tells which texts were taken from\n"
    "the language and what is wrong with a line.\n"
    "\n"
    "The files (UTF-8 text)\n"
    "----------------------\n"
    "\n"
    "  language.txt        the language's name and credits\n"
    "  val1.txt            the texts of the main program: menus, messages, equipment\n"
    "  opening.txt         the script of the opening, its subtitles in MOJI lines\n"
    "  cutscene_act1.txt   the scripts of the cutscenes after acts 1 and 2\n"
    "  cutscene_act2.txt\n"
    "  visual_act3.txt     the scripts of the visual scenes after acts 3, 4 and 5\n"
    "  visual_act4.txt\n"
    "  visual_act5.txt\n"
    "  ending.txt          the ending: subtitles and their timing, cast, ticker\n"
    "  tutorial.txt        the program's tutorial (its menu over a game): what\n"
    "                      the game's things are for, its marks told at its head\n"
    "  images/             pictures with text (status_bar.bmp: the labels of the\n"
    "                      status bar), as Windows bitmaps of the game's colours\n"
    "\n"
    "A file a language leaves out is the original's; a file that is the original\n"
    "as it is changes nothing. The subtitles (opening.txt, the subtitles of\n"
    "ending.txt) are taken from the language given with --subtitles CODE, by\n"
    "default the language of the texts (--subtitles off: none). A language with\n"
    "no images directory may take the pictures of another one, named in its\n"
    "language.txt: pictures = \"en\".\n"
    "\n"
    "The scripts\n"
    "-----------\n"
    "\n"
    "The scripts of the cutscenes are the game's own language (a command a line,\n"
    "the text of the dialogue between quotes after BUNS n, the hooks of each\n"
    "character in SEIGYO n blocks). The English translation rewrote them: its\n"
    "dialogue is ASCII, drawn half-width, each quoted line a line of the window,\n"
    "with its codes: # a pause drawn as nothing, & the end of a page, @ a comma\n"
    "drawn after its pause, _ a double quote; two capital letters such as ZM or\n"
    "YM are hooks (a mouth that moves...). Translate the quoted lines and keep\n"
    "the codes. The visual scenes' scripts are a command a line (a letter and its\n"
    "numbers) and the dialogue between quotes (see the head of those files).\n"
    "\n"
    "A character the game's character set lacks (an accented letter...) may be\n"
    "used in every text: the game draws it from the bitmap fonts (ISO 8859-1\n"
    "only: no oe ligature). There is room for 20 such characters in the dialogue\n"
    "of the scripts, the subtitles and the ticker, 18 in the console texts of\n"
    "val1.txt (printed, lines, list) and 66 in its full-width texts (written,\n"
    "records) and the cast. Past that, or without a glyph in the font, a\n"
    "character is shown as a question mark, and the log tells which.\n"
    "\n";

/* Two literals: one would pass the length a C compiler has to support. */
static const char k_readme_texts[] =
    "The texts\n"
    "---------\n"
    "\n"
    "Each text is an identifier, an equals sign and its value:\n"
    "\n"
    "  # a comment\n"
    "  menu.save =\n"
    "      \"Save Game\"\n"
    "      \"Do Not Save\"\n"
    "  menu.save.window = 3 6 13 7\n"
    "\n"
    "A text of one line may follow the equals sign; a text of several lines has\n"
    "one quoted line each, on the lines after it. In quotes, \\\" is a double quote\n"
    "and \\\\ a backslash. Numbers (places on the screen, in characters) follow the\n"
    "equals sign, and may go on on the next lines. The comment above each text\n"
    "tells where it shows and its kind:\n"
    "\n"
    "  written   drawn by the game's text writer, full-width only: an ASCII\n"
    "            character stands for its full-width form; a window wraps a\n"
    "            full line by itself; {disk} and {drive} are filled in\n"
    "  printed   one line of the console (half-width), with a length limit\n"
    "  lines     lines of the console of a fixed width (padded with spaces)\n"
    "  records   entries of a table, a fixed number of full-width characters\n"
    "  list      lines of the console, one under the other\n"
    "\n"
    "The pictures\n"
    "------------\n"
    "\n"
    "Open the bitmap in any image editor, change it, save it as a bitmap of the\n"
    "same size (24-bit or indexed). Each dot takes the closest of the picture's\n"
    "16 colours: draw with the colours it already has.\n";

static bool write_readme(const char *root)
{
    char path[V2_PATH_CAPACITY];
    char text[sizeof k_readme + sizeof k_readme_texts];

    memcpy(text, k_readme, sizeof k_readme - 1);
    memcpy(text + sizeof k_readme - 1, k_readme_texts, sizeof k_readme_texts);
    return v2_path_join(path, sizeof path, root, "README.txt") &&
           v2_fs_write_file(path, text, sizeof k_readme + sizeof k_readme_texts - 2);
}

/* ---------------------------------------------------------------------------------------------
 * Main
 */

static int run(int argc, char **argv, bool *pause)
{
    options opt;
    char rom_dir[V2_PATH_CAPACITY];
    char output[V2_PATH_CAPACITY];
    char dir[V2_PATH_CAPACITY];
    v2_disk_set set;
    image original = {0};
    language_texts lt;
    int code = 1;

    memset(&opt, 0, sizeof opt);
    opt.log_level = V2_LOG_INFO;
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
    V2_LOGI(LOG_TAG, "%s %s", TOOL_NAME, V2_VERSION_STRING);
    if (opt.rom_dir != NULL) {
        snprintf(rom_dir, sizeof rom_dir, "%s", opt.rom_dir);
    } else if (!v2_disk_set_find_rom_dir(rom_dir, sizeof rom_dir)) {
        V2_LOGE(LOG_TAG, "no \"rom\" directory found: give the directory of the disk images");
        v2_log_close();
        return 1;
    }
    if (opt.output != NULL) {
        snprintf(output, sizeof output, "%s", opt.output);
    } else {
        char parent[V2_PATH_CAPACITY];

        if (!v2_path_parent(parent, sizeof parent, rom_dir) ||
            !v2_path_join(output, sizeof output, parent, "lang")) {
            snprintf(output, sizeof output, "lang");
        }
    }
    if (v2_disk_set_open_dir(&set, rom_dir) == 0) {
        V2_LOGE(LOG_TAG, "no disk image could be mounted from %s", rom_dir);
        v2_log_close();
        return 1;
    }
    if (!read_program(&set, "VAL1.Z", &original) || !check_catalogue(&original)) {
        V2_LOGE(LOG_TAG, "the texts of the main program are not where they were looked for");
        goto done;
    }
    if (!v2_fs_make_dirs(output) || !write_readme(output)) {
        V2_LOGE(LOG_TAG, "cannot write to %s", output);
        goto done;
    }
    texts_of_original(&original, &lt);
    if (!make_dir(output, V2_LANGUAGE_ORIGINAL, dir, sizeof dir) ||
        !write_language_file(dir, "Japanese", "The original texts of the game (Telenet, 1989)") ||
        !write_val1_file(dir, "Japanese (the original game)", "the disk images", &lt) ||
        !original_scripts(&set, dir) || !original_ending(&set, dir) ||
        !write_images(&set, dir, NULL, 0, "Japanese")) {
        free_texts(&lt);
        goto done;
    }
    free_texts(&lt);
    V2_LOGI(LOG_TAG, "%s written (%u texts, %u layouts, %u scripts)", dir, (unsigned)V2_TEXT_COUNT,
            (unsigned)V2_LAYOUT_COUNT, (unsigned)V2_SCRIPT_COUNT);
    if (opt.patch_path != NULL) {
        if (!make_dir(output, "en", dir, sizeof dir) ||
            !english_from_patch(&set, opt.patch_path, &original, &lt, dir) ||
            !write_language_file(dir, "English",
                                 "English translation patch by M.I.J.E.T. (2009-10-11)") ||
            !write_val1_file(dir, "English", "the disk images and the English translation patch",
                             &lt)) {
            free_texts(&lt);
            goto done;
        }
        free_texts(&lt);
        V2_LOGI(LOG_TAG, "%s written", dir);
    }
    code = 0;
done:
    free(original.data);
    v2_disk_set_close(&set);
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
