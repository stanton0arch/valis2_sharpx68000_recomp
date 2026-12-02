/*
 * Native code: active modules, lookup, comparison with the interpreter.
 */
#include "native/native.h"
#include "native/native_internal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/log.h"

#define LOG_TAG "native"

enum {
    CHECK_LOGGED = 20, /* comparisons that differ, logged in detail */
    JOURNAL_INITIAL = 4096
};

typedef v2_native_slot slot;
typedef v2_native_journal_entry journal_entry;
typedef v2_native_journal journal;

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
 * Lookup
 */

static uint32_t range_start(const slot *s)
{
    return s->text - s->m->prologue;
}

static bool slot_holds(const slot *s, uint32_t pc)
{
    return s->active && pc - range_start(s) < s->m->span;
}

static v2_native_fn lookup(v2_native *n, uint32_t pc, slot **found)
{
    slot *s = n->last;
    const v2_native_entry *e;
    uint32_t offset;

    pc &= V2_M68K_ADDRESS_MASK;
    if (s == NULL || !slot_holds(s, pc)) {
        s = NULL;
        for (size_t i = 0; i < n->count; ++i) {
            if (slot_holds(&n->slots[i], pc)) {
                s = &n->slots[i];
                break;
            }
        }
        if (s == NULL) {
            return NULL;
        }
        n->last = s;
    }
    offset = pc - range_start(s);
    e = &s->m->entries[offset >> 1];
    if (e->function == 0 || (pc & 1u) != 0 || pc + 1 >= n->ram_size) {
        return NULL;
    }
    if ((uint16_t)(n->ram[pc] << 8 | n->ram[pc + 1]) != e->opcode) {
        if (s->mismatches++ == 0) {
            V2_LOGW(LOG_TAG, "%s: the code at $%06X is not the one translated: interpreted",
                    s->m->name, (unsigned)pc);
        }
        return NULL;
    }
    if (found != NULL) {
        *found = s;
    }
    return s->m->functions[e->function - 1];
}

v2_native_fn v2_native_find(v2_m68k_cpu *cpu, uint32_t pc)
{
    v2_native *n = cpu->native_context;

    if (n == NULL || cpu->native_enter == NULL) {
        return NULL;
    }
    /* A watched address goes through the run loop, which calls the watcher first. */
    for (unsigned i = 0; i < cpu->watch_count; ++i) {
        if (cpu->watch[i] == (pc & V2_M68K_ADDRESS_MASK)) {
            return NULL;
        }
    }
    return lookup(n, pc, NULL);
}

/* ---------------------------------------------------------------------------------------------
 * Comparison with the interpreter
 */

static journal_entry *journal_add(journal *j)
{
    if (j->count == j->capacity) {
        const size_t capacity = j->capacity != 0 ? j->capacity * 2 : JOURNAL_INITIAL;
        journal_entry *grown = realloc(j->e, capacity * sizeof *grown);

        if (grown == NULL) {
            j->overflow = true;
            return NULL;
        }
        j->e = grown;
        j->capacity = capacity;
    }
    return &j->e[j->count++];
}

static void note_write(journal *j, uint32_t address, uint32_t value, uint32_t old)
{
    journal_entry *e = journal_add(j);

    if (e != NULL) {
        memset(e, 0, sizeof *e);
        e->address = address;
        e->value = value;
        e->old = old;
        e->size = 1;
        e->write = 1;
    }
}

static void note_device(v2_native *n, uint32_t address, unsigned size, bool write, uint32_t value)
{
    journal_entry *e = journal_add(&n->native_log);

    if (e != NULL) {
        memset(e, 0, sizeof *e);
        e->address = address;
        e->value = value;
        e->cycle = n->cpu->cycles;
        e->size = (uint8_t)size;
        e->write = write ? 1 : 0;
        e->device = 1;
    }
}

