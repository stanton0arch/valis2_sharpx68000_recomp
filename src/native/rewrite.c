/*
 * Rewritten routines: each one compared with its translated routine at every
 * call, both run alone from the same state and undone (see rewrite.h).
 *
 * A run alone ("shadow run") goes through a bus of its own: main memory is
 * written as usual, the previous value of every byte saved the first time it
 * changes; the video memories the memory map allows are written through the
 * real bus, the word before the first write saved; anything else stops the
 * run. Undoing a run writes the saved values back.
 */
#include "native/rewrite.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"
#include "base/log.h"
#include "native/native.h"
#include "native/native_internal.h"
#include "native/native_rt.h"

#define LOG_TAG "rewrite"

enum {
    STACK_ZONE = 4096,       /* bytes below the return address: the routine's own pushes */
    DIFFERENCES_LOGGED = 20, /* comparisons that differ, logged in detail (the first of each
                                routine besides) */
    DEVICE_BASE = 0xC00000,  /* the video memories lie above */
    DEVICE_WORDS = (0x1000000 - DEVICE_BASE) / 2,
    LOG_INITIAL = 1024
};

#define ADDRESS_MASK UINT32_C(0x00FFFFFF)

typedef enum skip_reason {
    SKIP_STACK,     /* the return address is not in main memory */
    SKIP_EXCEPTION, /* an exception, a system call or a halt */
    SKIP_DEVICE,    /* an access to a device register */
    SKIP_LEFT,      /* the routine left the translated code or changed the status register */
    SKIP_BUDGET,    /* more cycles than its budget */
    SKIP_REWRITE,   /* the rewrite reached what it cannot do */
    SKIP_FULL,      /* too many changes to keep */
    SKIP_COUNT
} skip_reason;

static const char *const k_skip_text[SKIP_COUNT] = {
    "return address outside main memory",
    "exception or system call",
    "device register",
    "left the translated code or changed the status register",
    "over its cycle budget",
    "the rewrite reached a device register or an odd address",
    "too many changes"};

struct v2_native_rewrite {
    const v2r_routine *routine;
    const v2_native_module *module;
    uint32_t function;
    v2_native_rewrites *owner;
    uint64_t calls;
    uint64_t identical;
    uint64_t differed;
    uint64_t skipped[SKIP_COUNT];
    uint32_t skip_address[SKIP_COUNT]; /* the address involved, last time */
};

/* A byte of main memory or a word of video memory a run changed. */
typedef struct change {
    uint32_t address;
    uint16_t old;   /* before the run */
    uint16_t final; /* after the run */
    bool device;
} change;

typedef struct change_log {
    change *e;
    size_t count;
    size_t capacity;
    uint8_t *ram_marks;    /* one bit per byte of main memory: changed */
    uint8_t *device_marks; /* one bit per word from DEVICE_BASE */
} change_log;

struct v2r_ctx {
    v2_native_rewrites *rs;
    v2_native_rewrite *rw;
    v2_m68k_cpu *cpu;
};

struct v2_native_rewrites {
    v2_native *n;
    v2_m68k_cpu *cpu;
    uint8_t *ram;
    uint32_t ram_size;
    v2_native_rewrite *records;
    size_t count;

    /* The shadow run under way. */
    unsigned depth;
    v2_m68k_bus real_bus;
    uint32_t real_write_size;
    v2_m68k_exception_observer real_observer;
    void *real_observer_context;
    bool real_watch_outside;
    change_log translated;
    change_log rewritten;
    change_log *current;
    bool aborted;
    skip_reason abort_reason;
    uint32_t abort_address;
    v2r_ctx *ctx;

    uint64_t identical;
    uint64_t differed;
    uint64_t skipped;
    unsigned logged;
};

/* ---------------------------------------------------------------------------------------------
 * Change logs
 */

static bool log_init(change_log *l, uint32_t ram_size)
{
    memset(l, 0, sizeof *l);
    l->ram_marks = calloc((ram_size + 7u) / 8u, 1);
    l->device_marks = calloc(DEVICE_WORDS / 8u, 1);
    return l->ram_marks != NULL && l->device_marks != NULL;
}

static void log_free(change_log *l)
{
    free(l->e);
    free(l->ram_marks);
    free(l->device_marks);
    memset(l, 0, sizeof *l);
}

