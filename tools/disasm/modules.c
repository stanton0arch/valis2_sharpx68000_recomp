/*
 * The game's programs: loading from the disk set, address lookup, hints.
 */
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/compiler.h"
#include "base/fs.h"
#include "base/log.h"
#include "game/programs.h"
#include "disasm/disasm.h"

#define LOG_TAG "disasm"

uint16_t attr_at(const module *m, uint32_t address)
{
    return module_contains(m, address) ? m->attr[address - m->base] : 0;
}

bool module_contains(const module *m, uint32_t address)
{
    return m->present && address >= m->base && address < m->end;
}

const module *modules_find(const analysis *a, uint32_t address, const module *except)
{
    /* Text and data first: a bss may cover another program's sections. */
    for (size_t i = 0; i < a->module_count; ++i) {
        const module *m = &a->modules[i];

        if (m != except && m->present && address >= m->base && address < m->data_end) {
            return m;
        }
    }
    for (size_t i = 0; i < a->module_count; ++i) {
        const module *m = &a->modules[i];

        if (m != except && module_contains(m, address)) {
            return m;
        }
    }
    return NULL;
}

static void mark_relocation(void *context, uint32_t offset, unsigned width)
{
    module *m = context;

    m->attr[offset] |= width == 4 ? ATTR_RELOC : ATTR_RELOC_WORD;
}

static bool load_module(module *m, const v2_disk_set *set, const game_program *p)
{
    uint8_t *file = NULL;
    size_t size = 0;
    v2_exe_status status;
    size_t image_size;
    const uint32_t load = p->analysis_base;

    if (!game_program_read(p, set, &file, &size, m->error, sizeof m->error)) {
        return false;
    }
    status = v2_exe_parse(file, size, &m->exe);
    if (status != V2_EXE_OK) {
        snprintf(m->error, sizeof m->error, "%s: %s", m->path, v2_exe_status_text(status));
        free(file);
        return false;
    }
    m->header_size = m->exe.format == V2_EXE_X ? V2_EXE_X_HEADER_SIZE : V2_EXE_Z_HEADER_SIZE;
    memcpy(m->header, file, m->header_size);
    if (m->exe.format == V2_EXE_X) {
        m->base = load;
        m->entry = load + (m->exe.entry - m->exe.base);
    } else {
        m->base = m->exe.base & V2_M68K_ADDRESS_MASK;
        m->entry = m->base;
    }
    m->text_end = m->base + m->exe.text_size;
    m->data_end = m->text_end + m->exe.data_size;
    m->end = m->data_end + m->exe.bss_size;
    image_size = (size_t)(m->end - m->base);
    m->image = malloc(image_size > 0 ? image_size : 1);
    m->attr = calloc(image_size > 0 ? image_size : 1, sizeof *m->attr);
    if (m->image == NULL || m->attr == NULL) {
        snprintf(m->error, sizeof m->error, "out of memory");
        free(file);
        return false;
    }
    status = v2_exe_load(file, size, &m->exe, m->base, m->image, image_size);
    if (status == V2_EXE_OK) {
        status = v2_exe_relocations(file, size, &m->exe, mark_relocation, m);
    }
    free(file);
    if (status != V2_EXE_OK) {
        snprintf(m->error, sizeof m->error, "%s: %s", m->path, v2_exe_status_text(status));
        return false;
    }
    return true;
}

size_t modules_load(analysis *a, const v2_disk_set *set)
{
    size_t loaded = 0;

    for (size_t i = 0; i < game_program_count() && a->module_count < MAX_MODULES; ++i) {
        const game_program *p = game_program_at(i);
        module *m = &a->modules[a->module_count++];

        memset(m, 0, sizeof *m);
        snprintf(m->name, sizeof m->name, "%s", p->name);
        snprintf(m->path, sizeof m->path, "%s", p->path);
        m->disk = p->disk;
        m->packed = game_program_packed(p);
        m->present = load_module(m, set, p);
        if (m->present) {
            ++loaded;
            V2_LOGI(LOG_TAG, "%-8s disk %u %-10s %s $%06X-$%06X (text %u, data %u, bss %u)",
                    m->name, m->disk, m->path, v2_exe_format_name(m->exe.format), (unsigned)m->base,
                    (unsigned)m->end, (unsigned)m->exe.text_size, (unsigned)m->exe.data_size,
                    (unsigned)m->exe.bss_size);
        } else {
            free(m->image);
            free(m->attr);
            m->image = NULL;
            m->attr = NULL;
            V2_LOGW(LOG_TAG, "%s not analysed: %s", m->name, m->error);
        }
    }
    return loaded;
}