/* The bus of a native run: devices reached and logged, main memory writes logged. */
static uint8_t record_read8(void *context, uint32_t a)
{
    v2_native *n = context;
    uint8_t v;

    if (a < n->ram_size) {
        return n->ram[a];
    }
    v = n->real_bus.read8(n->real_bus.context, a);
    note_device(n, a, 1, false, v);
    return v;
}

static uint16_t record_read16(void *context, uint32_t a)
{
    v2_native *n = context;
    uint16_t v;

    if (a < n->ram_size) {
        return (uint16_t)(n->ram[a] << 8 | n->ram[a + 1]);
    }
    v = n->real_bus.read16(n->real_bus.context, a);
    note_device(n, a, 2, false, v);
    return v;
}

static void record_write8(void *context, uint32_t a, uint8_t v)
{
    v2_native *n = context;

    if (a < n->ram_size) {
        note_write(&n->native_log, a, v, n->ram[a]);
        n->ram[a] = v;
        return;
    }
    note_device(n, a, 1, true, v);
    n->real_bus.write8(n->real_bus.context, a, v);
}

static void record_write16(void *context, uint32_t a, uint16_t v)
{
    v2_native *n = context;

    if (a < n->ram_size) {
        record_write8(context, a, (uint8_t)(v >> 8));
        record_write8(context, a + 1, (uint8_t)v);
        return;
    }
    note_device(n, a, 2, true, v);
    n->real_bus.write16(n->real_bus.context, a, v);
}

/* The bus of the interpreter's run: the same device accesses replayed, never repeated. */
static void replay_problem(v2_native *n, const char *what, uint32_t address)
{
    if (!n->replay_differs) {
        n->replay_differs = true;
        snprintf(n->replay_problem, sizeof n->replay_problem,
                 "%s at $%06X, cycle %llu (device access %zu of the native run)", what,
                 (unsigned)address, (unsigned long long)n->cpu->cycles, n->replay_next);
    }
}

static const journal_entry *replay_device(v2_native *n, uint32_t a, unsigned size, bool write,
                                          uint32_t value)
{
    while (n->replay_next < n->native_log.count && !n->native_log.e[n->replay_next].device) {
        ++n->replay_next;
    }
    if (n->replay_next >= n->native_log.count) {
        replay_problem(n, write ? "device write the native run did not make"
                                : "device read the native run did not make",
                       a);
        return NULL;
    }
    {
        const journal_entry *e = &n->native_log.e[n->replay_next++];

        if (e->address != a || e->size != size || e->write != (write ? 1 : 0)) {
            replay_problem(n, "device access different from the native run's", a);
        } else if (e->cycle != n->cpu->cycles) {
            replay_problem(n, "device access at another cycle than the native run's", a);
        } else if (write && e->value != value) {
            replay_problem(n, "device write of another value than the native run's", a);
        }
        return e;
    }
}

static uint8_t replay_read8(void *context, uint32_t a)
{
    v2_native *n = context;
    const journal_entry *e;

    if (a < n->ram_size) {
        return n->ram[a];
    }
    e = replay_device(n, a, 1, false, 0);
    return e != NULL ? (uint8_t)e->value : 0xFF;
}

static uint16_t replay_read16(void *context, uint32_t a)
{
    v2_native *n = context;
    const journal_entry *e;

    if (a < n->ram_size) {
        return (uint16_t)(n->ram[a] << 8 | n->ram[a + 1]);
    }
    e = replay_device(n, a, 2, false, 0);
    return e != NULL ? (uint16_t)e->value : 0xFFFF;
}

static void replay_write8(void *context, uint32_t a, uint8_t v)
{
    v2_native *n = context;

    if (a < n->ram_size) {
        note_write(&n->replay_log, a, v, n->ram[a]);
        n->ram[a] = v;
        return;
    }
    replay_device(n, a, 1, true, v);
}

static void replay_write16(void *context, uint32_t a, uint16_t v)
{
    v2_native *n = context;

    if (a < n->ram_size) {
        replay_write8(context, a, (uint8_t)(v >> 8));
        replay_write8(context, a + 1, (uint8_t)v);
        return;
    }
    replay_device(n, a, 2, true, v);
}

