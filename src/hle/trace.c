/*
 * Execution trace.
 */
#include "hle/trace.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/crc32.h"
#include "base/fs.h"
#include "base/log.h"
#include "formats/human_exe.h"
#include "game/programs.h"

#define LOG_TAG "trace"

typedef struct trace_line {
    char name[16];
    uint32_t address;
    uint8_t current; /* executed during this run */
} trace_line;

typedef struct line_list {
    trace_line *items;
    size_t count;
    size_t capacity;
} line_list;

static bool list_add(line_list *list, const char *name, uint32_t address, bool current)
{
    trace_line *line;

    if (list->count == list->capacity) {
        const size_t capacity = list->capacity ? list->capacity * 2 : 4096;
        trace_line *items = realloc(list->items, capacity * sizeof *items);

        if (items == NULL) {
            return false;
        }
        list->items = items;
        list->capacity = capacity;
    }
    line = &list->items[list->count++];
    snprintf(line->name, sizeof line->name, "%s", name);
    line->address = address;
    line->current = current ? 1 : 0;
    return true;
}

static int compare_lines(const void *a, const void *b)
{
    const trace_line *x = a;
    const trace_line *y = b;
    const int names = strcmp(x->name, y->name);

    if (names != 0) {
        return names;
    }
    return x->address < y->address ? -1 : (x->address > y->address ? 1 : 0);
}

static bool same_name(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        if (toupper((unsigned char)*a) != toupper((unsigned char)*b)) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == *b;
}

/* ---------------------------------------------------------------------------------------------
 * Known programs
 */

bool v2_trace_init(v2_trace *t, v2_m68k_cpu *cpu, const v2_disk_set *disks)
{
    memset(t, 0, sizeof *t);
    t->cpu = cpu;
    t->exec_map = calloc(1, V2_M68K_EXEC_MAP_SIZE);
    if (t->exec_map == NULL) {
        return false;
    }
    cpu->exec_map = t->exec_map;
    for (size_t i = 0; i < game_program_count() && t->known_count < V2_TRACE_KNOWN_MAX; ++i) {
        const game_program *p = game_program_at(i);
        v2_trace_known *k = &t->known[t->known_count];
        char error[256];
        v2_exe_info info;

        if (!game_program_read(p, disks, &k->file, &k->size, error, sizeof error)) {
            V2_LOGW(LOG_TAG, "%s: %s; it will not be recognised in memory", p->name, error);
            continue;
        }
        if (v2_exe_parse(k->file, k->size, &info) != V2_EXE_OK) {
            /* A patched disk may hold it packed: the patch's loader unpacks it in memory. */
            V2_LOGI(LOG_TAG, "%s: not a plain program on its disk; its code will not be recognised "
                             "in memory",
                    p->name);
            free(k->file);
            k->file = NULL;
            continue;
        }
        snprintf(k->name, sizeof k->name, "%s", p->name);
        k->text_size = info.text_size;
        k->data_size = info.data_size;
        k->relocatable = info.format == V2_EXE_X;
        k->load_address = k->relocatable ? 0 : info.base;
        k->listing_base = k->relocatable ? p->analysis_base : info.base;
        k->crc = v2_crc32(k->file, k->size);
        ++t->known_count;
    }
    V2_LOGD(LOG_TAG, "%zu programs known for identification", t->known_count);
    return true;
}

void v2_trace_free(v2_trace *t)
{
    if (t->cpu != NULL && t->cpu->exec_map == t->exec_map) {
        t->cpu->exec_map = NULL;
    }
    free(t->exec_map);
    for (size_t i = 0; i < t->count; ++i) {
        free(t->module[i].bitmap);
    }
    for (size_t i = 0; i < t->known_count; ++i) {
        free(t->known[i].file);
    }
    memset(t, 0, sizeof *t);
}

const v2_trace_known *v2_trace_find(const v2_trace *t, const char *name)
{
    for (size_t i = 0; i < t->known_count; ++i) {
        if (same_name(t->known[i].name, name)) {
            return &t->known[i];
        }
    }
    return NULL;
}