static bool marked(const uint8_t *marks, uint32_t index)
{
    return (marks[index >> 3] & (1u << (index & 7u))) != 0;
}

static bool ram_changed(const change_log *l, uint32_t address)
{
    return marked(l->ram_marks, address);
}

static bool device_changed(const change_log *l, uint32_t address)
{
    return marked(l->device_marks, (address - DEVICE_BASE) >> 1);
}

/* Forgets the changes (the bits set, then the entries). */
static void log_clear(change_log *l)
{
    for (size_t i = 0; i < l->count; ++i) {
        const change *e = &l->e[i];
        const uint32_t index = e->device ? (e->address - DEVICE_BASE) >> 1 : e->address;
        uint8_t *marks = e->device ? l->device_marks : l->ram_marks;

        marks[index >> 3] &= (uint8_t)~(1u << (index & 7u));
    }
    l->count = 0;
}

/* ---------------------------------------------------------------------------------------------
 * Shadow bus
 */

static void shadow_abort(v2_native_rewrites *rs, skip_reason reason, uint32_t address)
{
    if (!rs->aborted) {
        rs->aborted = true;
        rs->abort_reason = reason;
        rs->abort_address = address;
    }
    v2_m68k_abort(rs->cpu);
}

static void note(v2_native_rewrites *rs, uint32_t address, bool device)
{
    change_log *l = rs->current;
    const uint32_t index = device ? (address - DEVICE_BASE) >> 1 : address;
    uint8_t *marks = device ? l->device_marks : l->ram_marks;
    const uint8_t bit = (uint8_t)(1u << (index & 7u));
    change *e;

    if (marks[index >> 3] & bit) {
        return;
    }
    if (l->count == l->capacity) {
        const size_t capacity = l->capacity != 0 ? l->capacity * 2 : LOG_INITIAL;
        change *grown = realloc(l->e, capacity * sizeof *grown);

        if (grown == NULL) {
            shadow_abort(rs, SKIP_FULL, address);
            return;
        }
        l->e = grown;
        l->capacity = capacity;
    }
    marks[index >> 3] |= bit;
    e = &l->e[l->count++];
    e->address = address;
    e->device = device;
    e->final = 0;
    e->old = device ? rs->real_bus.read16(rs->real_bus.context, address) : rs->ram[address];
}

static bool memory_like(const v2_native_rewrites *rs, uint32_t address, bool write)
{
    const v2_native *n = rs->n;

    return address >= DEVICE_BASE && n->is_memory != NULL &&
           n->is_memory(n->memory_context, address, write);
}

static uint8_t shadow_read8(void *context, uint32_t a)
{
    v2_native_rewrites *rs = context;

    if (a < rs->ram_size) {
        return rs->ram[a];
    }
    if (!memory_like(rs, a, false)) {
        shadow_abort(rs, SKIP_DEVICE, a);
    }
    return rs->real_bus.read8(rs->real_bus.context, a);
}

static uint16_t shadow_read16(void *context, uint32_t a)
{
    v2_native_rewrites *rs = context;

    if (a < rs->ram_size) {
        return v2_read_be16(rs->ram + a);
    }
    if (!memory_like(rs, a, false)) {
        shadow_abort(rs, SKIP_DEVICE, a);
    }
    return rs->real_bus.read16(rs->real_bus.context, a);
}

static void shadow_write8(void *context, uint32_t a, uint8_t v)
{
    v2_native_rewrites *rs = context;

    if (a < rs->ram_size) {
        note(rs, a, false);
        rs->ram[a] = v;
        return;
    }
    if (!memory_like(rs, a, true)) {
        shadow_abort(rs, SKIP_DEVICE, a);
    }
    note(rs, a & ~1u, true);
    rs->real_bus.write8(rs->real_bus.context, a, v);
}

static void shadow_write16(void *context, uint32_t a, uint16_t v)
{
    v2_native_rewrites *rs = context;

    if (a < rs->ram_size) {
        note(rs, a, false);
        note(rs, a + 1, false);
        v2_write_be16(rs->ram + a, v);
        return;
    }
    if (!memory_like(rs, a, true)) {
        shadow_abort(rs, SKIP_DEVICE, a);
    }
    note(rs, a, true);
    rs->real_bus.write16(rs->real_bus.context, a, v);
}

static size_t shadow_fetch(void *context, uint32_t a, uint8_t *out, size_t capacity)
{
    v2_native_rewrites *rs = context;

    return rs->real_bus.fetch(rs->real_bus.context, a, out, capacity);
}