static size_t forward_fetch(void *context, uint32_t a, uint8_t *out, size_t capacity)
{
    v2_native *n = context;

    return n->real_bus.fetch(n->real_bus.context, a, out, capacity);
}

static int forward_acknowledge(void *context, unsigned level)
{
    v2_native *n = context;

    return n->real_bus.acknowledge != NULL ? n->real_bus.acknowledge(n->real_bus.context, level)
                                           : V2_M68K_AUTOVECTOR;
}

static void record_reset(void *context)
{
    v2_native *n = context;

    if (n->real_bus.reset != NULL) {
        n->real_bus.reset(n->real_bus.context);
    }
}

static void replay_reset(void *context)
{
    (void)context;
}

static void install_bus(v2_native *n, bool replay)
{
    v2_m68k_cpu *c = n->cpu;

    c->bus.context = n;
    c->bus.read8 = replay ? replay_read8 : record_read8;
    c->bus.read16 = replay ? replay_read16 : record_read16;
    c->bus.write8 = replay ? replay_write8 : record_write8;
    c->bus.write16 = replay ? replay_write16 : record_write16;
    c->bus.fetch = forward_fetch;
    c->bus.acknowledge = forward_acknowledge;
    c->bus.reset = replay ? replay_reset : record_reset;
    c->fast_read_size = 0;
    c->fast_write_size = 0;
}

static void restore_bus(v2_native *n)
{
    v2_m68k_cpu *c = n->cpu;

    c->bus = n->real_bus;
    c->fast_read_size = n->real_read_size;
    c->fast_write_size = n->real_write_size;
    n->checking = false;
}

/* The final value of every byte either run wrote; false at the first that differs. */
static bool same_writes(v2_native *n, uint32_t *address, uint32_t *native_value,
                        uint32_t *interpreted_value)
{
    const journal *nat = &n->native_log;
    const journal *rep = &n->replay_log;

    /* Bytes the native run wrote: the interpreter's result is now in memory. */
    for (size_t i = 0; i < nat->count; ++i) {
        const journal_entry *e = &nat->e[i];
        uint32_t final = e->value;

        if (e->device) {
            continue;
        }
        for (size_t j = i + 1; j < nat->count; ++j) {
            if (!nat->e[j].device && nat->e[j].address == e->address) {
                final = nat->e[j].value;
            }
        }
        if (n->ram[e->address] != final) {
            *address = e->address;
            *native_value = final;
            *interpreted_value = n->ram[e->address];
            return false;
        }
    }
    /* Bytes only the interpreter wrote must have kept their value. */
    for (size_t i = 0; i < rep->count; ++i) {
        const journal_entry *e = &rep->e[i];
        bool native_wrote = false;
        uint32_t original = e->old;

        for (size_t j = 0; j < nat->count && !native_wrote; ++j) {
            native_wrote = !nat->e[j].device && nat->e[j].address == e->address;
        }
        if (native_wrote) {
            continue;
        }
        for (size_t j = 0; j < i; ++j) {
            if (rep->e[j].address == e->address) {
                original = rep->e[j].old;
                break;
            }
        }
        if (n->ram[e->address] != original) {
            *address = e->address;
            *native_value = original;
            *interpreted_value = n->ram[e->address];
            return false;
        }
    }
    return true;
}