const v2_trace_known *v2_trace_identify(const v2_trace *t, const uint8_t *ram, size_t ram_size,
                                        uint32_t header_address, size_t *data_differences)
{
    for (size_t i = 0; i < t->known_count; ++i) {
        const v2_trace_known *k = &t->known[i];
        const size_t code = V2_EXE_Z_HEADER_SIZE + (size_t)k->text_size;
        size_t differences = 0;

        if (k->relocatable || k->load_address != header_address + V2_EXE_Z_HEADER_SIZE) {
            continue;
        }
        if ((size_t)header_address + k->size > ram_size || code > k->size) {
            continue;
        }
        if (memcmp(ram + header_address, k->file, code) != 0) {
            continue;
        }
        for (size_t j = code; j < k->size; ++j) {
            differences += ram[header_address + j] != k->file[j];
        }
        if (data_differences != NULL) {
            *data_differences = differences;
        }
        return k;
    }
    return NULL;
}

/* ---------------------------------------------------------------------------------------------
 * Modules
 */

static inline bool exec_bit(const uint8_t *map, uint32_t address)
{
    return (map[address >> 4] >> ((address >> 1) & 7u)) & 1u;
}

static inline void clear_exec_bit(uint8_t *map, uint32_t address)
{
    map[address >> 4] &= (uint8_t)~(1u << ((address >> 1) & 7u));
}

/* Moves the executed addresses of a module's range from the CPU map into the module. */
static void flush_module(v2_trace *t, v2_trace_module *mod)
{
    for (uint32_t offset = 0; offset < mod->size; offset += 2) {
        const uint32_t address = (mod->start + offset) & V2_M68K_ADDRESS_MASK;

        if (exec_bit(t->exec_map, address)) {
            mod->bitmap[offset >> 4] |= (uint8_t)(1u << ((offset >> 1) & 7u));
            clear_exec_bit(t->exec_map, address);
        }
    }
}

static bool overlaps(uint32_t a, uint32_t a_size, uint32_t b, uint32_t b_size)
{
    return a < b + b_size && b < a + a_size;
}

void v2_trace_activate(v2_trace *t, const char *name, uint32_t start, uint32_t size,
                       uint32_t listing_base)
{
    v2_trace_module *mod = NULL;

    for (size_t i = 0; i < t->count; ++i) {
        v2_trace_module *other = &t->module[i];

        if (other->active && overlaps(other->start, other->size, start, size)) {
            flush_module(t, other);
            other->active = false;
        }
    }
    /* Code that ran in the range while no program was known there. */
    for (uint32_t offset = 0; offset < size; offset += 2) {
        const uint32_t address = (start + offset) & V2_M68K_ADDRESS_MASK;

        if (exec_bit(t->exec_map, address)) {
            ++t->unattributed;
            clear_exec_bit(t->exec_map, address);
        }
    }
    for (size_t i = 0; i < t->count; ++i) {
        v2_trace_module *candidate = &t->module[i];

        if (same_name(candidate->name, name) && candidate->start == start &&
            candidate->size == size && candidate->listing_base == listing_base) {
            mod = candidate;
            break;
        }
    }
    if (mod == NULL) {
        if (t->count == V2_TRACE_MAX_MODULES) {
            V2_LOGW(LOG_TAG, "too many program activations; %s is not traced", name);
            return;
        }
        mod = &t->module[t->count];
        memset(mod, 0, sizeof *mod);
        mod->bitmap = calloc(1, size / 16 + 2);
        if (mod->bitmap == NULL) {
            return;
        }
        snprintf(mod->name, sizeof mod->name, "%s", name);
        mod->start = start;
        mod->size = size;
        mod->listing_base = listing_base;
        ++t->count;
    }
    mod->active = true;
    ++mod->activations;
    V2_LOGI(LOG_TAG, "%s active at $%06X-$%06X (listing addresses $%06X-$%06X)", name, start,
            start + size - 1, listing_base, listing_base + size - 1);
}