static int shadow_acknowledge(void *context, unsigned level)
{
    v2_native_rewrites *rs = context;

    shadow_abort(rs, SKIP_EXCEPTION, level);
    return V2_M68K_AUTOVECTOR;
}

static void shadow_reset(void *context)
{
    v2_native_rewrites *rs = context;

    shadow_abort(rs, SKIP_DEVICE, 0);
}

/* Any exception (system call, fault...) ends the run: the routine does not run alone. */
static void shadow_exception(void *context, v2_m68k_cpu *cpu, unsigned vector, uint32_t pc)
{
    v2_native_rewrites *rs = context;

    (void)cpu;
    (void)pc;
    shadow_abort(rs, SKIP_EXCEPTION, vector);
}

/* From now on the CPU works on the shadow bus, changes going to log. */
static void shadow_enter(v2_native_rewrites *rs, change_log *log)
{
    v2_m68k_cpu *c = rs->cpu;

    rs->real_bus = c->bus;
    rs->real_write_size = c->fast_write_size;
    rs->real_observer = c->on_exception;
    rs->real_observer_context = c->exception_context;
    rs->real_watch_outside = c->watch_outside_native;
    c->bus.context = rs;
    c->bus.read8 = shadow_read8;
    c->bus.read16 = shadow_read16;
    c->bus.write8 = shadow_write8;
    c->bus.write16 = shadow_write16;
    c->bus.fetch = shadow_fetch;
    c->bus.acknowledge = shadow_acknowledge;
    c->bus.reset = shadow_reset;
    c->fast_write_size = 0; /* every write through the bus, to be logged */
    c->on_exception = shadow_exception;
    c->exception_context = rs;
    c->watch_outside_native = true; /* a watched address ends the run */
    rs->current = log;
    rs->aborted = false;
    ++rs->depth;
}

static void shadow_leave(v2_native_rewrites *rs)
{
    v2_m68k_cpu *c = rs->cpu;

    c->bus = rs->real_bus;
    c->fast_write_size = rs->real_write_size;
    c->on_exception = rs->real_observer;
    c->exception_context = rs->real_observer_context;
    c->watch_outside_native = rs->real_watch_outside;
    rs->current = NULL;
    --rs->depth;
}

static uint16_t current_value(const v2_native_rewrites *rs, const change *e)
{
    return e->device ? rs->real_bus.read16(rs->real_bus.context, e->address) : rs->ram[e->address];
}

/* After a run (real bus back): what each changed place holds now. */
static void log_finals(v2_native_rewrites *rs, change_log *l)
{
    rs->real_bus = rs->cpu->bus;
    for (size_t i = 0; i < l->count; ++i) {
        l->e[i].final = current_value(rs, &l->e[i]);
    }
}

/* Puts back what a run changed (real bus back). */
static void log_undo(v2_native_rewrites *rs, const change_log *l)
{
    const v2_m68k_bus *bus = &rs->cpu->bus;

    for (size_t i = l->count; i-- > 0;) {
        const change *e = &l->e[i];

        if (e->device) {
            bus->write16(bus->context, e->address, e->old);
        } else {
            rs->ram[e->address] = (uint8_t)e->old;
        }
    }
}

/* ---------------------------------------------------------------------------------------------
 * Comparison
 */

static const char *const k_register_names[15] = {"D0", "D1", "D2", "D3", "D4", "D5", "D6", "D7",
                                                 "A0", "A1", "A2", "A3", "A4", "A5", "A6"};

typedef struct difference {
    char registers[320];
    size_t memory;     /* places that differ */
    uint32_t address;  /* the first of them */
    uint16_t expected; /* what the translated routine left there */
    uint16_t found;    /* what the rewrite left */
    bool device;
} difference;

static void note_memory(difference *d, const change *e, uint16_t expected, uint16_t found)
{
    if (d->memory++ == 0) {
        d->address = e->address;
        d->expected = expected;
        d->found = found;
        d->device = e->device;
    }
}

