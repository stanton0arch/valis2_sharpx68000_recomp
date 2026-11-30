/*
 * Rewritten routines: each one compared with its translated routine at every
 * call, both run alone from the same state and undone (see rewrite.h).
 *
 * A run alone ("shadow run") goes through a bus of its own: main memory is
 * written as usual, the previous value of every byte saved the first time it
 * changes; the video memories the memory map allows are written through the
 * real bus, the word before the first write saved; a device register write is
 * noted in the run's events and not made, a device register read gets the
 * register's value without the read's side effects (the frame register's
 * frame bits change at each read, each read noted). Undoing a run writes the
 * saved values back.
 *
 * The translated code runs from a small loop of its own: native code returns
 * to it after an exception, a change of the interrupt mask or a jump it does
 * not resolve, and the loop goes on with the code at the new address. When
 * the code reaches the system software, the system completes the call
 * without effect or the run stops. There is no interrupt, but for one case:
 * when a frame interrupt handler is installed and the code waits doing
 * nothing (it comes back to the very same state, registers included, without
 * writing or touching a device), that handler is run as the interrupt would
 * run it; a rewrite gets it the same way when it says it waits for it.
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
    STACK_ZONE = 4096,       /* bytes below a stack pointer: the routine's own pushes */
    DIFFERENCES_LOGGED = 20, /* comparisons that differ, logged in detail (the first of each
                                routine besides) */
    DEVICE_BASE = 0xC00000,  /* the video memories lie above */
    DEVICE_WORDS = (0x1000000 - DEVICE_BASE) / 2,
    LOG_INITIAL = 1024,
    EVENTS_INITIAL = 64,
    SPIN_SLICE = 4096,            /* cycles of translated code between two looks for a wait */
    SPIN_JUMPS = 64,              /* jumps a wait may take to come back to the same state */
    FRAME_LEVEL = 6,              /* the frame interrupt's level (the MFP's) */
    FRAME_INTERRUPT_CYCLES = 44,  /* what taking it costs the CPU */
    FRAME_INTERRUPTS_MAX = 100000, /* frame interrupts a run may get */
    FRAMES_KEPT = 64,              /* exception frames of a run left out of the comparison */
    EXCEPTION_FRAME = 6
};

#define ADDRESS_MASK UINT32_C(0x00FFFFFF)

/* Return address of the calls a rewrite makes: no code lies there. */
#define SENTINEL UINT32_C(0x00FFFFFC)

typedef enum skip_reason {
    SKIP_STACK,     /* the return address is not in main memory */
    SKIP_EXCEPTION, /* an exception that is no TRAP, a stop or a halt */
    SKIP_DEVICE,    /* a device register, with no way to reach it */
    SKIP_MAPPING,   /* a register that changes how video memory behaves */
    SKIP_READBACK,  /* a register read back after a write, whose reads do not give it back */
    SKIP_SYSTEM,    /* a system call that cannot be completed without its effects */
    SKIP_LEFT,      /* the routine left the translated code or did not return as called */
    SKIP_BUDGET,    /* more cycles than its budget */
    SKIP_REWRITE,   /* the rewrite reached what it cannot do */
    SKIP_FULL,      /* too many changes to keep */
    SKIP_WAIT,      /* the rewrite waits for an interrupt */
    SKIP_COUNT
} skip_reason;

static const char *const k_skip_text[SKIP_COUNT] = {
    "return address outside main memory",
    "exception, stop or halt",
    "device register",
    "register that changes how video memory behaves",
    "device register read back after a write",
    "system call that cannot be made without its effects",
    "left the translated code or did not return as called",
    "over its cycle budget",
    "the rewrite reached what it cannot do",
    "too many changes",
    "waits for an interrupt"};

/* What the comparisons of a routine gave: those of its calls, or those of the probes. */
typedef struct tally {
    uint64_t calls;
    uint64_t identical;
    uint64_t differed;
    uint64_t events;           /* device writes and system calls in the identical comparisons */
    uint64_t frame_interrupts; /* those the translated routine waited for, likewise */
    uint64_t skipped[SKIP_COUNT];
    uint32_t skip_address[SKIP_COUNT]; /* the address involved, last time */
} tally;

struct v2_native_rewrite {
    const v2r_routine *routine;
    const v2_native_module *module;
    uint32_t function;
    v2_native_rewrites *owner;
    tally called; /* at the game's calls */
    tally probed; /* by probes (v2_native_probe_rewrites) */
};

/* Entries of a module's attached routines, counted for the probes. */
typedef struct module_entries {
    const v2_native_module *m;
    uint64_t entries;
} module_entries;

/* The entries of a module after which its routines not called yet are probed. */
static const uint64_t k_probe_points[] = {200, 5000, 100000, 1000000};

enum {
    PROBE_BUDGET = 10000000, /* cycles a probed translated routine may take, at most */
    PROBES_OVER_BUDGET = 1,  /* probes over the budget after which a routine is no longer probed */
    /* Memory accesses after which a rewrite is taken to loop for ever (it is then skipped). */
    REWRITE_ACCESSES_MAX = 200000000
};

/* A byte of main memory or a word of video memory a run changed. */
typedef struct change {
    uint32_t address;
    uint16_t old;   /* before the run */
    uint16_t final; /* after the run */
    bool device;
} change;

/*
 * A device register write (size 1 or 2), a read of the frame register (size
 * 1, read set) or a system call (size 0) of a run, in its order.
 */
typedef struct event {
    uint32_t address; /* write, read: the register; call: the service */
    uint32_t value;   /* write: the value written; read: the frame bits read */
    uint16_t inputs;  /* call: the registers it takes */
    uint8_t size;
    bool read;
    uint32_t registers[15]; /* call: their values, the others 0 */
} event;

typedef struct change_log {
    change *e;
    size_t count;
    size_t capacity;
    uint8_t *ram_marks;    /* one bit per byte of main memory: changed */
    uint8_t *device_marks; /* one bit per word from DEVICE_BASE */
    event *events;
    size_t event_count;
    size_t event_capacity;
    bool frame_read;    /* the frame register was read in the run */
    uint8_t frame_bits; /* its frame bits as the last read gave them */
    uint32_t frames[FRAMES_KEPT]; /* where the run's exception frames went (6 bytes each) */
    size_t frame_count;
} change_log;

struct v2r_ctx {
    v2_native_rewrites *rs;
    v2_native_rewrite *rw;
    v2_m68k_cpu *cpu;
};