static void describe_registers(const v2_m68k_cpu *x, const v2_m68k_cpu *y, char *out,
                               size_t capacity)
{
    size_t length = 0;

    out[0] = '\0';
#define V2N_DIFF(name, a, b)                                                                     \
    do {                                                                                         \
        if ((a) != (b) && length + 40 < capacity) {                                              \
            length += (size_t)snprintf(out + length, capacity - length, " %s %llX/%llX", name,   \
                                       (unsigned long long)(a), (unsigned long long)(b));        \
        }                                                                                        \
    } while (0)
    for (unsigned i = 0; i < 8; ++i) {
        static const char *const dn[8] = {"D0", "D1", "D2", "D3", "D4", "D5", "D6", "D7"};
        static const char *const an[8] = {"A0", "A1", "A2", "A3", "A4", "A5", "A6", "A7"};

        V2N_DIFF(dn[i], x->d[i], y->d[i]);
        V2N_DIFF(an[i], x->a[i], y->a[i]);
    }
    V2N_DIFF("PC", x->pc & V2_M68K_ADDRESS_MASK, y->pc & V2_M68K_ADDRESS_MASK);
    V2N_DIFF("SR", x->sr, y->sr);
    V2N_DIFF("USP", x->usp, y->usp);
    V2N_DIFF("SSP", x->ssp, y->ssp);
    V2N_DIFF("cycles", x->cycles, y->cycles);
    V2N_DIFF("stopped", x->stopped, y->stopped);
    V2N_DIFF("halted", x->halted, y->halted);
#undef V2N_DIFF
}

/* Runs f natively, then the same instructions interpreted from the same state; compares. */
static void check_run(v2_native *n, v2_native_fn f, const slot *s)
{
    v2_m68k_cpu *c = n->cpu;
    const v2_m68k_cpu before = *c;
    const unsigned watch_count = c->watch_count;
    v2_m68k_cpu native;
    uint64_t count;
    unsigned irq_after;
    char registers[400];
    uint32_t address = 0;
    uint32_t native_value = 0;
    uint32_t interpreted_value = 0;
    bool same;

    n->native_log.count = 0;
    n->native_log.overflow = false;
    n->replay_log.count = 0;
    n->replay_log.overflow = false;
    n->replay_next = 0;
    n->replay_differs = false;
    n->checking = true;
    install_bus(n, false);
    f(c);
    count = c->native_instructions - before.native_instructions;
    native = *c;
    irq_after = c->irq_level;
    if (count == 0 || n->native_log.overflow) {
        restore_bus(n);
        return;
    }
    /* Back to the state before the native run, main memory included. */
    for (size_t i = n->native_log.count; i-- > 0;) {
        const journal_entry *e = &n->native_log.e[i];

        if (!e->device) {
            n->ram[e->address] = (uint8_t)e->old;
        }
    }
    *c = before;
    install_bus(n, true);
    c->watch_count = 0; /* the watchers ran once, during the native run */
    v2_m68k_interpret(c, count);
    c->watch_count = watch_count;
    ++n->checks;
    describe_registers(&native, c, registers, sizeof registers);
    same = registers[0] == '\0' && !n->replay_differs && !n->replay_log.overflow &&
           same_writes(n, &address, &native_value, &interpreted_value);
    if (same) {
        /* Every device access must have been made by both. */
        while (n->replay_next < n->native_log.count && !n->native_log.e[n->replay_next].device) {
            ++n->replay_next;
        }
        if (n->replay_next < n->native_log.count) {
            replay_problem(n, "device access the interpreter did not make",
                           n->native_log.e[n->replay_next].address);
            same = false;
        }
    }
    if (!same) {
        if (n->differed++ < CHECK_LOGGED) {
            V2_LOGW(LOG_TAG,
                    "comparison %llu: native code of %s entered at $%06X, %llu instructions, "
                    "differs from the interpreter",
                    (unsigned long long)n->checks, s->m->name,
                    (unsigned)(before.pc & V2_M68K_ADDRESS_MASK), (unsigned long long)count);
            if (registers[0] != '\0') {
                V2_LOGW(LOG_TAG, "  registers (native/interpreted):%s", registers);
            }
            if (n->replay_differs) {
                V2_LOGW(LOG_TAG, "  %s", n->replay_problem);
            } else if (registers[0] == '\0') {
                V2_LOGW(LOG_TAG, "  memory at $%06X: $%02X natively, $%02X interpreted",
                        (unsigned)address, (unsigned)native_value, (unsigned)interpreted_value);
            }
        }
    }
    /* The interpreter's result stays; the devices have the native run's accesses. */
    c->native_instructions = native.native_instructions;
    restore_bus(n);
    c->irq_level = irq_after;
}