/* Compares the runs, main memory and video memory holding what the rewrite left. */
static bool same_results(const v2_native_rewrites *rs, const v2r_routine *routine,
                         const v2_m68k_cpu *translated, const v2_m68k_cpu *rewritten, uint32_t sp,
                         difference *d)
{
    const uint32_t frame = (sp + 4u) & ADDRESS_MASK;
    const uint32_t zone = frame > STACK_ZONE ? frame - STACK_ZONE : 0;
    size_t length = 0;

    memset(d, 0, sizeof *d);
    for (unsigned i = 0; i < 15; ++i) {
        const uint32_t x = i < 8 ? translated->d[i] : translated->a[i - 8];
        const uint32_t y = i < 8 ? rewritten->d[i] : rewritten->a[i - 8];

        if ((routine->scratch & (1u << i)) == 0 && x != y && length + 32 < sizeof d->registers) {
            length +=
                (size_t)snprintf(d->registers + length, sizeof d->registers - length,
                                 " %s $%08X/$%08X", k_register_names[i], (unsigned)x, (unsigned)y);
        }
    }
    if (routine->flags && ((translated->sr ^ rewritten->sr) & 0x1Fu) != 0 &&
        length + 32 < sizeof d->registers) {
        snprintf(d->registers + length, sizeof d->registers - length, " CCR $%02X/$%02X",
                 translated->sr & 0x1Fu, rewritten->sr & 0x1Fu);
    }
    /* What the translated routine changed must be there (but its own pushes). */
    for (size_t i = 0; i < rs->translated.count; ++i) {
        const change *e = &rs->translated.e[i];
        uint16_t now;

        if (!e->device && e->address >= zone && e->address < frame) {
            continue;
        }
        now = current_value(rs, e);
        if (now != e->final) {
            note_memory(d, e, e->final, now);
        }
    }
    /* What the rewrite changed alone must have kept its value. */
    for (size_t i = 0; i < rs->rewritten.count; ++i) {
        const change *e = &rs->rewritten.e[i];
        bool checked;
        uint16_t now;

        if (e->device) {
            checked = device_changed(&rs->translated, e->address);
        } else {
            checked = ram_changed(&rs->translated, e->address) &&
                      !(e->address >= zone && e->address < frame);
        }
        if (checked) {
            continue;
        }
        now = current_value(rs, e);
        if (now != e->old) {
            note_memory(d, e, e->old, now);
        }
    }
    return d->registers[0] == '\0' && d->memory == 0;
}

/* ---------------------------------------------------------------------------------------------
 * Verification
 */

static void skip(v2_native_rewrites *rs, v2_native_rewrite *rw, skip_reason reason,
                 uint32_t address)
{
    const v2r_routine *routine = rw->routine;

    if (rw->skipped[reason]++ == 0) {
        V2_LOGI(LOG_TAG, "%s $%06X %s: comparison skipped (%s, $%06X), call %llu", routine->module,
                (unsigned)routine->entry, routine->name, k_skip_text[reason], (unsigned)address,
                (unsigned long long)rw->calls);
    }
    rw->skip_address[reason] = address;
    ++rs->skipped;
}

static void report(v2_native_rewrites *rs, v2_native_rewrite *rw, const difference *d)
{
    const v2r_routine *routine = rw->routine;

    if (rw->differed != 1 && rs->logged >= DIFFERENCES_LOGGED) {
        return;
    }
    ++rs->logged;
    V2_LOGW(LOG_TAG, "%s $%06X %s: call %llu differs from the translated code", routine->module,
            (unsigned)routine->entry, routine->name, (unsigned long long)rw->calls);
    if (d->registers[0] != '\0') {
        V2_LOGW(LOG_TAG, "  registers (translated/rewritten):%s", d->registers);
    }
    if (d->memory != 0) {
        V2_LOGW(LOG_TAG, "  %zu %s differ, the first at $%06X: $%0*X translated, $%0*X rewritten",
                d->memory, d->memory == 1 ? "place" : "places", (unsigned)d->address,
                d->device ? 4 : 2, (unsigned)d->expected, d->device ? 4 : 2, (unsigned)d->found);
    }
}

static void run_rewrite(v2_m68k_cpu *cpu)
{
    const v2_native *n = cpu->native_context;
    v2r_ctx *ctx = n->rewrites->ctx;

    ctx->rw->routine->run(ctx);
}