/* Memory below the stack pointers a routine started with: its own pushes, never compared. */
typedef struct stack_zones {
    uint32_t low[2];
    uint32_t high[2];
} stack_zones;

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
    v2_native_fn self;             /* the translated routine compared */
    uint32_t return_address;       /* where it returns */
    uint64_t stop;                 /* cycle at which the run is cut short */
    uint64_t activity;             /* writes and device reads of the run, all of them */
    uint32_t frame_handler;        /* the run's frame interrupt handler, 0: none */
    uint32_t frame_interrupts_run; /* frame interrupts the run took */
    uint64_t rewrite_accesses;     /* memory accesses of the rewrite run */

    uint64_t identical;
    uint64_t differed;
    uint64_t skipped;
    uint64_t events;
    uint64_t frame_interrupts;
    unsigned logged;

    /* Probes. */
    bool probes;              /* enabled */
    bool probing;             /* the comparison under way is a probe */
    v2_native_rewrite *extra; /* the rewrites compared by probes only */
    size_t extra_count;
    module_entries modules[V2_NATIVE_MAX_SLOTS];
    size_t module_count;
    uint64_t probe_identical;
    uint64_t probe_differed;
    uint64_t probe_skipped;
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
    free(l->events);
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

/* Forgets the changes (the bits set, then the entries) and the events. */
static void log_clear(change_log *l)
{
    for (size_t i = 0; i < l->count; ++i) {
        const change *e = &l->e[i];
        const uint32_t index = e->device ? (e->address - DEVICE_BASE) >> 1 : e->address;
        uint8_t *marks = e->device ? l->device_marks : l->ram_marks;

        marks[index >> 3] &= (uint8_t)~(1u << (index & 7u));
    }
    l->count = 0;
    l->event_count = 0;
    l->frame_read = false;
    l->frame_count = 0;
}

/*
 * An exception frame pushed in the run (A7 on it, in supervisor mode): its
 * bytes are the return address and status of the exception, never a result
 * (the translated code's return address differs from the one a rewrite's
 * system call or interrupt leaves). Most frames lie below the stack pointers
 * the routine started with; these do not when the routine switched stacks
 * (back to user mode, the system's stack taken for supervisor mode).
 */
static void note_frame(change_log *l, uint32_t a7)
{
    if (l != NULL && l->frame_count < FRAMES_KEPT) {
        l->frames[l->frame_count++] = a7 & ADDRESS_MASK;
    }
}