/* ---------------------------------------------------------------------------------------------
 * Run loop entry
 */

static bool enter(void *context, v2_m68k_cpu *cpu)
{
    v2_native *n = context;
    slot *s = NULL;
    v2_native_fn f;
    uint64_t before;
    uint32_t pc;

    if (n->checking) {
        /* A compared run was cut short by an exception inside the native code. */
        restore_bus(n);
        ++n->abandoned;
    }
    f = lookup(n, cpu->pc, &s);
    if (f == NULL) {
        return false;
    }
    ++s->entries;
    before = cpu->native_instructions;
    pc = cpu->pc;
    if (n->check) {
        check_run(n, f, s);
    } else {
        f(cpu);
    }
    return cpu->native_instructions != before || cpu->pc != pc || cpu->halted;
}

/* ---------------------------------------------------------------------------------------------
 * Modules
 */

v2_native *v2_native_create(v2_m68k_cpu *cpu, const v2_native_module *const *modules,
                            size_t count)
{
    v2_native *n = calloc(1, sizeof *n);

    if (n == NULL) {
        return NULL;
    }
    n->cpu = cpu;
    n->ram = cpu->fast_ram;
    n->ram_size = cpu->fast_ram != NULL ? cpu->fast_read_size : 0;
    for (size_t i = 0; i < count && n->count < V2_NATIVE_MAX_SLOTS; ++i) {
        if (modules[i] != NULL) {
            n->slots[n->count++].m = modules[i];
        }
    }
    cpu->native_enter = enter;
    cpu->native_context = n;
    return n;
}

void v2_native_destroy(v2_native *n)
{
    if (n == NULL) {
        return;
    }
    if (n->checking) {
        restore_bus(n);
    }
    v2_native_rewrites_free(n);
    if (n->cpu->native_context == n) {
        n->cpu->native_enter = NULL;
        n->cpu->native_context = NULL;
    }
    free(n->native_log.e);
    free(n->replay_log.e);
    free(n);
}

static bool overlaps(uint32_t a, uint32_t a_size, uint32_t b, uint32_t b_size)
{
    return a < b + b_size && b < a + a_size;
}

void v2_native_program_loaded(v2_native *n, const char *name, uint32_t text, uint32_t size,
                              uint32_t file_crc)
{
    slot *chosen = NULL;
    bool known = false;

    for (size_t i = 0; i < n->count; ++i) {
        slot *s = &n->slots[i];

        if (s->active && overlaps(s->text, s->m->text_size + s->m->data_size, text, size)) {
            s->active = false;
            v2_native_rewrites_program_gone(n, s->m);
            V2_LOGD(LOG_TAG, "%s replaces %s: its native code is off", name, s->m->name);
        }
    }
    n->last = NULL;
    for (size_t i = 0; i < n->count && chosen == NULL; ++i) {
        slot *s = &n->slots[i];

        if (!same_name(s->m->name, name)) {
            continue;
        }
        known = true;
        if (s->m->file_crc == file_crc && (s->m->relocatable || s->m->text == text)) {
            chosen = s;
        }
    }
    if (chosen == NULL) {
        if (known) {
            V2_LOGI(LOG_TAG,
                    "%s at $%06X is not the program the native code was made from (file CRC "
                    "%08X): it is interpreted",
                    name, (unsigned)text, (unsigned)file_crc);
        }
        return;
    }
    chosen->text = text;
    if (chosen->m->relocatable && chosen->m->base != NULL) {
        *chosen->m->base = text;
    }
    chosen->active = true;
    ++chosen->activations;
    V2_LOGI(LOG_TAG, "native code of %s at $%06X: %u instructions in %u functions", name,
            (unsigned)text, (unsigned)chosen->m->instruction_count,
            (unsigned)chosen->m->function_count);
}

enum { STATE_VERSION = 1 };