static skip_reason translated_outcome(const v2_native_rewrites *rs, bool completed,
                                      const v2_m68k_cpu *before, const v2_m68k_cpu *after,
                                      uint32_t return_address, uint64_t stop, bool *ok)
{
    *ok = false;
    if (rs->aborted) {
        return rs->abort_reason;
    }
    if (!completed || after->halted) {
        return SKIP_EXCEPTION;
    }
    if ((after->pc & ADDRESS_MASK) == (return_address & ADDRESS_MASK) &&
        after->a[7] == before->a[7] + 4u && !after->stopped &&
        (after->sr & 0xFF00u) == (before->sr & 0xFF00u)) {
        *ok = true;
        return SKIP_COUNT;
    }
    return after->cycles >= stop ? SKIP_BUDGET : SKIP_LEFT;
}

static void verify(v2_native_rewrites *rs, v2_native_rewrite *rw, v2_native_fn self)
{
    v2_m68k_cpu *c = rs->cpu;
    const v2r_routine *routine = rw->routine;
    const uint32_t sp = c->a[7];
    v2_m68k_cpu before;
    v2_m68k_cpu translated;
    v2_m68k_cpu rewritten;
    v2r_ctx ctx;
    difference d;
    uint32_t return_address;
    uint64_t stop;
    skip_reason reason;
    bool completed;
    bool ok;

    ++rw->calls;
    if ((sp & 1u) != 0 || (sp & ADDRESS_MASK) + 4u > rs->ram_size) {
        skip(rs, rw, SKIP_STACK, sp);
        return;
    }
    return_address = v2_read_be32(rs->ram + (sp & ADDRESS_MASK));
    memcpy(&before, c, sizeof before);

    /* The translated routine alone, up to its return. */
    stop = c->cycles + (routine->budget != 0 ? routine->budget : (uint32_t)V2R_BUDGET);
    shadow_enter(rs, &rs->translated);
    c->stop_cycle = stop;
    completed = v2_m68k_call_guarded(c, self);
    shadow_leave(rs);
    memcpy(&translated, c, sizeof translated);
    log_finals(rs, &rs->translated);
    log_undo(rs, &rs->translated);
    memcpy(c, &before, sizeof *c);
    reason = translated_outcome(rs, completed, &before, &translated, return_address, stop, &ok);
    if (!ok) {
        skip(rs, rw, reason,
             reason == SKIP_DEVICE || reason == SKIP_FULL ? rs->abort_address : translated.pc);
        log_clear(&rs->translated);
        return;
    }

    /* The rewrite, from the same state. */
    ctx.rs = rs;
    ctx.rw = rw;
    ctx.cpu = c;
    rs->ctx = &ctx;
    shadow_enter(rs, &rs->rewritten);
    completed = v2_m68k_call_guarded(c, run_rewrite);
    shadow_leave(rs);
    rs->ctx = NULL;
    memcpy(&rewritten, c, sizeof rewritten);
    if (!completed || rs->aborted) {
        log_undo(rs, &rs->rewritten);
        memcpy(c, &before, sizeof *c);
        skip(rs, rw, rs->aborted && rs->abort_reason == SKIP_FULL ? SKIP_FULL : SKIP_REWRITE,
             rs->abort_address);
        log_clear(&rs->translated);
        log_clear(&rs->rewritten);
        return;
    }
    rs->real_bus = c->bus;
    if (same_results(rs, routine, &translated, &rewritten, sp, &d)) {
        ++rw->identical;
        ++rs->identical;
    } else {
        ++rw->differed;
        ++rs->differed;
        report(rs, rw, &d);
    }
    log_undo(rs, &rs->rewritten);
    memcpy(c, &before, sizeof *c);
    log_clear(&rs->translated);
    log_clear(&rs->rewritten);
}

bool v2_native_rewrite_hook(v2_m68k_cpu *c, v2_native_rewrite *rw, v2_native_fn self, uint32_t pc)
{
    v2_native_rewrites *rs = rw->owner;

    if (rs == NULL || rs->depth != 0 || rs->cpu != c) {
        return false; /* inside a shadow run: the translated code alone */
    }
    c->pc = pc;
    verify(rs, rw, self);
    return false;
}

/* ---------------------------------------------------------------------------------------------
 * What a rewrite works with
 */

const void *v2r_data(const v2r_ctx *r)
{
    return r->rw->routine->data;
}

uint32_t v2r_address(const v2r_ctx *r, uint32_t listing)
{
    const v2_native_module *m = r->rw->module;

    if (m->relocatable && m->base != NULL && listing >= m->link_base && listing < DEVICE_BASE) {
        return *m->base + (listing - m->link_base);
    }
    return listing;
}

