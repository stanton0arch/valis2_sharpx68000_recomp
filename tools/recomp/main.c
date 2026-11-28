/*
 * valis2_recomp: translates the game's 68000 programs into C.
 *
 *   valis2_recomp --out DIR [--rom DIR] [--hints FILE] [--trace FILE]... [--chunks N]
 *       analyses the programs of the disk images as valis2_disasm does and
 *       writes DIR/native_code.h, DIR/native_code_NN.c (the functions, spread
 *       over N files) and DIR/native_modules.c (tables and module list);
 *   valis2_recomp --corpus FILE [--count N] [--seed S]
 *       writes the instruction corpus of the unit test instead.
 *
 * The generated sources derive from the game's code: they are produced on the
 * machine that holds the disk images and are never distributed.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/crc32.h"
#include "base/fs.h"
#include "base/log.h"
#include "disasm/disasm.h"
#include "disk/disk_set.h"
#include "game/programs.h"
#include "hle/hle_watch.h"
#include "recomp/recomp.h"
#include "v2_version.h"

#define LOG_TAG "recomp"
#define HINTS_PATH "tools/disasm/valis2.hints"

enum { MAX_TRACES = 32, MAX_CHUNKS = 64, Z_HEADER = 0x1C };

typedef struct options {
    const char *out;
    const char *rom;
    const char *hints;
    const char *traces[MAX_TRACES];
    unsigned trace_count;
    unsigned chunks;
    const char *corpus;
    unsigned count;
    uint32_t seed;
} options;

static void usage(void)
{
    printf("valis2_recomp %s - translates the game's 68000 programs into C\n"
           "\n"
           "  valis2_recomp --out DIR [--rom DIR] [--hints FILE] [--trace FILE]... [--chunks N]\n"
           "  valis2_recomp --corpus FILE [--count N] [--seed S]\n",
           V2_VERSION_STRING);
}

static bool parse(int argc, char **argv, options *o)
{
    o->chunks = 8;
    o->count = 4000;
    o->seed = 0x1D872B41u;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        const char *value = i + 1 < argc ? argv[i + 1] : NULL;

        if (strcmp(arg, "--help") == 0) {
            usage();
            exit(0);
        }
        if (value == NULL) {
            fprintf(stderr, "error: %s needs a value (see --help)\n", arg);
            return false;
        }
        ++i;
        if (strcmp(arg, "--out") == 0) {
            o->out = value;
        } else if (strcmp(arg, "--rom") == 0) {
            o->rom = value;
        } else if (strcmp(arg, "--hints") == 0) {
            o->hints = value;
        } else if (strcmp(arg, "--trace") == 0 && o->trace_count < MAX_TRACES) {
            o->traces[o->trace_count++] = value;
        } else if (strcmp(arg, "--chunks") == 0) {
            o->chunks = (unsigned)strtoul(value, NULL, 10);
        } else if (strcmp(arg, "--corpus") == 0) {
            o->corpus = value;
        } else if (strcmp(arg, "--count") == 0) {
            o->count = (unsigned)strtoul(value, NULL, 10);
        } else if (strcmp(arg, "--seed") == 0) {
            o->seed = (uint32_t)strtoul(value, NULL, 0);
        } else {
            fprintf(stderr, "error: unknown option '%s' (see --help)\n", arg);
            return false;
        }
    }
    if (o->chunks == 0 || o->chunks > MAX_CHUNKS) {
        fprintf(stderr, "error: --chunks takes 1 to %d\n", MAX_CHUNKS);
        return false;
    }
    if (o->corpus == NULL && o->out == NULL) {
        fprintf(stderr, "error: --out DIR or --corpus FILE is needed (see --help)\n");
        return false;
    }
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * Game programs
 */

typedef struct program_build {
    rc_module m;
    uint8_t *image;
    uint8_t *relocs;
    uint32_t *entries;
    size_t entry_count;
} program_build;

static bool add_decoded(rc_module *m, const uint8_t *bytes, size_t available, uint32_t pc)
{
    v2_m68k_insn insn;

    if (!v2_m68k_decode(bytes, available, pc, &insn)) {
        V2_LOGW(LOG_TAG, "%s: no valid instruction at $%06X", m->name, (unsigned)pc);
        return true;
    }
    return rc_add_insn(m, pc, &insn);
}