bool v2_native_save_state(const v2_native *n, v2_blob *b, const char **why)
{
    *why = NULL;
    v2_blob_u16(b, STATE_VERSION);
    v2_blob_u32(b, (uint32_t)n->count);
    for (size_t i = 0; i < n->count; ++i) {
        v2_blob_string(b, n->slots[i].m->name);
        v2_blob_bool(b, n->slots[i].active);
        v2_blob_u32(b, n->slots[i].text);
    }
    if (!v2_native_rewrites_save(n, b, why)) {
        return false;
    }
    if (b->failed) {
        *why = "out of memory";
    }
    return !b->failed;
}

bool v2_native_load_state(v2_native *n, v2_blob_reader *r, const char **why)
{
    *why = "the native code's state is not this program's";
    if (v2_blob_get_u16(r) != STATE_VERSION || v2_blob_get_u32(r) != n->count) {
        return false;
    }
    for (size_t i = 0; i < n->count; ++i) {
        slot *s = &n->slots[i];
        char name[64];

        v2_blob_get_string(r, name, sizeof name);
        if (r->failed || strcmp(name, s->m->name) != 0) {
            return false;
        }
        s->active = v2_blob_get_bool(r);
        s->text = v2_blob_get_u32(r);
        if (s->active && s->m->relocatable && s->m->base != NULL) {
            *s->m->base = s->text;
        }
    }
    n->last = NULL;
    return v2_native_rewrites_load(n, r, why);
}

size_t v2_native_active_count(const v2_native *n)
{
    size_t active = 0;

    for (size_t i = 0; i < n->count; ++i) {
        active += n->slots[i].active ? 1u : 0u;
    }
    return active;
}

void v2_native_set_check(v2_native *n, bool on)
{
    if (on && !n->check) {
        n->real_bus = n->cpu->bus;
        n->real_read_size = n->cpu->fast_read_size;
        n->real_write_size = n->cpu->fast_write_size;
    }
    n->check = on;
    /* A watcher changes memory outside the bus: it must run between compared runs, not in one. */
    n->cpu->watch_outside_native = on;
}

void v2_native_check_counts(const v2_native *n, uint64_t *made, uint64_t *differed)
{
    *made = n->checks;
    *differed = n->differed;
}

void v2_native_log_summary(const v2_native *n)
{
    const v2_m68k_cpu *c = n->cpu;
    const uint64_t total = c->native_instructions + c->instructions;

    V2_LOGI(LOG_TAG,
            "%llu instructions run natively, %llu interpreted (%.4f %% of %llu)",
            (unsigned long long)c->native_instructions, (unsigned long long)c->instructions,
            total != 0 ? 100.0 * (double)c->instructions / (double)total : 0.0,
            (unsigned long long)total);
    for (size_t i = 0; i < n->count; ++i) {
        const slot *s = &n->slots[i];

        if (s->activations == 0) {
            continue;
        }
        V2_LOGI(LOG_TAG, "  %-8s activated %llu times, entered %llu times from the run loop%s",
                s->m->name, (unsigned long long)s->activations, (unsigned long long)s->entries,
                s->mismatches != 0 ? ", code changed under it" : "");
    }
    if (n->check) {
        if (n->differed == 0) {
            V2_LOGI(LOG_TAG, "comparison with the interpreter: %llu runs compared, all identical",
                    (unsigned long long)n->checks);
        } else {
            V2_LOGW(LOG_TAG, "comparison with the interpreter: %llu of %llu runs differ",
                    (unsigned long long)n->differed, (unsigned long long)n->checks);
        }
        if (n->abandoned != 0) {
            V2_LOGW(LOG_TAG, "  %llu comparisons cut short by an exception in native code",
                    (unsigned long long)n->abandoned);
        }
    }
    v2_native_rewrites_log(n);
}

void v2_native_set_memory_map(v2_native *n, v2_native_memory_fn is_memory, void *context)
{
    memset(&n->shadow, 0, sizeof n->shadow);
    n->shadow.is_memory = is_memory;
    n->shadow.context = context;
}

void v2_native_set_shadow(v2_native *n, const v2_native_shadow *shadow)
{
    n->shadow = *shadow;
}