uint32_t v2r_d(const v2r_ctx *r, unsigned n)
{
    return r->cpu->d[n & 7u];
}

uint32_t v2r_a(const v2r_ctx *r, unsigned n)
{
    return r->cpu->a[n & 7u];
}

void v2r_set_d(v2r_ctx *r, unsigned n, uint32_t value)
{
    r->cpu->d[n & 7u] = value;
}

void v2r_set_d16(v2r_ctx *r, unsigned n, uint16_t value)
{
    uint32_t *d = &r->cpu->d[n & 7u];

    *d = (*d & 0xFFFF0000u) | value;
}

void v2r_set_d8(v2r_ctx *r, unsigned n, uint8_t value)
{
    uint32_t *d = &r->cpu->d[n & 7u];

    *d = (*d & 0xFFFFFF00u) | value;
}

void v2r_set_a(v2r_ctx *r, unsigned n, uint32_t value)
{
    if (n < 7) {
        r->cpu->a[n] = value;
    }
}

void v2r_set_flags(v2r_ctx *r, unsigned ccr)
{
    r->cpu->sr = (uint16_t)((r->cpu->sr & 0xFFE0u) | (ccr & 0x1Fu));
}

uint8_t v2r_rd8(v2r_ctx *r, uint32_t address)
{
    return shadow_read8(r->rs, address & ADDRESS_MASK);
}

uint16_t v2r_rd16(v2r_ctx *r, uint32_t address)
{
    if (address & 1u) {
        shadow_abort(r->rs, SKIP_REWRITE, address);
    }
    return shadow_read16(r->rs, address & ADDRESS_MASK);
}

uint32_t v2r_rd32(v2r_ctx *r, uint32_t address)
{
    const uint32_t high = v2r_rd16(r, address);

    return high << 16 | v2r_rd16(r, address + 2u);
}

void v2r_wr8(v2r_ctx *r, uint32_t address, uint8_t value)
{
    shadow_write8(r->rs, address & ADDRESS_MASK, value);
}

void v2r_wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    if (address & 1u) {
        shadow_abort(r->rs, SKIP_REWRITE, address);
    }
    shadow_write16(r->rs, address & ADDRESS_MASK, value);
}

void v2r_wr32(v2r_ctx *r, uint32_t address, uint32_t value)
{
    v2r_wr16(r, address, (uint16_t)(value >> 16));
    v2r_wr16(r, address + 2u, (uint16_t)value);
}

/* ---------------------------------------------------------------------------------------------
 * Attachment and summary
 */

static bool same_module_name(const char *a, const char *b)
{
    for (; *a != '\0' && *b != '\0'; ++a, ++b) {
        const char x = (char)(*a >= 'a' && *a <= 'z' ? *a - 32 : *a);
        const char y = (char)(*b >= 'a' && *b <= 'z' ? *b - 32 : *b);

        if (x != y) {
            return false;
        }
    }
    return *a == *b;
}

/* The translated function of a module whose entry is a listing address, or false. */
static bool find_function(const v2_native_module *m, uint32_t entry, uint32_t *function)
{
    if (m->function_entries == NULL || m->rewrites == NULL) {
        return false;
    }
    for (uint32_t f = 0; f < m->function_count; ++f) {
        if (m->function_entries[f] == entry) {
            *function = f;
            return true;
        }
    }
    return false;
}