void modules_free(analysis *a)
{
    for (size_t i = 0; i < a->module_count; ++i) {
        free(a->modules[i].image);
        free(a->modules[i].attr);
        free(a->modules[i].xrefs);
        free(a->modules[i].names);
        free(a->modules[i].executed);
    }
    free(a->events);
    a->events = NULL;
    a->event_count = 0;
    a->event_capacity = 0;
    a->module_count = 0;
}

/* ---------------------------------------------------------------------------------------------
 * Hints
 */

static bool parse_address(const char *text, uint32_t *value)
{
    char *end;
    unsigned long v;

    if (text[0] == '$') {
        ++text;
    } else if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        text += 2;
    }
    if (!isxdigit((unsigned char)text[0])) {
        return false;
    }
    errno = 0;
    v = strtoul(text, &end, 16);
    if (errno != 0 || *end != '\0' || v > 0xFFFFFFUL) {
        return false;
    }
    *value = (uint32_t)v;
    return true;
}

static int module_index(const analysis *a, const char *name)
{
    for (size_t i = 0; i < a->module_count; ++i) {
        const char *n = a->modules[i].name;
        size_t j = 0;

        while (n[j] != '\0' && toupper((unsigned char)n[j]) == toupper((unsigned char)name[j])) {
            ++j;
        }
        if (n[j] == '\0' && name[j] == '\0') {
            return (int)i;
        }
    }
    return -1;
}

/*
 * A name must be an assembler identifier that cannot be taken for a register
 * or for one of the labels the tools generate.
 */
static bool valid_label_name(const char *name)
{
    static const char *const reserved[] = {"sp",         "pc",         "sr",        "ccr",
                                           "usp",        "text_start", "data_start", "bss_start",
                                           "bss_end",    "header"};
    static const char *const generated[] = {"sub_", "ent_", "loc_", "dat_", "bss_"};
    const size_t length = strlen(name);

    if (length == 0 || length >= LABEL_CAPACITY ||
        !(isalpha((unsigned char)name[0]) || name[0] == '_')) {
        return false;
    }
    for (size_t i = 1; i < length; ++i) {
        if (!(isalnum((unsigned char)name[i]) || name[i] == '_')) {
            return false;
        }
    }
    if (length == 2 && (name[0] == 'd' || name[0] == 'a' || name[0] == 'D' || name[0] == 'A') &&
        name[1] >= '0' && name[1] <= '7') {
        return false;
    }
    for (size_t i = 0; i < V2_ARRAY_COUNT(reserved); ++i) {
        const char *r = reserved[i];
        size_t j = 0;

        while (r[j] != '\0' && tolower((unsigned char)name[j]) == r[j]) {
            ++j;
        }
        if (r[j] == '\0' && name[j] == '\0') {
            return false;
        }
    }
    for (size_t i = 0; i < V2_ARRAY_COUNT(generated); ++i) {
        if (strncmp(name, generated[i], 4) == 0 && length == 10) {
            return false;
        }
    }
    return true;
}