/* ---------------------------------------------------------------------------------------------
 * Trace file
 */

static void read_previous(line_list *list, const char *path)
{
    uint8_t *data = NULL;
    size_t size = 0;
    size_t i = 0;

    if (!v2_fs_is_file(path) || !v2_fs_read_file(path, 64u * 1024u * 1024u, &data, &size)) {
        return;
    }
    while (i < size) {
        char line[96];
        size_t length = 0;
        char *tab;

        while (i < size && data[i] != '\n') {
            if (length + 1 < sizeof line && data[i] != '\r') {
                line[length++] = (char)data[i];
            }
            ++i;
        }
        ++i;
        line[length] = '\0';
        if (line[0] == '#' || line[0] == '\0') {
            continue;
        }
        tab = strchr(line, '\t');
        if (tab != NULL) {
            const char *number = tab + 1;
            char *end = NULL;
            unsigned long address;

            *tab = '\0';
            if (*number == '$') {
                ++number;
            }
            address = strtoul(number, &end, 16);
            if (end != number && line[0] != '\0') {
                list_add(list, line, (uint32_t)address, false);
            }
        }
    }
    free(data);
}

bool v2_trace_write(v2_trace *t, const char *path)
{
    line_list list = {NULL, 0, 0};
    size_t written = 0;
    FILE *file;

    for (size_t i = 0; i < t->count; ++i) {
        if (t->module[i].active) {
            flush_module(t, &t->module[i]);
        }
    }
    read_previous(&list, path);
    for (size_t i = 0; i < t->count; ++i) {
        const v2_trace_module *mod = &t->module[i];

        for (uint32_t offset = 0; offset < mod->size; offset += 2) {
            if ((mod->bitmap[offset >> 4] >> ((offset >> 1) & 7u)) & 1u) {
                list_add(&list, mod->name, mod->listing_base + offset, true);
            }
        }
    }
    /* Anything left ran outside every known program: listed with its runtime address. */
    for (uint32_t address = 0; address < (1u << 24); address += 2) {
        if (exec_bit(t->exec_map, address)) {
            list_add(&list, "?", address, true);
        }
    }
    if (list.count > 0) {
        qsort(list.items, list.count, sizeof *list.items, compare_lines);
    }

    file = v2_fs_open(path, "wb");
    if (file == NULL) {
        V2_LOGW(LOG_TAG, "cannot write %s: %s", path, strerror(errno));
        free(list.items);
        return false;
    }
    fprintf(file, "# Valis II execution trace: one executed instruction per line.\n"
                  "# MODULE<TAB>ADDRESS, addresses numbered as in the valis2_disasm listings;\n"
                  "# module ? lists code that ran outside the known programs (runtime address).\n");
    for (size_t i = 0; i < list.count;) {
        const trace_line *first = &list.items[i];
        size_t j = i;
        size_t total = 0;
        size_t current = 0;

        while (j < list.count && strcmp(list.items[j].name, first->name) == 0) {
            const uint32_t address = list.items[j].address;
            bool now = false;

            while (j < list.count && strcmp(list.items[j].name, first->name) == 0 &&
                   list.items[j].address == address) {
                now = now || list.items[j].current;
                ++j;
            }
            fprintf(file, "%s\t%06X\n", first->name, address);
            ++total;
            ++written;
            if (now) {
                ++current;
            }
        }
        V2_LOGI(LOG_TAG, "%-8s %6zu instructions interpreted in this run, %6zu in the trace file",
                first->name, current, total);
        i = j;
    }
    fclose(file);
    if (t->unattributed > 0) {
        V2_LOGI(LOG_TAG, "%llu instruction addresses ran before their program was identified",
                (unsigned long long)t->unattributed);
    }
    V2_LOGI(LOG_TAG, "trace written to %s (%zu lines)", path, written);
    free(list.items);
    return true;
}