size_t v2_native_attach_rewrites(v2_native *n, const v2r_routine *routines, size_t count)
{
    v2_native_rewrites *rs;
    size_t attached = 0;

    if (n->check || n->rewrites != NULL || n->ram == NULL || count == 0) {
        return 0;
    }
    rs = calloc(1, sizeof *rs);
    if (rs == NULL) {
        return 0;
    }
    rs->n = n;
    rs->cpu = n->cpu;
    rs->ram = n->ram;
    rs->ram_size = n->ram_size;
    rs->records = calloc(count, sizeof *rs->records);
    if (rs->records == NULL || !log_init(&rs->translated, rs->ram_size) ||
        !log_init(&rs->rewritten, rs->ram_size)) {
        log_free(&rs->translated);
        log_free(&rs->rewritten);
        free(rs->records);
        free(rs);
        return 0;
    }
    n->rewrites = rs;
    for (size_t i = 0; i < count; ++i) {
        const v2r_routine *routine = &routines[i];
        const v2_native_module *module = NULL;
        uint32_t function = 0;

        for (size_t s = 0; s < n->count && module == NULL; ++s) {
            if (same_module_name(n->slots[s].m->name, routine->module) &&
                find_function(n->slots[s].m, routine->entry, &function)) {
                module = n->slots[s].m;
            }
        }
        if (module == NULL) {
            V2_LOGW(LOG_TAG, "%s $%06X %s: no translated routine starts there, not compared",
                    routine->module, (unsigned)routine->entry, routine->name);
            continue;
        }
        if (module->rewrites[function] != NULL) {
            V2_LOGW(LOG_TAG, "%s $%06X %s: the routine already has a rewrite, not compared",
                    routine->module, (unsigned)routine->entry, routine->name);
            continue;
        }
        {
            v2_native_rewrite *rw = &rs->records[rs->count++];

            rw->routine = routine;
            rw->module = module;
            rw->function = function;
            rw->owner = rs;
            module->rewrites[function] = rw;
            ++attached;
        }
    }
    V2_LOGI(LOG_TAG, "%zu routines rewritten in C, compared with the translated code at each call",
            attached);
    return attached;
}

void v2_native_rewrites_free(v2_native *n)
{
    v2_native_rewrites *rs = n->rewrites;

    if (rs == NULL) {
        return;
    }
    for (size_t i = 0; i < rs->count; ++i) {
        const v2_native_rewrite *rw = &rs->records[i];

        if (rw->module->rewrites[rw->function] == rw) {
            rw->module->rewrites[rw->function] = NULL;
        }
    }
    log_free(&rs->translated);
    log_free(&rs->rewritten);
    free(rs->records);
    free(rs);
    n->rewrites = NULL;
}

void v2_native_rewrite_counts(const v2_native *n, uint64_t *identical, uint64_t *differed,
                              uint64_t *skipped)
{
    const v2_native_rewrites *rs = n->rewrites;

    *identical = rs != NULL ? rs->identical : 0;
    *differed = rs != NULL ? rs->differed : 0;
    *skipped = rs != NULL ? rs->skipped : 0;
}

void v2_native_rewrites_log(const v2_native *n)
{
    const v2_native_rewrites *rs = n->rewrites;
    const uint64_t total = rs != NULL ? rs->identical + rs->differed + rs->skipped : 0;

    if (rs == NULL) {
        return;
    }
    if (rs->differed == 0) {
        V2_LOGI(LOG_TAG,
                "rewritten routines: %llu calls, %llu compared, all identical to the translated "
                "code, %llu skipped",
                (unsigned long long)total, (unsigned long long)rs->identical,
                (unsigned long long)rs->skipped);
    } else {
        V2_LOGW(LOG_TAG,
                "rewritten routines: %llu calls, %llu differ from the translated code, %llu "
                "identical, %llu skipped",
                (unsigned long long)total, (unsigned long long)rs->differed,
                (unsigned long long)rs->identical, (unsigned long long)rs->skipped);
    }
    for (size_t i = 0; i < rs->count; ++i) {
        const v2_native_rewrite *rw = &rs->records[i];
        char skips[256];
        size_t length = 0;

        if (rw->calls == 0) {
            continue;
        }
        skips[0] = '\0';
        for (unsigned k = 0; k < SKIP_COUNT; ++k) {
            if (rw->skipped[k] != 0 && length + 80 < sizeof skips) {
                length += (size_t)snprintf(skips + length, sizeof skips - length,
                                           ", %llu skipped (%s, $%06X)",
                                           (unsigned long long)rw->skipped[k], k_skip_text[k],
                                           (unsigned)rw->skip_address[k]);
            }
        }
        if (rw->differed != 0) {
            V2_LOGW(LOG_TAG, "  %-8s $%06X %-24s %8llu calls: %llu differ, %llu identical%s",
                    rw->routine->module, (unsigned)rw->routine->entry, rw->routine->name,
                    (unsigned long long)rw->calls, (unsigned long long)rw->differed,
                    (unsigned long long)rw->identical, skips);
        } else {
            V2_LOGI(LOG_TAG, "  %-8s $%06X %-24s %8llu calls: %llu identical%s",
                    rw->routine->module, (unsigned)rw->routine->entry, rw->routine->name,
                    (unsigned long long)rw->calls, (unsigned long long)rw->identical, skips);
        }
    }
}