static bool prepare(program_build *b, const analysis *a, size_t index, const v2_disk_set *set)
{
    const module *src = &a->modules[index];
    rc_module *m = &b->m;
    const game_program *p = game_program_find(src->name);
    const uint32_t watched[] = V2_HLE_WATCHED_ADDRESSES;
    uint8_t *file = NULL;
    size_t file_size = 0;
    char error[256];
    uint32_t text_size;

    memset(b, 0, sizeof *b);
    snprintf(m->name, sizeof m->name, "%s", src->name);
    m->relocatable = src->exe.format == V2_EXE_X;
    m->link_base = src->base;
    m->prologue = m->relocatable ? 0 : Z_HEADER;
    m->text_size = text_size = src->exe.text_size;
    m->data_size = src->exe.data_size;
    m->span = m->prologue + text_size;
    if (p == NULL || !game_program_read(p, set, &file, &file_size, error, sizeof error)) {
        V2_LOGE(LOG_TAG, "%s: the program file cannot be read", src->name);
        return false;
    }
    m->file_crc = v2_crc32(file, file_size);
    m->file_size = (uint32_t)file_size;
    free(file);

    b->image = calloc(m->span + V2_M68K_MAX_LENGTH, 1);
    b->entries = calloc(text_size / 2 + 4, sizeof *b->entries);
    if (b->image == NULL || b->entries == NULL) {
        return false;
    }
    memcpy(b->image, src->header, m->prologue);
    memcpy(b->image + m->prologue, src->image, text_size);
    m->image = b->image;
    if (m->relocatable) {
        b->relocs = calloc(text_size + 1, 1);
        if (b->relocs == NULL) {
            return false;
        }
        for (uint32_t i = 0; i < text_size; ++i) {
            b->relocs[i] = (src->attr[i] & ATTR_RELOC) ? 4 : ((src->attr[i] & ATTR_RELOC_WORD) ? 2 : 0);
        }
        m->relocs = b->relocs;
    }
    for (size_t i = 0; i < a->hint_count; ++i) {
        const hint *h = &a->hints[i];

        if (h->kind == HINT_VOLATILE && h->module == index && m->volatile_count < RC_MAX_VOLATILE) {
            m->volatiles[m->volatile_count].start = h->start;
            m->volatiles[m->volatile_count].end = h->end;
            ++m->volatile_count;
        }
    }

    /* The header's branch to the text (GLANG is entered there). */
    if (m->prologue != 0) {
        if (!add_decoded(m, b->image, m->span, m->link_base - m->prologue)) {
            return false;
        }
        b->entries[b->entry_count++] = m->link_base - m->prologue;
    }
    b->entries[b->entry_count++] = src->entry;
    for (uint32_t offset = 0; offset < text_size; offset += 2) {
        const uint16_t at = src->attr[offset];
        const bool ran = src->executed != NULL && src->executed[offset] != 0;

        if (at & ATTR_INSN) {
            if (!add_decoded(m, b->image + m->prologue + offset, m->span - m->prologue - offset,
                             src->base + offset)) {
                return false;
            }
            if (at & (ATTR_FUNC | ATTR_ENTRY)) {
                b->entries[b->entry_count++] = src->base + offset;
            }
        } else if (ran && (at & ATTR_CODE) == 0) {
            /* Seen running in a trace, never reached by the analysis. */
            if (!add_decoded(m, b->image + m->prologue + offset, m->span - m->prologue - offset,
                             src->base + offset)) {
                return false;
            }
        }
    }
    return rc_finish(m, b->entries, b->entry_count, m->relocatable ? NULL : watched,
                     m->relocatable ? 0 : sizeof watched / sizeof watched[0]);
}

static void release(program_build *b)
{
    rc_free(&b->m);
    free(b->image);
    free(b->relocs);
    free(b->entries);
}

static FILE *create(const char *dir, const char *name)
{
    char path[V2_PATH_CAPACITY];
    FILE *f;

    if (!v2_path_join(path, sizeof path, dir, name)) {
        return NULL;
    }
    f = v2_fs_open(path, "wb");
    if (f == NULL) {
        V2_LOGE(LOG_TAG, "cannot create %s: %s", path, strerror(errno));
    }
    return f;
}

static const char k_notice[] =
    "/*\n"
    " * Native code of the game's programs, written by valis2_recomp from the disk\n"
    " * images: derived from the game's code, not to be distributed or edited.\n"
    " */\n";