static bool in_frames(const change_log *l, const change *e)
{
    for (size_t i = 0; i < l->frame_count; ++i) {
        if (!e->device && e->address >= l->frames[i] &&
            e->address < l->frames[i] + EXCEPTION_FRAME) {
            return true;
        }
    }
    return false;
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

static event *add_event(v2_native_rewrites *rs)
{
    change_log *l = rs->current;
    event *e;

    if (l->event_count == l->event_capacity) {
        const size_t capacity = l->event_capacity != 0 ? l->event_capacity * 2 : EVENTS_INITIAL;
        event *grown = realloc(l->events, capacity * sizeof *grown);

        if (grown == NULL) {
            shadow_abort(rs, SKIP_FULL, 0);
            return NULL;
        }
        l->events = grown;
        l->event_capacity = capacity;
    }
    e = &l->events[l->event_count++];
    memset(e, 0, sizeof *e);
    return e;
}

static bool memory_like(const v2_native_rewrites *rs, uint32_t address, bool write)
{
    const v2_native_shadow *s = &rs->n->shadow;

    return address >= DEVICE_BASE && s->is_memory != NULL &&
           s->is_memory(s->context, address, write);
}

/* Whether an address is in the memory whose writes land as two registers say (text VRAM). */
static bool in_text(const v2_native_rewrites *rs, uint32_t address)
{
    const v2_native_shadow *s = &rs->n->shadow;

    return s->text_targets != NULL && address >= s->text_base &&
           address - s->text_base < s->text_size;
}

/* Whether a byte belongs to one of these two registers. */
static bool text_register(const v2_native_rewrites *rs, uint32_t address)
{
    const v2_native_shadow *s = &rs->n->shadow;

    return s->text_targets != NULL &&
           ((address & ~1u) == s->text_control || (address & ~1u) == s->text_mask);
}

static unsigned register_kind(const v2_native_rewrites *rs, uint32_t address)
{
    const v2_native_shadow *s = &rs->n->shadow;

    if (text_register(rs, address)) {
        return V2_NATIVE_REGISTER_STORED; /* the run's writes to text VRAM follow them */
    }
    return s->register_kind != NULL ? s->register_kind(s->context, address) : V2_NATIVE_REGISTER;
}

/* The byte the run last wrote at a register address, if it wrote one. */
static bool written_byte(const change_log *l, uint32_t address, uint8_t *value)
{
    for (size_t i = l->event_count; i-- > 0;) {
        const event *e = &l->events[i];

        if (e->size == 1 && e->address == address) {
            *value = (uint8_t)e->value;
            return true;
        }
        if (e->size == 2 && e->address == address) {
            *value = (uint8_t)(e->value >> 8);
            return true;
        }
        if (e->size == 2 && e->address + 1u == address) {
            *value = (uint8_t)e->value;
            return true;
        }
    }
    return false;
}

/*
 * A read of the register polled to wait for the frame (its byte is the low
 * byte of the value): the frame bits as they are at the first read of the
 * run, inverted at each read after it. Noted with the bits it gives.
 */
static uint16_t frame_read(v2_native_rewrites *rs, uint32_t a, unsigned size)
{
    const v2_native_shadow *s = &rs->n->shadow;
    change_log *l = rs->current;
    const uint16_t now = s->read_register(s->context, a, size);
    event *e;

    if (!l->frame_read) {
        l->frame_read = true;
        l->frame_bits = (uint8_t)(now & s->frame_bits);
    } else {
        l->frame_bits ^= s->frame_bits;
    }
    e = add_event(rs);
    if (e != NULL) {
        e->address = s->frame_register;
        e->value = l->frame_bits;
        e->size = 1;
        e->read = true;
    }
    return (uint16_t)((now & ~(uint16_t)s->frame_bits) | l->frame_bits);
}

/* A device register read: its value now, or what the run wrote there. */
static uint16_t device_read(v2_native_rewrites *rs, uint32_t a, unsigned size)
{
    const v2_native_shadow *s = &rs->n->shadow;
    uint16_t value;

    ++rs->activity;
    if (s->read_register == NULL) {
        shadow_abort(rs, SKIP_DEVICE, a);
        return 0xFFFF;
    }
    if (s->frame_bits != 0 &&
        (a == s->frame_register || (size == 2 && a + 1u == s->frame_register))) {
        return frame_read(rs, a, size);
    }
    value = s->read_register(s->context, a, size);
    if (register_kind(rs, a) == V2_NATIVE_REGISTER_SEPARATE) {
        return value; /* what is read there is not what is written there */
    }
    for (unsigned i = 0; i < size; ++i) {
        const uint32_t byte = a + i;
        const unsigned shift = size == 2 && i == 0 ? 8u : 0u;
        uint8_t written;

        if (!written_byte(rs->current, byte, &written)) {
            continue;
        }
        if (register_kind(rs, byte) != V2_NATIVE_REGISTER_STORED) {
            shadow_abort(rs, SKIP_READBACK, byte);
            return 0xFFFF;
        }
        value = (uint16_t)((value & ~(0xFFu << shift)) | (unsigned)written << shift);
    }
    return value;
}

/* A device register write: noted, not made. */
static void device_write(v2_native_rewrites *rs, uint32_t a, unsigned size, uint16_t value)
{
    const v2_native_shadow *s = &rs->n->shadow;
    event *e;

    if (s->read_register == NULL && s->register_kind == NULL) {
        shadow_abort(rs, SKIP_DEVICE, a);
        return;
    }
    if (register_kind(rs, a) == V2_NATIVE_REGISTER_MAPPING ||
        (size == 2 && register_kind(rs, a + 1u) == V2_NATIVE_REGISTER_MAPPING)) {
        shadow_abort(rs, SKIP_MAPPING, a);
        return;
    }
    e = add_event(rs);
    if (e != NULL) {
        e->address = a;
        e->value = value;
        e->size = (uint8_t)size;
    }
}

/* A word register of the text VRAM as the run left it: what it wrote there, else its value. */
static uint16_t text_register_value(v2_native_rewrites *rs, uint32_t address)
{
    const v2_native_shadow *s = &rs->n->shadow;
    uint16_t value = s->read_register != NULL ? s->read_register(s->context, address, 2) : 0;
    uint8_t written;

    if (written_byte(rs->current, address, &written)) {
        value = (uint16_t)((value & 0x00FFu) | (unsigned)written << 8);
    }
    if (written_byte(rs->current, address + 1u, &written)) {
        value = (uint16_t)((value & 0xFF00u) | written);
    }
    return value;
}

/*
 * A write to text VRAM: it lands on the planes and bits the run's text
 * registers choose, each word noted before it changes. The memory is written
 * directly (the real bus would follow the registers as they are outside the
 * run).
 */
static void text_write(v2_native_rewrites *rs, uint32_t a, uint16_t value, uint16_t lanes)
{
    const v2_native_shadow *s = &rs->n->shadow;
    const uint16_t control = text_register_value(rs, s->text_control);
    const uint16_t mask = text_register_value(rs, s->text_mask);
    uint32_t planes[4];
    uint16_t bits;
    const unsigned count = s->text_targets(a - s->text_base, control, mask, lanes, planes, &bits);

    for (unsigned i = 0; i < count && !rs->aborted; ++i) {
        uint8_t *p = s->text_memory + planes[i];

        note(rs, s->text_base + planes[i], true);
        v2_write_be16(p, (uint16_t)((v2_read_be16(p) & ~bits) | (value & bits)));
    }
}

static uint8_t shadow_read8(void *context, uint32_t a)
{
    v2_native_rewrites *rs = context;

    if (a < rs->ram_size) {
        return rs->ram[a];
    }
    if (memory_like(rs, a, false)) {
        return rs->real_bus.read8(rs->real_bus.context, a);
    }
    return (uint8_t)device_read(rs, a, 1);
}

static uint16_t shadow_read16(void *context, uint32_t a)
{
    v2_native_rewrites *rs = context;

    if (a < rs->ram_size) {
        return v2_read_be16(rs->ram + a);
    }
    if (memory_like(rs, a, false)) {
        return rs->real_bus.read16(rs->real_bus.context, a);
    }
    return device_read(rs, a, 2);
}

static void shadow_write8(void *context, uint32_t a, uint8_t v)
{
    v2_native_rewrites *rs = context;

    ++rs->activity;
    if (a < rs->ram_size) {
        note(rs, a, false);
        rs->ram[a] = v;
        return;
    }
    if (in_text(rs, a)) {
        text_write(rs, a, (a & 1u) ? v : (uint16_t)((unsigned)v << 8), (a & 1u) ? 0x00FF : 0xFF00);
        return;
    }
    if (!memory_like(rs, a, true)) {
        device_write(rs, a, 1, v);
        return;
    }
    note(rs, a & ~1u, true);
    rs->real_bus.write8(rs->real_bus.context, a, v);
}

static void shadow_write16(void *context, uint32_t a, uint16_t v)
{
    v2_native_rewrites *rs = context;

    ++rs->activity;
    if (a < rs->ram_size) {
        note(rs, a, false);
        note(rs, a + 1, false);
        v2_write_be16(rs->ram + a, v);
        return;
    }
    if (in_text(rs, a)) {
        text_write(rs, a, v, 0xFFFF);
        return;
    }
    if (!memory_like(rs, a, true)) {
        device_write(rs, a, 2, v);
        return;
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

/*
 * A TRAP goes on to its handler (translated code or the system software, see
 * shadow_execute); the DOS calls (line F) reach the system software the same
 * way. Any other exception ends the run.
 */
static void shadow_exception(void *context, v2_m68k_cpu *cpu, unsigned vector, uint32_t pc)
{
    v2_native_rewrites *rs = context;

    (void)pc;
    if ((vector >= V2_VEC_TRAP && vector < V2_VEC_TRAP + 16) || vector == V2_VEC_LINE_F) {
        note_frame(rs->current, cpu->a[7]);
        return;
    }
    shadow_abort(rs, SKIP_EXCEPTION, vector);
}

/* From now on the CPU works on the shadow bus, changes going to log. */
static void shadow_enter(v2_native_rewrites *rs, change_log *log)
{
    const v2_native_shadow *s = &rs->n->shadow;
    v2_m68k_cpu *c = rs->cpu;

    rs->frame_handler = s->frame_handler != NULL ? s->frame_handler(s->context) : 0;
    rs->frame_interrupts_run = 0;
    if (s->run_begins != NULL) {
        s->run_begins(s->context);
    }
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
    c->stop_cycle = rs->stop;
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

/* Puts back what a run changed (real bus back; text VRAM directly, as text_write wrote it). */
static void log_undo(v2_native_rewrites *rs, const change_log *l)
{
    const v2_m68k_bus *bus = &rs->cpu->bus;
    const v2_native_shadow *s = &rs->n->shadow;

    for (size_t i = l->count; i-- > 0;) {
        const change *e = &l->e[i];

        if (e->device && in_text(rs, e->address)) {
            v2_write_be16(s->text_memory + (e->address - s->text_base), e->old);
        } else if (e->device) {
            bus->write16(bus->context, e->address, e->old);
        } else {
            rs->ram[e->address] = (uint8_t)e->old;
        }
    }
}

/* ---------------------------------------------------------------------------------------------
 * Running translated code alone
 */

/* The system software reached at pc: the call completed without effect, or the run ends. */
static void system_call(v2_native_rewrites *rs, uint32_t pc)
{
    const v2_native_shadow *s = &rs->n->shadow;
    v2_m68k_cpu *c = rs->cpu;
    uint32_t registers[15];
    v2_native_call call = {0, 0};
    event *e;

    memcpy(registers, c->d, sizeof c->d);
    memcpy(registers + 8, c->a, 7 * sizeof c->a[0]);
    if (s->system_call == NULL || !s->system_call(s->context, c, pc, &call)) {
        shadow_abort(rs, SKIP_SYSTEM, pc);
        return;
    }
    if (call.service == 0) {
        return;
    }
    if (s->frame_service != 0 && call.service == s->frame_service) {
        rs->frame_handler = registers[9]; /* A1: installed for the rest of the run, or removed */
    }
    e = add_event(rs);
    if (e == NULL) {
        return;
    }
    e->address = call.service;
    e->inputs = (uint16_t)(call.inputs & 0x7FFFu);
    for (unsigned i = 0; i < 15; ++i) {
        if (e->inputs & (1u << i)) {
            e->registers[i] = registers[i];
        }
    }
}

/*
 * The frame interrupt taken as the CPU takes an interrupt of its level, its
 * handler entered: back at return_pc with its RTE. False (nothing done) when
 * the run has no handler, when the mask holds the interrupt back, or after
 * too many.
 */
static bool frame_interrupt(v2_native_rewrites *rs, uint32_t return_pc)
{
    v2_m68k_cpu *c = rs->cpu;
    const uint16_t old = c->sr;

    if (rs->frame_handler == 0 || ((old >> 8) & 7u) >= FRAME_LEVEL ||
        rs->frame_interrupts_run >= FRAME_INTERRUPTS_MAX) {
        return false;
    }
    ++rs->frame_interrupts_run;
    v2_m68k_set_sr(
        c, (uint16_t)(((old | V2_SR_S) & ~(V2_SR_T | V2_SR_IPL)) | (uint16_t)(FRAME_LEVEL << 8)));
    v2_m68k_push32(c, return_pc);
    v2_m68k_push16(c, old);
    note_frame(rs->current, c->a[7]);
    c->cycles += FRAME_INTERRUPT_CYCLES;
    c->pc = rs->frame_handler;
    return true;
}

/* What a loop that does nothing comes back to. */
typedef struct cpu_state {
    uint32_t pc;
    uint32_t d[8];
    uint32_t a[8];
    uint32_t sr;
} cpu_state;

static void state_of(const v2_m68k_cpu *c, cpu_state *s)
{
    s->pc = c->pc & ADDRESS_MASK;
    memcpy(s->d, c->d, sizeof s->d);
    memcpy(s->a, c->a, sizeof s->a);
    s->sr = c->sr;
}

/*
 * Whether the translated code waits doing nothing: from where it is, it
 * comes back to the very same state (PC, registers, status register) within
 * a few jumps, without writing or reading a device (system calls read their
 * device or write their results). Nothing but an interrupt could end such a
 * loop. What runs meanwhile is the run going on (up to target, where the run
 * stops).
 */
static bool waiting(v2_native_rewrites *rs, uint32_t target)
{
    v2_m68k_cpu *c = rs->cpu;
    const uint64_t activity = rs->activity;
    const size_t events = rs->current->event_count;
    cpu_state start;

    state_of(c, &start);
    for (unsigned i = 0; i < SPIN_JUMPS; ++i) {
        const uint32_t pc = c->pc & ADDRESS_MASK;
        const uint64_t cycles = c->cycles;
        cpu_state now;
        v2_native_fn f;

        if (pc == target || c->halted || c->stopped || c->cycles >= rs->stop ||
            (c->hook != NULL && pc >= c->hook_start && pc < c->hook_end)) {
            return false;
        }
        f = v2_native_find(c, pc);
        if (f == NULL) {
            return false;
        }
        c->stop_cycle = c->cycles; /* back at the next jump */
        f(c);
        if (((c->pc & ADDRESS_MASK) == pc && c->cycles == cycles) || rs->activity != activity ||
            rs->current->event_count != events) {
            return false;
        }
        state_of(c, &now);
        if (memcmp(&start, &now, sizeof start) == 0) {
            return true;
        }
    }
    return false;
}

/*
 * Native code run from the PC until it returns: in a slice of SPIN_SLICE
 * cycles when the run has a frame interrupt handler, after which a wait
 * (waiting, up to target) gets the frame interrupt.
 */
static void run_native(v2_native_rewrites *rs, v2_native_fn f, uint32_t target)
{
    v2_m68k_cpu *c = rs->cpu;
    const uint64_t cycles = c->cycles;
    const uint64_t activity = rs->activity;
    const size_t events = rs->current->event_count;
    const bool sliced = rs->frame_handler != 0 && cycles + SPIN_SLICE < rs->stop;

    c->stop_cycle = sliced ? cycles + SPIN_SLICE : rs->stop;
    f(c);
    if (sliced && c->cycles >= cycles + SPIN_SLICE && rs->activity == activity &&
        rs->current->event_count == events && waiting(rs, target)) {
        frame_interrupt(rs, c->pc);
    }
}

/*
 * Runs translated code from the PC until it reaches target (a return
 * address), going on after the exceptions, the changes of the interrupt
 * mask and the jumps after which native code returns (and after the slices
 * of run_native). Ends the run (does not return) on whatever cannot be run
 * alone.
 */
static void shadow_execute(v2_native_rewrites *rs, uint32_t target)
{
    v2_m68k_cpu *c = rs->cpu;

    for (;;) {
        const uint32_t pc = c->pc & ADDRESS_MASK;
        const uint64_t cycles = c->cycles;
        v2_native_fn f;

        if (pc == target) {
            return;
        }
        if (c->halted || c->stopped) {
            shadow_abort(rs, SKIP_EXCEPTION, pc);
            return;
        }
        if (c->cycles >= rs->stop) {
            shadow_abort(rs, SKIP_BUDGET, pc);
            return;
        }
        if (c->hook != NULL && pc >= c->hook_start && pc < c->hook_end) {
            system_call(rs, pc);
            continue;
        }
        f = v2_native_find(c, pc); /* none at a watched address */
        if (f == NULL) {
            shadow_abort(rs, SKIP_LEFT, pc);
            return;
        }
        run_native(rs, f, target);
        if ((c->pc & ADDRESS_MASK) == pc && c->cycles == cycles && !c->halted) {
            shadow_abort(rs, SKIP_LEFT, pc); /* no progress */
            return;
        }
    }
}

static void run_translated(v2_m68k_cpu *c)
{
    const v2_native *n = c->native_context;
    v2_native_rewrites *rs = n->rewrites;
    const uint32_t target = rs->return_address & ADDRESS_MASK;

    run_native(rs, rs->self, target);
    shadow_execute(rs, target);
}

/* The rewrite; for an exception handler, then the return from it (RTE). */
static void run_rewrite(v2_m68k_cpu *cpu)
{
    const v2_native *n = cpu->native_context;
    v2r_ctx *ctx = n->rewrites->ctx;

    ctx->rw->routine->run(ctx);
    if (ctx->rw->routine->handler) {
        v2_m68k_return_from_exception(cpu);
    }
}

/* ---------------------------------------------------------------------------------------------
 * Comparison
 */

static const char *const k_register_names[15] = {"D0", "D1", "D2", "D3", "D4", "D5", "D6", "D7",
                                                 "A0", "A1", "A2", "A3", "A4", "A5", "A6"};

typedef struct difference {
    char registers[320];
    char events[256];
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

static uint32_t inactive_stack(const v2_m68k_cpu *c)
{
    return (c->sr & V2_SR_S) ? c->usp : c->ssp;
}

/* frame: the bytes the call left on the stack (4: a return address; 6: an exception frame). */
static stack_zones zones_of(const v2_m68k_cpu *before, unsigned frame)
{
    const uint32_t tops[2] = {(before->a[7] + frame) & ADDRESS_MASK,
                              inactive_stack(before) & ADDRESS_MASK};
    stack_zones z;

    for (unsigned i = 0; i < 2; ++i) {
        z.high[i] = tops[i];
        z.low[i] = tops[i] > STACK_ZONE ? tops[i] - STACK_ZONE : 0;
    }
    return z;
}

static bool in_zones(const stack_zones *z, const change *e)
{
    if (e->device) {
        return false;
    }
    for (unsigned i = 0; i < 2; ++i) {
        if (e->address >= z->low[i] && e->address < z->high[i]) {
            return true;
        }
    }
    return false;
}

static size_t describe_event(const event *e, char *out, size_t capacity)
{
    size_t length;

    if (e == NULL) {
        return (size_t)snprintf(out, capacity, "nothing");
    }
    if (e->read) {
        return (size_t)snprintf(out, capacity, "frame wait read $%06X (bits $%02X)",
                                (unsigned)e->address, (unsigned)e->value);
    }
    if (e->size != 0) {
        return (size_t)snprintf(out, capacity, "write $%06X.%c = $%0*X", (unsigned)e->address,
                                e->size == 1 ? 'b' : 'w', e->size * 2, (unsigned)e->value);
    }
    length = (size_t)snprintf(out, capacity, "call $%X", (unsigned)e->address);
    for (unsigned i = 0; i < 15 && length + 16 < capacity; ++i) {
        if (e->inputs & (1u << i)) {
            length += (size_t)snprintf(out + length, capacity - length, " %s=$%X",
                                       k_register_names[i], (unsigned)e->registers[i]);
        }
    }
    return length;
}

static bool same_event(const event *x, const event *y)
{
    if (x->size != y->size || x->address != y->address || x->read != y->read) {
        return false;
    }
    if (x->size != 0) {
        return x->value == y->value;
    }
    return x->inputs == y->inputs && memcmp(x->registers, y->registers, sizeof x->registers) == 0;
}

/* The device writes and system calls of both runs, in order; describes the first difference. */
static bool same_events(const change_log *x, const change_log *y, char *out, size_t capacity)
{
    const size_t n = x->event_count > y->event_count ? x->event_count : y->event_count;

    for (size_t i = 0; i < n; ++i) {
        const event *a = i < x->event_count ? &x->events[i] : NULL;
        const event *b = i < y->event_count ? &y->events[i] : NULL;
        size_t length;

        if (a != NULL && b != NULL && same_event(a, b)) {
            continue;
        }
        length = (size_t)snprintf(out, capacity, "event %zu of %zu/%zu: ", i + 1, x->event_count,
                                  y->event_count);
        length += describe_event(a, out + length, capacity - length);
        if (length + 4 < capacity) {
            length += (size_t)snprintf(out + length, capacity - length, " / ");
            describe_event(b, out + length, capacity - length);
        }
        return false;
    }
    return true;
}

static void note_register(difference *d, size_t *length, const char *name, uint32_t x, uint32_t y)
{
    if (x != y && *length + 32 < sizeof d->registers) {
        *length += (size_t)snprintf(d->registers + *length, sizeof d->registers - *length,
                                    " %s $%08X/$%08X", name, (unsigned)x, (unsigned)y);
    }
}

/* Compares the runs, main memory and video memory holding what the rewrite left. */
static bool same_results(const v2_native_rewrites *rs, const v2r_routine *routine,
                         const v2_m68k_cpu *before, const v2_m68k_cpu *translated,
                         const v2_m68k_cpu *rewritten, difference *d)
{
    const stack_zones zones = zones_of(before, routine->handler ? 6u : 4u);
    size_t length = 0;

    memset(d, 0, sizeof *d);
    for (unsigned i = 0; i < 15; ++i) {
        if ((routine->scratch & (1u << i)) == 0) {
            note_register(d, &length, k_register_names[i],
                          i < 8 ? translated->d[i] : translated->a[i - 8],
                          i < 8 ? rewritten->d[i] : rewritten->a[i - 8]);
        }
    }
    if (routine->handler) {
        /* Both returned from the exception: the frame popped, SR taken back from it. */
        note_register(d, &length, "A7", translated->a[7], rewritten->a[7]);
        note_register(d, &length, (translated->sr & V2_SR_S) ? "USP" : "SSP",
                      inactive_stack(translated), inactive_stack(rewritten));
        note_register(d, &length, "SR", translated->sr, rewritten->sr);
    } else {
        /* The translated routine has popped its return address; the rewrite never pushed it. */
        note_register(d, &length, "A7", translated->a[7] - 4u, rewritten->a[7]);
        note_register(d, &length, (translated->sr & V2_SR_S) ? "USP" : "SSP",
                      inactive_stack(translated), inactive_stack(rewritten));
        note_register(d, &length, "SR", translated->sr & 0xFF00u, rewritten->sr & 0xFF00u);
        if (routine->flags) {
            note_register(d, &length, "CCR", translated->sr & 0x1Fu, rewritten->sr & 0x1Fu);
        }
    }
    /* What the translated routine changed must be there (but its own pushes). */
    for (size_t i = 0; i < rs->translated.count; ++i) {
        const change *e = &rs->translated.e[i];
        uint16_t now;

        if (in_zones(&zones, e) || in_frames(&rs->translated, e) || in_frames(&rs->rewritten, e)) {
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
        const bool compared = e->device ? device_changed(&rs->translated, e->address)
                                        : ram_changed(&rs->translated, e->address);
        uint16_t now;

        if (compared || in_zones(&zones, e) || in_frames(&rs->translated, e) ||
            in_frames(&rs->rewritten, e)) {
            continue;
        }
        now = current_value(rs, e);
        if (now != e->old) {
            note_memory(d, e, e->old, now);
        }
    }
    same_events(&rs->translated, &rs->rewritten, d->events, sizeof d->events);
    return d->registers[0] == '\0' && d->memory == 0 && d->events[0] == '\0';
}

/* ---------------------------------------------------------------------------------------------
 * Verification
 */

/* The tally the comparison under way counts in: the call's or the probe's. */
static tally *tally_of(const v2_native_rewrites *rs, v2_native_rewrite *rw)
{
    return rs->probing ? &rw->probed : &rw->called;
}

static void skip(v2_native_rewrites *rs, v2_native_rewrite *rw, skip_reason reason,
                 skip_reason detail, uint32_t address)
{
    const v2r_routine *routine = rw->routine;
    tally *t = tally_of(rs, rw);
    const char *what = rs->probing ? "probe" : "call";

    if (t->skipped[reason]++ == 0) {
        if (reason == SKIP_REWRITE && detail != SKIP_REWRITE) {
            V2_LOGI(LOG_TAG, "%s $%06X %s: comparison skipped (%s: %s, $%06X), %s %llu",
                    routine->module, (unsigned)routine->entry, routine->name, k_skip_text[reason],
                    k_skip_text[detail], (unsigned)address, what, (unsigned long long)t->calls);
        } else {
            V2_LOGI(LOG_TAG, "%s $%06X %s: comparison skipped (%s, $%06X), %s %llu",
                    routine->module, (unsigned)routine->entry, routine->name, k_skip_text[reason],
                    (unsigned)address, what, (unsigned long long)t->calls);
        }
    }
    t->skip_address[reason] = address;
    if (rs->probing) {
        ++rs->probe_skipped;
    } else {
        ++rs->skipped;
    }
}

static void report(v2_native_rewrites *rs, v2_native_rewrite *rw, const difference *d)
{
    const v2r_routine *routine = rw->routine;
    const tally *t = tally_of(rs, rw);

    if (t->differed != 1 && rs->logged >= DIFFERENCES_LOGGED) {
        return;
    }
    ++rs->logged;
    V2_LOGW(LOG_TAG, "%s $%06X %s: %s %llu differs from the translated code", routine->module,
            (unsigned)routine->entry, routine->name, rs->probing ? "probe" : "call",
            (unsigned long long)t->calls);
    if (d->registers[0] != '\0') {
        V2_LOGW(LOG_TAG, "  registers (translated/rewritten):%s", d->registers);
    }
    if (d->memory != 0) {
        V2_LOGW(LOG_TAG, "  %zu %s differ, the first at $%06X: $%0*X translated, $%0*X rewritten",
                d->memory, d->memory == 1 ? "place" : "places", (unsigned)d->address,
                d->device ? 4 : 2, (unsigned)d->expected, d->device ? 4 : 2, (unsigned)d->found);
    }
    if (d->events[0] != '\0') {
        V2_LOGW(LOG_TAG, "  device accesses and system calls (translated/rewritten): %s",
                d->events);
    }
}

/*
 * Whether the translated run ended as a return from the routine. A routine
 * may leave the CPU in another mode (switching to supervisor mode is one's
 * purpose): the rewrite must then leave it the same way (same_results). An
 * exception handler returns with the system stack above its frame, in the
 * mode the frame's SR gives.
 */
static bool returned(const v2_m68k_cpu *before, const v2_m68k_cpu *after, uint32_t return_address,
                     bool handler)
{
    if ((after->pc & ADDRESS_MASK) != (return_address & ADDRESS_MASK) || after->stopped ||
        after->halted) {
        return false;
    }
    if (handler) {
        return v2_m68k_get_ssp(after) == before->a[7] + 6u;
    }
    return after->a[7] == before->a[7] + 4u;
}

static void verify(v2_native_rewrites *rs, v2_native_rewrite *rw, v2_native_fn self)
{
    v2_m68k_cpu *c = rs->cpu;
    const v2r_routine *routine = rw->routine;
    const uint32_t sp = c->a[7];
    /* What the call left on the stack: a return address, or SR and the PC of an exception. */
    const uint32_t frame = routine->handler ? 6u : 4u;
    v2_m68k_cpu before;
    v2_m68k_cpu translated;
    v2_m68k_cpu rewritten;
    v2r_ctx ctx;
    difference d;
    uint32_t return_address;
    uint32_t waited; /* frame interrupts the translated routine waited for */
    bool completed;
    tally *t = tally_of(rs, rw);

    ++t->calls;
    if ((sp & 1u) != 0 || (sp & ADDRESS_MASK) + frame > rs->ram_size ||
        (routine->handler && (c->sr & V2_SR_S) == 0)) {
        skip(rs, rw, SKIP_STACK, SKIP_STACK, sp);
        return;
    }
    return_address = v2_read_be32(rs->ram + (sp & ADDRESS_MASK) + frame - 4u);
    memcpy(&before, c, sizeof before);

    /* The translated routine alone, up to its return. */
    rs->self = self;
    rs->return_address = return_address;
    rs->stop = c->cycles + (routine->budget != 0 ? routine->budget : (uint32_t)V2R_BUDGET);
    if (rs->probing && rs->stop > c->cycles + PROBE_BUDGET) {
        rs->stop = c->cycles + PROBE_BUDGET;
    }
    shadow_enter(rs, &rs->translated);
    completed = v2_m68k_call_guarded(c, run_translated);
    shadow_leave(rs);
    waited = rs->frame_interrupts_run;
    memcpy(&translated, c, sizeof translated);
    log_finals(rs, &rs->translated);
    log_undo(rs, &rs->translated);
    memcpy(c, &before, sizeof *c);
    if (rs->aborted || !completed ||
        !returned(&before, &translated, return_address, routine->handler)) {
        const skip_reason reason =
            rs->aborted ? rs->abort_reason
                        : (!completed || translated.halted ? SKIP_EXCEPTION : SKIP_LEFT);

        skip(rs, rw, reason, reason, rs->aborted ? rs->abort_address : translated.pc);
        log_clear(&rs->translated);
        return;
    }

    /* The rewrite, from the same state. */
    ctx.rs = rs;
    ctx.rw = rw;
    ctx.cpu = c;
    rs->ctx = &ctx;
    rs->rewrite_accesses = 0;
    shadow_enter(rs, &rs->rewritten);
    completed = v2_m68k_call_guarded(c, run_rewrite);
    shadow_leave(rs);
    rs->ctx = NULL;
    memcpy(&rewritten, c, sizeof rewritten);
    if (!completed || rs->aborted) {
        log_undo(rs, &rs->rewritten);
        memcpy(c, &before, sizeof *c);
        skip(rs, rw, rs->aborted && rs->abort_reason == SKIP_FULL ? SKIP_FULL : SKIP_REWRITE,
             rs->aborted ? rs->abort_reason : SKIP_EXCEPTION, rs->abort_address);
        log_clear(&rs->translated);
        log_clear(&rs->rewritten);
        return;
    }
    rs->real_bus = c->bus;
    if (same_results(rs, routine, &before, &translated, &rewritten, &d)) {
        ++t->identical;
        t->events += rs->translated.event_count;
        t->frame_interrupts += waited;
        if (rs->probing) {
            ++rs->probe_identical;
        } else {
            ++rs->identical;
            rs->events += rs->translated.event_count;
            rs->frame_interrupts += waited;
        }
    } else {
        ++t->differed;
        if (rs->probing) {
            ++rs->probe_differed;
        } else {
            ++rs->differed;
        }
        report(rs, rw, &d);
    }
    log_undo(rs, &rs->rewritten);
    memcpy(c, &before, sizeof *c);
    log_clear(&rs->translated);
    log_clear(&rs->rewritten);
}

/* Where a routine's entry is now (its listing address moved with a relocatable program). */
static uint32_t entry_now(const v2_native_rewrite *rw)
{
    const v2_native_module *m = rw->module;
    const uint32_t listing = rw->routine->entry;

    if (m->relocatable && m->base != NULL && listing >= m->link_base && listing < DEVICE_BASE) {
        return *m->base + (listing - m->link_base);
    }
    return listing;
}

/*
 * A probe: the routine compared as if called from here, a return address
 * pushed for it (below the stack pointer, put back afterwards); the CPU as
 * it was after.
 */
static void probe(v2_native_rewrites *rs, v2_native_rewrite *rw)
{
    v2_m68k_cpu *c = rs->cpu;
    const uint32_t sp = c->a[7];
    const uint32_t pc = c->pc;
    const uint32_t at = (sp - 4u) & ADDRESS_MASK;
    uint8_t saved[4];

    if ((sp & 1u) != 0 || at + sizeof saved > rs->ram_size) {
        return;
    }
    memcpy(saved, rs->ram + at, sizeof saved);
    v2_write_be32(rs->ram + at, SENTINEL);
    c->a[7] = sp - 4u;
    c->pc = entry_now(rw);
    rs->probing = true;
    verify(rs, rw, rw->module->functions[rw->function]);
    rs->probing = false;
    c->a[7] = sp;
    c->pc = pc;
    memcpy(rs->ram + at, saved, sizeof saved);
}

/* An attached routine of m entered: at the probe points, m's routines not called yet probed. */
static void probe_module(v2_native_rewrites *rs, const v2_native_module *m)
{
    module_entries *me = NULL;
    bool point = false;

    for (size_t i = 0; i < rs->module_count && me == NULL; ++i) {
        if (rs->modules[i].m == m) {
            me = &rs->modules[i];
        }
    }
    if (me == NULL) {
        if (rs->module_count == V2_NATIVE_MAX_SLOTS) {
            return;
        }
        me = &rs->modules[rs->module_count++];
        me->m = m;
        me->entries = 0;
    }
    ++me->entries;
    for (size_t k = 0; k < sizeof k_probe_points / sizeof k_probe_points[0]; ++k) {
        point = point || me->entries == k_probe_points[k];
    }
    if (!point) {
        return;
    }
    for (size_t i = 0; i < rs->count + rs->extra_count; ++i) {
        v2_native_rewrite *rw = i < rs->count ? &rs->records[i] : &rs->extra[i - rs->count];

        /*
         * Exception handlers left out (their frame is not a return address);
         * a routine no longer probed once a probe was identical, or after a
         * few over the budget.
         */
        if (rw->module == m && rw->called.calls == 0 && !rw->routine->handler &&
            rw->probed.identical == 0 && rw->probed.skipped[SKIP_BUDGET] < PROBES_OVER_BUDGET) {
            probe(rs, rw);
        }
    }
}

bool v2_native_rewrite_hook(v2_m68k_cpu *c, v2_native_rewrite *rw, v2_native_fn self, uint32_t pc)
{
    v2_native_rewrites *rs = rw->owner;

    if (rs == NULL || rs->depth != 0 || rs->cpu != c) {
        return false; /* inside a shadow run: the translated code alone */
    }
    c->pc = pc;
    verify(rs, rw, self);
    if (rs->probes) {
        probe_module(rs, rw->module);
    }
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

uint16_t v2r_sr(const v2r_ctx *r)
{
    return r->cpu->sr;
}

void v2r_set_sr(v2r_ctx *r, uint16_t sr)
{
    v2_m68k_set_sr(r->cpu, sr);
}

void v2r_wait_for_interrupt(v2r_ctx *r)
{
    shadow_abort(r->rs, SKIP_WAIT, r->cpu->pc);
}

void v2r_wait_for_frame_interrupt(v2r_ctx *r)
{
    v2_native_rewrites *rs = r->rs;

    if (!frame_interrupt(rs, SENTINEL)) {
        shadow_abort(rs, SKIP_WAIT, r->cpu->pc);
        return;
    }
    shadow_execute(rs, SENTINEL);
}

/* A memory access of the rewrite, counted: past the limit, it is taken to loop for ever. */
static void rewrite_access(v2r_ctx *r, uint32_t address)
{
    if (++r->rs->rewrite_accesses > REWRITE_ACCESSES_MAX) {
        shadow_abort(r->rs, SKIP_REWRITE, address);
    }
}

uint8_t v2r_rd8(v2r_ctx *r, uint32_t address)
{
    rewrite_access(r, address);
    return shadow_read8(r->rs, address & ADDRESS_MASK);
}

uint16_t v2r_rd16(v2r_ctx *r, uint32_t address)
{
    rewrite_access(r, address);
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
    rewrite_access(r, address);
    shadow_write8(r->rs, address & ADDRESS_MASK, value);
}

void v2r_wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    rewrite_access(r, address);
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

void v2r_call(v2r_ctx *r, uint32_t listing)
{
    v2_native_rewrites *rs = r->rs;
    v2_m68k_cpu *c = r->cpu;
    const uint32_t sp = c->a[7];

    if ((sp & 1u) != 0) {
        shadow_abort(rs, SKIP_REWRITE, sp);
        return;
    }
    c->a[7] = sp - 4u;
    shadow_write16(rs, c->a[7] & ADDRESS_MASK, (uint16_t)(SENTINEL >> 16));
    shadow_write16(rs, (c->a[7] + 2u) & ADDRESS_MASK, (uint16_t)SENTINEL);
    c->pc = v2r_address(r, listing);
    shadow_execute(rs, SENTINEL);
    if (c->a[7] != sp) {
        shadow_abort(rs, SKIP_LEFT, c->pc); /* did not return as called */
    }
}

void v2r_trap(v2r_ctx *r, unsigned n)
{
    v2_m68k_exception(r->cpu, V2_VEC_TRAP + (n & 15u), SENTINEL);
    shadow_execute(r->rs, SENTINEL);
}

void v2r_iocs(v2r_ctx *r, uint32_t d0)
{
    v2r_set_d(r, 0, d0);
    v2r_trap(r, 15);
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

size_t v2_native_probe_rewrites(v2_native *n, const v2r_routine *extra, size_t count)
{
    v2_native_rewrites *rs = n->rewrites;

    if (rs == NULL || rs->probes) {
        return 0;
    }
    rs->probes = true;
    if (count != 0) {
        rs->extra = calloc(count, sizeof *rs->extra);
        if (rs->extra == NULL) {
            return 0;
        }
    }
    for (size_t i = 0; i < count; ++i) {
        const v2r_routine *routine = &extra[i];
        const v2_native_module *module = NULL;
        uint32_t function = 0;

        for (size_t s = 0; s < n->count && module == NULL; ++s) {
            if (same_module_name(n->slots[s].m->name, routine->module) &&
                find_function(n->slots[s].m, routine->entry, &function)) {
                module = n->slots[s].m;
            }
        }
        if (module == NULL) {
            V2_LOGW(LOG_TAG, "%s $%06X %s: no translated routine starts there, not probed",
                    routine->module, (unsigned)routine->entry, routine->name);
            continue;
        }
        {
            v2_native_rewrite *rw = &rs->extra[rs->extra_count++];

            rw->routine = routine;
            rw->module = module;
            rw->function = function;
            rw->owner = rs;
        }
    }
    V2_LOGI(LOG_TAG,
            "probes: routines not called yet compared from states of the game, %zu more compared "
            "by probes only",
            rs->extra_count);
    return rs->extra_count;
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
    free(rs->extra);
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

/* A routine's line of the summary: its calls, or its probes. */
static void log_tally(const v2_native_rewrite *rw, const tally *t, const char *what)
{
    char extra[384];
    size_t length = 0;

    if (t->calls == 0) {
        return;
    }
    extra[0] = '\0';
    if (t->events != 0) {
        length += (size_t)snprintf(extra, sizeof extra, ", %llu device accesses and calls",
                                   (unsigned long long)t->events);
    }
    if (t->frame_interrupts != 0) {
        length += (size_t)snprintf(extra + length, sizeof extra - length,
                                   ", %llu frame interrupts waited for",
                                   (unsigned long long)t->frame_interrupts);
    }
    for (unsigned k = 0; k < SKIP_COUNT; ++k) {
        if (t->skipped[k] != 0 && length + 100 < sizeof extra) {
            length += (size_t)snprintf(
                extra + length, sizeof extra - length, ", %llu skipped (%s, $%06X)",
                (unsigned long long)t->skipped[k], k_skip_text[k], (unsigned)t->skip_address[k]);
        }
    }
    if (t->differed != 0) {
        V2_LOGW(LOG_TAG, "  %-8s $%06X %-24s %8llu %s: %llu differ, %llu identical%s",
                rw->routine->module, (unsigned)rw->routine->entry, rw->routine->name,
                (unsigned long long)t->calls, what, (unsigned long long)t->differed,
                (unsigned long long)t->identical, extra);
    } else {
        V2_LOGI(LOG_TAG, "  %-8s $%06X %-24s %8llu %s: %llu identical%s", rw->routine->module,
                (unsigned)rw->routine->entry, rw->routine->name, (unsigned long long)t->calls, what,
                (unsigned long long)t->identical, extra);
    }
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
                "code, %llu skipped; %llu device accesses and system calls compared",
                (unsigned long long)total, (unsigned long long)rs->identical,
                (unsigned long long)rs->skipped, (unsigned long long)rs->events);
    } else {
        V2_LOGW(LOG_TAG,
                "rewritten routines: %llu calls, %llu differ from the translated code, %llu "
                "identical, %llu skipped",
                (unsigned long long)total, (unsigned long long)rs->differed,
                (unsigned long long)rs->identical, (unsigned long long)rs->skipped);
    }
    if (rs->frame_interrupts != 0) {
        V2_LOGI(LOG_TAG, "frame interrupts waited for in the identical comparisons: %llu",
                (unsigned long long)rs->frame_interrupts);
    }
    if (rs->probes) {
        const uint64_t probes = rs->probe_identical + rs->probe_differed + rs->probe_skipped;

        if (rs->probe_differed == 0) {
            V2_LOGI(LOG_TAG,
                    "probes: %llu comparisons of routines not called yet, all %llu made identical, "
                    "%llu skipped",
                    (unsigned long long)probes, (unsigned long long)rs->probe_identical,
                    (unsigned long long)rs->probe_skipped);
        } else {
            V2_LOGW(LOG_TAG,
                    "probes: %llu comparisons of routines not called yet, %llu differ, %llu "
                    "identical, %llu skipped",
                    (unsigned long long)probes, (unsigned long long)rs->probe_differed,
                    (unsigned long long)rs->probe_identical, (unsigned long long)rs->probe_skipped);
        }
    }
    for (size_t i = 0; i < rs->count + rs->extra_count; ++i) {
        const v2_native_rewrite *rw = i < rs->count ? &rs->records[i] : &rs->extra[i - rs->count];

        log_tally(rw, &rw->called, "calls");
        log_tally(rw, &rw->probed, "probes");
    }
}