bool modules_read_hints(analysis *a, const char *path, unsigned *applied)
{
    FILE *f = v2_fs_open(path, "rb");
    char line[256];
    unsigned number = 0;

    *applied = 0;
    if (f == NULL) {
        return false;
    }
    while (fgets(line, sizeof line, f) != NULL) {
        char *words[4] = {NULL, NULL, NULL, NULL};
        char *comment = strchr(line, '#');
        char *cursor = line;
        size_t count = 0;
        int index;
        hint h;

        ++number;
        if (comment != NULL) {
            *comment = '\0';
        }
        while (count < 4) {
            while (*cursor == ' ' || *cursor == '\t' || *cursor == '\r' || *cursor == '\n') {
                ++cursor;
            }
            if (*cursor == '\0') {
                break;
            }
            words[count++] = cursor;
            while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t' && *cursor != '\r' &&
                   *cursor != '\n') {
                ++cursor;
            }
            if (*cursor != '\0') {
                *cursor++ = '\0';
            }
        }
        if (count == 0) {
            continue;
        }
        memset(&h, 0, sizeof h);
        index = count >= 3 ? module_index(a, words[0]) : -1;
        if (index < 0 || !parse_address(words[2], &h.start)) {
            V2_LOGW(LOG_TAG, "%s:%u: ignored (expected MODULE KIND ADDRESS)", path, number);
            continue;
        }
        h.module = (uint8_t)index;
        if (strcmp(words[1], "entry") == 0 && count == 3) {
            h.kind = HINT_ENTRY;
        } else if (strcmp(words[1], "noreturn") == 0 && count == 3) {
            h.kind = HINT_NORETURN;
        } else if (strcmp(words[1], "data") == 0 && count == 4 && parse_address(words[3], &h.end) &&
                   h.end > h.start) {
            h.kind = HINT_DATA;
        } else if (strcmp(words[1], "volatile") == 0 && count == 4 &&
                   parse_address(words[3], &h.end) && h.end > h.start) {
            h.kind = HINT_VOLATILE;
        } else if (strcmp(words[1], "name") == 0 && count == 4) {
            if (!valid_label_name(words[3])) {
                V2_LOGW(LOG_TAG, "%s:%u: ignored ('%s' cannot be a label)", path, number,
                        words[3]);
                continue;
            }
            h.kind = HINT_NAME;
            snprintf(h.name, sizeof h.name, "%s", words[3]);
        } else {
            V2_LOGW(LOG_TAG, "%s:%u: ignored (unknown kind or bad arguments)", path, number);
            continue;
        }
        if (a->hint_count == MAX_HINTS) {
            V2_LOGW(LOG_TAG, "%s: more than %d hints, the rest is ignored", path, MAX_HINTS);
            break;
        }
        a->hints[a->hint_count++] = h;
        ++*applied;
    }
    fclose(f);
    return true;
}

static int compare_names(const void *left, const void *right)
{
    const named_address *l = left;
    const named_address *r = right;

    return l->address < r->address ? -1 : (l->address > r->address ? 1 : 0);
}

static bool name_taken(const module *m, const hint *h)
{
    for (size_t i = 0; i < m->name_count; ++i) {
        if (m->names[i].address == h->start || strcmp(m->names[i].name, h->name) == 0) {
            return true;
        }
    }
    return false;
}

void modules_apply_names(analysis *a)
{
    for (size_t index = 0; index < a->module_count; ++index) {
        module *m = &a->modules[index];
        size_t wanted = 0;

        if (!m->present) {
            continue;
        }
        for (size_t i = 0; i < a->hint_count; ++i) {
            wanted += (a->hints[i].kind == HINT_NAME && a->hints[i].module == index) ? 1u : 0u;
        }
        if (wanted == 0) {
            continue;
        }
        m->names = calloc(wanted, sizeof *m->names);
        if (m->names == NULL) {
            V2_LOGW(LOG_TAG, "%s: out of memory, names ignored", m->name);
            continue;
        }
        for (size_t i = 0; i < a->hint_count; ++i) {
            const hint *h = &a->hints[i];
            uint16_t at;

            if (h->kind != HINT_NAME || h->module != index) {
                continue;
            }
            if (!module_contains(m, h->start)) {
                V2_LOGW(LOG_TAG, "%s: name %s ignored, $%06X is outside the program", m->name,
                        h->name, (unsigned)h->start);
                continue;
            }
            at = m->attr[h->start - m->base];
            if ((at & ATTR_CODE) != 0 && (at & ATTR_INSN) == 0) {
                V2_LOGW(LOG_TAG, "%s: name %s ignored, $%06X is inside an instruction", m->name,
                        h->name, (unsigned)h->start);
                continue;
            }
            if (name_taken(m, h)) {
                V2_LOGW(LOG_TAG, "%s: name %s ignored, the name or the address $%06X has one already",
                        m->name, h->name, (unsigned)h->start);
                continue;
            }
            m->names[m->name_count].address = h->start;
            m->names[m->name_count].name = h->name;
            ++m->name_count;
            m->attr[h->start - m->base] |= ATTR_LABEL;
        }
        qsort(m->names, m->name_count, sizeof *m->names, compare_names);
    }
}