static int translate(const options *o)
{
    char rom[V2_PATH_CAPACITY];
    char hints[V2_PATH_CAPACITY];
    v2_disk_set *set = calloc(1, sizeof *set);
    analysis *a = calloc(1, sizeof *a);
    FILE *chunks[MAX_CHUNKS] = {NULL};
    size_t chunk_size[MAX_CHUNKS] = {0};
    FILE *header = NULL;
    FILE *tables = NULL;
    const char *names[MAX_MODULES];
    size_t written = 0;
    unsigned applied = 0;
    int code = 1;

    if (set == NULL || a == NULL) {
        goto done;
    }
    if (o->rom != NULL) {
        snprintf(rom, sizeof rom, "%s", o->rom);
    } else if (!v2_disk_set_find_rom_dir(rom, sizeof rom)) {
        V2_LOGE(LOG_TAG, "no \"rom\" directory found: give it with --rom");
        goto done;
    }
    if (v2_disk_set_open_dir(set, rom) == 0) {
        V2_LOGE(LOG_TAG, "no readable disk image in %s", rom);
        goto done;
    }
    a->speculate = true;
    if (modules_load(a, set) == 0) {
        V2_LOGE(LOG_TAG, "none of the game's programs could be read");
        goto done;
    }
    if (o->hints != NULL) {
        snprintf(hints, sizeof hints, "%s", o->hints);
    } else {
        char parent[V2_PATH_CAPACITY];

        if (!v2_path_parent(parent, sizeof parent, rom) ||
            !v2_path_join(hints, sizeof hints, parent, HINTS_PATH)) {
            hints[0] = '\0';
        }
    }
    if (hints[0] != '\0' && v2_fs_is_file(hints)) {
        if (!modules_read_hints(a, hints, &applied)) {
            V2_LOGE(LOG_TAG, "cannot read the hints %s", hints);
            goto done;
        }
        V2_LOGI(LOG_TAG, "hints: %s (%u applied)", hints, applied);
    }
    analyze_all(a);
    if (o->trace_count != 0) {
        coverage_input input;

        memset(&input, 0, sizeof input);
        for (unsigned i = 0; i < o->trace_count; ++i) {
            if (!coverage_read(a, o->traces[i], &input)) {
                V2_LOGW(LOG_TAG, "cannot read the trace %s", o->traces[i]);
            }
        }
        V2_LOGI(LOG_TAG, "traces: %u read, %u executed addresses", input.files, input.lines);
    }

    if (!v2_fs_make_dirs(o->out)) {
        V2_LOGE(LOG_TAG, "cannot create %s", o->out);
        goto done;
    }
    header = create(o->out, "native_code.h");
    tables = create(o->out, "native_modules.c");
    for (unsigned i = 0; i < o->chunks; ++i) {
        char name[32];

        snprintf(name, sizeof name, "native_code_%02u.c", i);
        chunks[i] = create(o->out, name);
        if (chunks[i] == NULL) {
            goto done;
        }
        fprintf(chunks[i], "%s#include \"native_code.h\"\n", k_notice);
    }
    if (header == NULL || tables == NULL) {
        goto done;
    }
    fprintf(header, "%s#ifndef V2N_NATIVE_CODE_H\n#define V2N_NATIVE_CODE_H\n\n"
                    "#include \"native/native_rt.h\"\n",
            k_notice);
    fprintf(tables, "%s#include \"native_code.h\"\n", k_notice);
    {
        rc_output out = {chunks, o->chunks, chunk_size, header, tables};

        for (size_t i = 0; i < a->module_count; ++i) {
            program_build b;

            if (!a->modules[i].present) {
                continue;
            }
            if (!prepare(&b, a, i, set)) {
                V2_LOGE(LOG_TAG, "%s: cannot be translated", a->modules[i].name);
                release(&b);
                goto done;
            }
            rc_write_module(&b.m, &out);
            names[written++] = a->modules[i].name;
            release(&b);
        }
    }
    fprintf(header, "\n#endif\n");
    fprintf(tables, "\nconst v2_native_module *const v2_native_registry[%zu] = {",
            written != 0 ? written : 1);
    for (size_t i = 0; i < written; ++i) {
        fprintf(tables, "\n    &v2n_module_%s,", names[i]);
    }
    fprintf(tables, "%s\n};\nconst size_t v2_native_registry_count = %zu;\n",
            written == 0 ? "\n    NULL," : "", written);
    code = 0;
    V2_LOGI(LOG_TAG, "%zu programs translated into %s", written, o->out);

done:
    for (unsigned i = 0; i < o->chunks; ++i) {
        if (chunks[i] != NULL && fclose(chunks[i]) != 0) {
            code = 1;
        }
    }
    if (header != NULL && fclose(header) != 0) {
        code = 1;
    }
    if (tables != NULL && fclose(tables) != 0) {
        code = 1;
    }
    if (a != NULL) {
        modules_free(a);
    }
    if (set != NULL) {
        v2_disk_set_close(set);
    }
    free(a);
    free(set);
    return code;
}

int main(int argc, char **argv)
{
    options o;

    memset(&o, 0, sizeof o);
    if (!parse(argc, argv, &o)) {
        return 2;
    }
    v2_log_set_level(V2_LOG_INFO);
    v2_log_set_stderr(true);
    if (o.corpus != NULL) {
        if (!rc_write_corpus(o.corpus, o.count, o.seed)) {
            fprintf(stderr, "error: cannot write %s\n", o.corpus);
            return 1;
        }
        return 0;
    }
    return translate(&o);
}
