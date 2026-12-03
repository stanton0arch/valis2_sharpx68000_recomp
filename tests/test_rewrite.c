/*
 * Tests of the comparison of rewritten routines with the translated code: a
 * toy module whose functions are written as valis2_recomp writes them, and
 * rewrites of them that agree or not. Every comparison must be undone: the
 * machine after a call is the one the translated routine alone leaves.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "base/bytes.h"
#include "m68k/m68k_cpu.h"
#include "native/native.h"
#include "native/native_rt.h"
#include "native/rewrite.h"
#include "test.h"

enum {
    RAM = 0x10000,
    VIDEO = 0xC00000, /* plain memory for the comparisons */
    VIDEO_SIZE = 0x100,
    DEVICE = 0xE88001,  /* a register whose reads do not give back what was written */
    STORED = 0xE80018,  /* registers whose reads do (8 bytes) */
    MAPPING = 0xE8002A, /* a register that changes how memory behaves */
    STATUS = 0xE90003,  /* written: data; read: a status */
    FRAME = 0xE88009,   /* polled for the frame: bit 4 changes at each read, bit 6 is set */
    STACK = 0x8000,
    RETURN = 0x3000,
    SPAN = 0x1000,                         /* the toy module: $2000-$2FFF */
    SYSTEM = 0xFE0000,                      /* the system software's entry points */
    TRAP15_ENTRY = SYSTEM + 0x200 + 2 * 47, /* where TRAP #15 goes */
    TEXT = 0xE00000,                        /* a text memory of four planes ($40 bytes each) */
    TEXT_PLANE = 0x40,
    TEXT_SIZE = 4 * TEXT_PLANE,
    TEXT_MASK = 0xE8002E /* with MAPPING, the registers of the text memory */
};

typedef struct toy_memory {
    uint8_t ram[RAM];
    uint8_t video[VIDEO_SIZE];
    uint8_t text[TEXT_SIZE];
    uint16_t text_control; /* MAPPING as written */
    uint8_t stored[8];
    unsigned device_reads;
    unsigned device_writes;
    unsigned frame_reads;
} toy_memory;

static toy_memory g_mem;

static uint8_t t_value8(const toy_memory *m, uint32_t a)
{
    if (a < RAM) {
        return m->ram[a];
    }
    if (a == FRAME) {
        return (uint8_t)(0x40u | ((m->frame_reads & 1u) != 0 ? 0x10u : 0u));
    }
    if (a >= VIDEO && a < VIDEO + VIDEO_SIZE) {
        return m->video[a - VIDEO];
    }
    if (a >= STORED && a < STORED + 8) {
        return m->stored[a - STORED];
    }
    if (a >= TEXT && a < TEXT + TEXT_SIZE) {
        return m->text[a - TEXT];
    }
    if ((a & ~1u) == MAPPING) {
        return (uint8_t)((a & 1u) ? m->text_control : m->text_control >> 8);
    }
    return 0xFF;
}

/*
 * Where a write to the text memory lands: with MAPPING bit 8 set, on the
 * planes of its bits 4-7 at once (no bit mask in this toy).
 */
static unsigned t_text_targets(uint32_t offset, uint16_t control, uint16_t mask, uint16_t lanes,
                               uint32_t planes[4], uint16_t *bits)
{
    unsigned count = 0;

    (void)mask;
    *bits = lanes;
    if ((control & 0x100u) == 0) {
        planes[count++] = offset & ~1u;
        return count;
    }
    for (unsigned p = 0; p < 4; ++p) {
        if (control & (0x10u << p)) {
            planes[count++] = p * TEXT_PLANE + (offset & (TEXT_PLANE - 2u));
        }
    }
    return count;
}

static void t_text_write(toy_memory *m, uint32_t a, uint16_t value, uint16_t lanes)
{
    uint32_t planes[4];
    uint16_t bits;
    const unsigned count = t_text_targets(a - TEXT, m->text_control, 0, lanes, planes, &bits);

    for (unsigned i = 0; i < count; ++i) {
        uint8_t *p = m->text + planes[i];
        const uint16_t old = v2_read_be16(p);

        v2_write_be16(p, (uint16_t)((old & ~bits) | (value & bits)));
    }
}

static uint8_t t_read8(void *context, uint32_t a)
{
    toy_memory *m = context;
    const uint8_t value = t_value8(m, a);

    if (a == DEVICE) {
        ++m->device_reads;
    }
    if (a == FRAME) {
        ++m->frame_reads; /* time goes on between two reads of the real machine */
    }
    return value;
}

static uint16_t t_read16(void *context, uint32_t a)
{
    return (uint16_t)(t_read8(context, a) << 8 | t_read8(context, a + 1));
}

static void t_write8(void *context, uint32_t a, uint8_t v)
{
    toy_memory *m = context;

    if (a >= TEXT && a < TEXT + TEXT_SIZE) {
        t_text_write(m, a, (a & 1u) ? v : (uint16_t)(v << 8), (a & 1u) ? 0x00FF : 0xFF00);
        return;
    }
    if ((a & ~1u) == MAPPING) {
        m->text_control = (a & 1u) ? (uint16_t)((m->text_control & 0xFF00u) | v)
                                   : (uint16_t)((m->text_control & 0x00FFu) | (unsigned)v << 8);
        return;
    }
    if (a < RAM) {
        m->ram[a] = v;
    } else if (a >= VIDEO && a < VIDEO + VIDEO_SIZE) {
        m->video[a - VIDEO] = v;
    } else if (a >= STORED && a < STORED + 8) {
        m->stored[a - STORED] = v;
    } else if (a == DEVICE) {
        ++m->device_writes;
    }
}

static void t_write16(void *context, uint32_t a, uint16_t v)
{
    if (a >= TEXT && a < TEXT + TEXT_SIZE) {
        t_text_write(context, a, v, 0xFFFF);
        return;
    }
    t_write8(context, a, (uint8_t)(v >> 8));
    t_write8(context, a + 1, (uint8_t)v);
}

static size_t t_fetch(void *context, uint32_t a, uint8_t *out, size_t capacity)
{
    for (size_t i = 0; i < capacity; ++i) {
        out[i] = t_read8(context, a + (uint32_t)i);
    }
    return capacity;
}

static bool t_is_memory(void *context, uint32_t a, bool write)
{
    (void)context;
    return (a >= VIDEO && a < VIDEO + VIDEO_SIZE) || (!write && a >= TEXT && a < TEXT + TEXT_SIZE);
}

/* The machine and system services of the comparisons (v2_native_set_shadow). */
static uint16_t t_peek(void *context, uint32_t a, unsigned size)
{
    (void)context;
    return size == 1 ? t_value8(&g_mem, a)
                     : (uint16_t)(t_value8(&g_mem, a) << 8 | t_value8(&g_mem, a + 1));
}

static unsigned t_kind(void *context, uint32_t a)
{
    (void)context;
    if (a >= STORED && a < STORED + 8) {
        return V2_NATIVE_REGISTER_STORED;
    }
    if (a == STATUS) {
        return V2_NATIVE_REGISTER_SEPARATE;
    }
    return (a & ~1u) == MAPPING ? V2_NATIVE_REGISTER_MAPPING : V2_NATIVE_REGISTER;
}

/* The system's one call made in comparisons: TRAP #15 with D0.b = $81, D0 = $1234 + A1 back. */
static bool t_system_call(void *context, v2_m68k_cpu *cpu, uint32_t pc, v2_native_call *call)
{
    (void)context;
    if (pc != TRAP15_ENTRY || (cpu->d[0] & 0xFFu) != 0x81) {
        return false;
    }
    cpu->d[0] = 0x1234u + cpu->a[1];
    v2_m68k_return_from_exception(cpu);
    call->service = 0x181;
    call->inputs = V2R_A1;
    return true;
}

/* The frame interrupt's handler as the system has it, 0 for none. */
static uint32_t g_frame_handler;

static uint32_t t_frame_handler(void *context)
{
    (void)context;
    return g_frame_handler;
}

static bool t_hook(void *context, v2_m68k_cpu *cpu, uint32_t pc)
{
    (void)context;
    (void)pc;
    cpu->halted = true;
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * The toy module, written as the generated code is
 */

enum {
    TOY_STORE,
    TOY_VIDEO,
    TOY_DEVICE,
    TOY_TRAP,
    TOY_LOOP,
    TOY_REGISTERS,
    TOY_READBACK,
    TOY_MAPPING,
    TOY_TRAP0,
    TOY_TRAP0_AFTER,
    TOY_HANDLER,
    TOY_CALLER,
    TOY_CALLER_AFTER,
    TOY_IOCS,
    TOY_IOCS_AFTER,
    TOY_STATUS,
    TOY_FRAME,
    TOY_MASK,
    TOY_WAIT,
    TOY_TICK,
    TOY_TEXT,
    TOY_COUNT
};

static v2_native_rewrite *g_toy_rewrites[TOY_COUNT];
static const uint32_t g_toy_entries[TOY_COUNT] = {
    0x2000, 0x2100, 0x2200, 0x2300, 0x2400, 0x2500, 0x2600, 0x2700, 0x2800, 0x2802,
    0x2900, 0x2A00, 0x2A06, 0x2B00, 0x2B02, 0x2C00, 0x2D00, 0x2E00, 0x2F00, 0x2F80, 0x2FC0};
/* One per word of the module, filled by make_toy_entries(). */
static v2_native_entry g_toy_entry_table[SPAN / 2];

#define TOY_HOOK(index, self)                                                                      \
    do {                                                                                           \
        if (V2N_UNLIKELY(g_toy_rewrites[index] != NULL) &&                                         \
            v2_native_rewrite_hook(c, g_toy_rewrites[index], self, g_toy_entries[index])) {        \
            return;                                                                                \
        }                                                                                          \
    } while (0)

/* (A0) = D0, D1 = D0 + 1, A1 = $1234; a push and a pop below the frame. */
static void toy_store(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_STORE, toy_store);
    v2n_wr32(c, c->a[0], c->d[0]);
    c->d[1] = c->d[0] + 1u;
    c->a[1] = 0x1234;
    v2n_push32(c, 0xCAFEBABEu);
    (void)v2n_pop32(c);
    c->sr = (uint16_t)((c->sr & 0xFFE0u) | V2_SR_Z);
    c->cycles += 40;
    c->pc = v2n_pop32(c);
}

/* Video word $C00010 = D0.w, then D2.w = that word read back, plus one. */
static void toy_video(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_VIDEO, toy_video);
    v2n_wr16(c, VIDEO + 0x10, c->d[0]);
    c->d[2] = (c->d[2] & 0xFFFF0000u) | ((v2n_rd16(c, VIDEO + 0x10) + 1u) & 0xFFFFu);
    c->pc = v2n_pop32(c);
}

/* Reads a device register. */
static void toy_device(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_DEVICE, toy_device);
    c->d[0] = v2n_rd8(c, DEVICE);
    c->pc = v2n_pop32(c);
}

/* A system call (TRAP #15): the generated code takes the exception and returns. */
static void toy_trap(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_TRAP, toy_trap);
    v2n_wr8(c, 0x5000, 0x77);
    v2_m68k_exception(c, V2_VEC_TRAP + 15, 0x2302);
}

/* Never returns: counts cycles until it must stop. */
static void toy_loop(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_LOOP, toy_loop);
    for (;;) {
        c->cycles += 10;
        v2n_wr8(c, 0x5100, (uint8_t)c->cycles);
        if (V2N_STOP(c)) {
            c->pc = 0x2402;
            return;
        }
    }
}

/* A device write, a word to a register whose reads give it back, read back plus one into D2. */
static void toy_registers(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_REGISTERS, toy_registers);
    v2n_wr8(c, DEVICE, c->d[0]);
    v2n_wr16(c, STORED, c->d[1]);
    c->d[2] = (c->d[2] & 0xFFFF0000u) | ((v2n_rd16(c, STORED) + 1u) & 0xFFFFu);
    c->pc = v2n_pop32(c);
}

/* Reads back a register whose reads do not give back what was written. */
static void toy_readback(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_READBACK, toy_readback);
    v2n_wr8(c, DEVICE, 1);
    c->d[0] = v2n_rd8(c, DEVICE);
    c->pc = v2n_pop32(c);
}

/* Writes a register that changes how memory behaves. */
static void toy_mapping(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_MAPPING, toy_mapping);
    v2n_wr16(c, MAPPING, 0x100);
    c->pc = v2n_pop32(c);
}

/* TRAP #0 (to toy_handler, translated), then D1 = 7. */
static void toy_trap0(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_TRAP0, toy_trap0);
    c->cycles += 4;
    v2_m68k_exception(c, V2_VEC_TRAP + 0, 0x2802);
}

static void toy_trap0_after(v2_m68k_cpu *c)
{
    c->d[1] = 7;
    c->pc = v2n_pop32(c);
}

/* The TRAP #0 handler: D0.b to memory, a device write, RTE. */
static void toy_handler(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_HANDLER, toy_handler);
    v2n_wr8(c, 0x5200, c->d[0]);
    v2n_wr8(c, DEVICE, 0x42);
    v2_m68k_return_from_exception(c);
}

/* Calls toy_store, then D3 = D1 + 1. */
static void toy_caller_after(v2_m68k_cpu *c)
{
    c->d[3] = c->d[1] + 1u;
    c->pc = v2n_pop32(c);
}

static void toy_caller(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_CALLER, toy_caller);
    v2n_push32(c, 0x2A06);
    c->pc = 0x2000;
    toy_store(c);
    if (c->pc != 0x2A06) {
        return;
    }
    toy_caller_after(c);
}

/* IOCS call D4 with A1 = $10, then D2 = D0. */
static void toy_iocs(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_IOCS, toy_iocs);
    c->d[0] = c->d[4];
    c->a[1] = 0x10;
    v2_m68k_exception(c, V2_VEC_TRAP + 15, 0x2B02);
}

static void toy_iocs_after(v2_m68k_cpu *c)
{
    c->d[2] = c->d[0];
    c->pc = v2n_pop32(c);
}

/* Writes data where a status is read, then reads the status. */
static void toy_status(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_STATUS, toy_status);
    v2n_wr8(c, STATUS, 0x12);
    c->d[3] = v2n_rd8(c, STATUS);
    c->pc = v2n_pop32(c);
}

/* Waits for the display, then for the blank (FRAME bit 4); D6 = the last value read. */
static void toy_frame(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_FRAME, toy_frame);
    while (((c->d[6] = v2n_rd8(c, FRAME)) & 0x10u) == 0) {
        c->cycles += 20;
    }
    while (((c->d[6] = v2n_rd8(c, FRAME)) & 0x10u) != 0) {
        c->cycles += 20;
    }
    c->pc = v2n_pop32(c);
}

/* Raises the interrupt mask to 7 and returns with it (ORI #$700,SR then RTS). */
static void toy_mask(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_MASK, toy_mask);
    v2_m68k_set_sr(c, (uint16_t)(c->sr | 0x0700u));
    c->cycles += 20;
    c->pc = v2n_pop32(c);
}

enum { COUNT = 0x5300, AFTER_COUNT = 0x5302 }; /* the words of toy_wait and toy_tick */

/* Waits for the frame interrupt to bring the word COUNT to 3, then D0.w to AFTER_COUNT. */
static void toy_wait(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_WAIT, toy_wait);
    while (v2n_rd16(c, COUNT) != 3) {
        c->cycles += 24;
        if (V2N_STOP(c)) {
            c->pc = 0x2F00;
            return;
        }
    }
    v2n_wr16(c, AFTER_COUNT, c->d[0]);
    c->cycles += 16;
    c->pc = v2n_pop32(c);
}

/* The frame interrupt's handler: COUNT one up, RTE. */
static void toy_tick(v2_m68k_cpu *c)
{
    v2n_wr16(c, COUNT, (uint16_t)(v2n_rd16(c, COUNT) + 1u));
    c->cycles += 20;
    v2_m68k_return_from_exception(c);
}

/* MAPPING: planes 0 and 1 at once; D0.w to the text memory (+$10); MAPPING back to 0; D3 read from plane 1. */
static void toy_text(v2_m68k_cpu *c)
{
    TOY_HOOK(TOY_TEXT, toy_text);
    v2n_wr16(c, MAPPING, 0x130);
    v2n_wr16(c, TEXT + 0x10, c->d[0]);
    v2n_wr16(c, MAPPING, 0);
    c->d[3] = v2n_rd16(c, TEXT + TEXT_PLANE + 0x10);
    c->cycles += 40;
    c->pc = v2n_pop32(c);
}

static const v2_native_fn g_toy_functions[TOY_COUNT] = {
    toy_store,     toy_video,    toy_device,       toy_trap,  toy_loop,
    toy_registers, toy_readback, toy_mapping,      toy_trap0, toy_trap0_after,
    toy_handler,   toy_caller,   toy_caller_after, toy_iocs,  toy_iocs_after,
    toy_status,    toy_frame,    toy_mask,         toy_wait,  toy_tick,
    toy_text};

static const v2_native_module g_toy = {"TOY",
                                       0,
                                       0,
                                       false,
                                       0x2000,
                                       0,
                                       SPAN,
                                       0,
                                       SPAN,
                                       g_toy_entry_table,
                                       g_toy_functions,
                                       TOY_COUNT,
                                       TOY_COUNT,
                                       NULL,
                                       0x2000,
                                       g_toy_entries,
                                       g_toy_rewrites};

/* The memory pattern of reset_memory() at a. */
static uint8_t pattern(uint32_t a)
{
    return (uint8_t)(a * 13u + 5u);
}

/* Each word of the module belongs to the toy function entered at or before it. */
static void make_toy_entries(void)
{
    for (uint32_t i = 0; i < SPAN / 2; ++i) {
        const uint32_t pc = 0x2000 + 2 * i;
        unsigned f = 0;

        while (f + 1 < TOY_COUNT && g_toy_entries[f + 1] <= pc) {
            ++f;
        }
        g_toy_entry_table[i].function = (uint16_t)(f + 1);
        g_toy_entry_table[i].opcode = (uint16_t)(pattern(pc) << 8 | pattern(pc + 1));
    }
}

/* A relocatable program linked at $800000 (as VBOOT and SND_XDRV are in the listings). */
static uint32_t g_reloc_base;
static v2_native_rewrite *g_reloc_rewrites[1];
static const uint32_t g_reloc_entries[1] = {0x800000};
static void reloc_routine(v2_m68k_cpu *c);
static const v2_native_fn g_reloc_functions[1] = {reloc_routine};
static const v2_native_module g_reloc = {"RELOC",
                                         0,
                                         0,
                                         true,
                                         0,
                                         0,
                                         0x100,
                                         0,
                                         0x100,
                                         NULL,
                                         g_reloc_functions,
                                         1,
                                         1,
                                         &g_reloc_base,
                                         0x800000,
                                         g_reloc_entries,
                                         g_reloc_rewrites};

/* Writes D0.b at its variable, $800040 in the listing. */
static void reloc_routine(v2_m68k_cpu *c)
{
    if (V2N_UNLIKELY(g_reloc_rewrites[0] != NULL) &&
        v2_native_rewrite_hook(c, g_reloc_rewrites[0], reloc_routine, g_reloc_base)) {
        return;
    }
    v2n_wr8(c, g_reloc_base + 0x40u, c->d[0]);
    c->pc = v2n_pop32(c);
}

/* ---------------------------------------------------------------------------------------------
 * Rewrites
 */

static void rw_store(v2r_ctx *r)
{
    v2r_wr32(r, v2r_a(r, 0), v2r_d(r, 0));
    v2r_set_d(r, 1, v2r_d(r, 0) + 1u);
    v2r_set_a(r, 1, 0x1234);
    v2r_set_flags(r, V2R_Z);
}

/* Words stored in a stretch made in no time, inside another: free until the outer one ends. */
static void rw_untimed(v2r_ctx *r)
{
    v2r_wr16(r, 0x4000, 1);
    v2r_untimed_begin(r);
    v2r_wr16(r, 0x4002, 2);
    v2r_untimed_begin(r);
    v2r_wr16(r, 0x4004, 3);
    v2r_untimed_end(r);
    v2r_wr16(r, 0x4006, 4);
    v2r_untimed_end(r);
    v2r_wr16(r, 0x4008, 5);
}

static void rw_store_wrong_register(v2r_ctx *r)
{
    rw_store(r);
    v2r_set_d(r, 1, v2r_d(r, 0) + 2u);
}

static void rw_store_wrong_byte(v2r_ctx *r)
{
    rw_store(r);
    v2r_wr8(r, v2r_a(r, 0) + 3u, (uint8_t)(v2r_d(r, 0) ^ 1u));
}

static void rw_store_forgets(v2r_ctx *r)
{
    v2r_set_d(r, 1, v2r_d(r, 0) + 1u);
    v2r_set_a(r, 1, 0x1234);
}

static void rw_store_extra(v2r_ctx *r)
{
    rw_store(r);
    v2r_wr8(r, 0x6000, 0x55);
}

/* Leaves A1 alone: right only when A1 is declared scratch. */
static void rw_store_no_a1(v2r_ctx *r)
{
    v2r_wr32(r, v2r_a(r, 0), v2r_d(r, 0));
    v2r_set_d(r, 1, v2r_d(r, 0) + 1u);
}

/* The flags wrong: right only when the flags are not a result. */
static void rw_store_flags(v2r_ctx *r)
{
    rw_store(r);
    v2r_set_flags(r, V2R_N);
}

/* Reaches a device register. */
static void rw_store_device(v2r_ctx *r)
{
    rw_store(r);
    (void)v2r_rd8(r, DEVICE);
}

static void rw_video(v2r_ctx *r)
{
    v2r_wr16(r, VIDEO + 0x10, (uint16_t)v2r_d(r, 0));
    v2r_set_d16(r, 2, (uint16_t)(v2r_rd16(r, VIDEO + 0x10) + 1u));
}

static void rw_video_wrong(v2r_ctx *r)
{
    rw_video(r);
    v2r_wr16(r, VIDEO + 0x20, 0xBEEF);
}

static void rw_nothing(v2r_ctx *r)
{
    (void)r;
}

static void rw_device(v2r_ctx *r)
{
    v2r_set_d(r, 0, v2r_rd8(r, DEVICE));
}

static void rw_registers(v2r_ctx *r)
{
    v2r_wr8(r, DEVICE, (uint8_t)v2r_d(r, 0));
    v2r_wr16(r, STORED, (uint16_t)v2r_d(r, 1));
    v2r_set_d16(r, 2, (uint16_t)(v2r_rd16(r, STORED) + 1u));
}

static void rw_registers_swapped(v2r_ctx *r)
{
    v2r_wr16(r, STORED, (uint16_t)v2r_d(r, 1));
    v2r_wr8(r, DEVICE, (uint8_t)v2r_d(r, 0));
    v2r_set_d16(r, 2, (uint16_t)(v2r_rd16(r, STORED) + 1u));
}

static void rw_registers_value(v2r_ctx *r)
{
    v2r_wr8(r, DEVICE, (uint8_t)(v2r_d(r, 0) ^ 1u));
    v2r_wr16(r, STORED, (uint16_t)v2r_d(r, 1));
    v2r_set_d16(r, 2, (uint16_t)(v2r_rd16(r, STORED) + 1u));
}

static void rw_registers_missing(v2r_ctx *r)
{
    v2r_wr16(r, STORED, (uint16_t)v2r_d(r, 1));
    v2r_set_d16(r, 2, (uint16_t)(v2r_rd16(r, STORED) + 1u));
}

static void rw_status(v2r_ctx *r)
{
    v2r_wr8(r, STATUS, 0x12);
    v2r_set_d(r, 3, v2r_rd8(r, STATUS));
}

static void rw_trap0(v2r_ctx *r)
{
    v2r_trap(r, 0);
    v2r_set_d(r, 1, 7);
}

/* What the handler does to memory, but not its device write. */
static void rw_trap0_inline(v2r_ctx *r)
{
    v2r_wr8(r, 0x5200, (uint8_t)v2r_d(r, 0));
    v2r_set_d(r, 1, 7);
}

static void rw_caller(v2r_ctx *r)
{
    v2r_call(r, 0x2000);
    v2r_set_d(r, 3, v2r_d(r, 1) + 1u);
}

static void rw_iocs(v2r_ctx *r)
{
    v2r_set_a(r, 1, 0x10);
    v2r_iocs(r, v2r_d(r, 4));
    v2r_set_d(r, 2, v2r_d(r, 0));
}

static void rw_iocs_other_a1(v2r_ctx *r)
{
    v2r_set_a(r, 1, 0x20);
    v2r_iocs(r, v2r_d(r, 4));
    v2r_set_a(r, 1, 0x10);
    v2r_set_d(r, 0, 0x1244);
    v2r_set_d(r, 2, 0x1244);
}

static void rw_frame(v2r_ctx *r)
{
    while (((v2r_rd8(r, FRAME)) & 0x10u) == 0) {
    }
    while (((v2r_rd8(r, FRAME)) & 0x10u) != 0) {
    }
    v2r_set_d(r, 6, 0x40);
}

/* Waits for the blank only: one read where the routine makes three. */
static void rw_frame_blank_only(v2r_ctx *r)
{
    while (((v2r_rd8(r, FRAME)) & 0x10u) != 0) {
    }
    v2r_set_d(r, 6, 0x40);
}

static void rw_frame_no_wait(v2r_ctx *r)
{
    v2r_set_d(r, 6, 0x40);
}

/* The TRAP #0 handler: the runtime returns from the exception after it. */
static void rw_handler(v2r_ctx *r)
{
    v2r_wr8(r, 0x5200, (uint8_t)v2r_d(r, 0));
    v2r_wr8(r, DEVICE, 0x42);
}

static void rw_handler_forgets(v2r_ctx *r)
{
    v2r_wr8(r, 0x5200, (uint8_t)v2r_d(r, 0));
}

/* Raises the mask on the way: the return from the exception takes SR back from the frame. */
static void rw_handler_masks(v2r_ctx *r)
{
    v2r_set_sr(r, (uint16_t)(v2r_sr(r) | 0x0700u));
    rw_handler(r);
}

static void rw_mask(v2r_ctx *r)
{
    v2r_set_sr(r, (uint16_t)(v2r_sr(r) | 0x0700u));
}

/* As rw_store, but it would wait for an interrupt first. */
static void rw_waits(v2r_ctx *r)
{
    v2r_wait_for_interrupt(r);
    rw_store(r);
}

static void rw_wait(v2r_ctx *r)
{
    while (v2r_rd16(r, COUNT) != 3) {
        v2r_wait_for_frame_interrupt(r);
    }
    v2r_wr16(r, AFTER_COUNT, (uint16_t)v2r_d(r, 0));
}

/* Waits for one frame interrupt more than the routine. */
static void rw_wait_longer(v2r_ctx *r)
{
    while (v2r_rd16(r, COUNT) != 4) {
        v2r_wait_for_frame_interrupt(r);
    }
    v2r_wr16(r, AFTER_COUNT, (uint16_t)v2r_d(r, 0));
}

/* Says it waits for an interrupt, not for the frame interrupt. */
static void rw_wait_any(v2r_ctx *r)
{
    while (v2r_rd16(r, COUNT) != 3) {
        v2r_wait_for_interrupt(r);
    }
    v2r_wr16(r, AFTER_COUNT, (uint16_t)v2r_d(r, 0));
}

static void rw_text(v2r_ctx *r)
{
    v2r_wr16(r, MAPPING, 0x130);
    v2r_wr16(r, TEXT + 0x10, (uint16_t)v2r_d(r, 0));
    v2r_wr16(r, MAPPING, 0);
    v2r_set_d(r, 3, v2r_rd16(r, TEXT + TEXT_PLANE + 0x10));
}

/* Plane 0 alone: plane 1 keeps its word, D3 reads it. */
static void rw_text_one_plane(v2r_ctx *r)
{
    v2r_wr16(r, MAPPING, 0x110);
    v2r_wr16(r, TEXT + 0x10, (uint16_t)v2r_d(r, 0));
    v2r_wr16(r, MAPPING, 0);
    v2r_set_d(r, 3, v2r_rd16(r, TEXT + TEXT_PLANE + 0x10));
}

static uint32_t g_relocated[2];

static void rw_reloc(v2r_ctx *r)
{
    g_relocated[0] = v2r_address(r, 0x800040);
    g_relocated[1] = v2r_address(r, 0xE70000);
    v2r_wr8(r, g_relocated[0], (uint8_t)v2r_d(r, 0));
}

/* ---------------------------------------------------------------------------------------------
 * Cases
 */

typedef struct outcome {
    uint64_t identical;
    uint64_t differed;
    uint64_t skipped;
    v2_m68k_cpu cpu; /* after the call */
    toy_memory memory;
} outcome;

static void init_cpu(v2_m68k_cpu *cpu)
{
    v2_m68k_bus bus;

    memset(&bus, 0, sizeof bus);
    bus.context = &g_mem;
    bus.read8 = t_read8;
    bus.read16 = t_read16;
    bus.write8 = t_write8;
    bus.write16 = t_write16;
    bus.fetch = t_fetch;
    v2_m68k_init(cpu, &bus);
    cpu->fast_ram = g_mem.ram;
    cpu->fast_read_size = RAM;
    cpu->fast_write_size = RAM;
}

static void reset_memory(void)
{
    memset(&g_mem, 0, sizeof g_mem);
    for (uint32_t a = 0; a < RAM; ++a) {
        g_mem.ram[a] = pattern(a);
    }
    for (uint32_t a = 0; a < VIDEO_SIZE; ++a) {
        g_mem.video[a] = (uint8_t)(a ^ 0x5Au);
    }
    for (uint32_t a = 0; a < 8; ++a) {
        g_mem.stored[a] = (uint8_t)(0x80u + a);
    }
    /* The stack below the return address: what the comparisons must not disturb either. */
    v2_write_be32(g_mem.ram + STACK, RETURN);
    /* TRAP #0 to the toy handler, TRAP #15 to the system software. */
    v2_write_be32(g_mem.ram + 4 * (V2_VEC_TRAP + 0), 0x2900);
    v2_write_be32(g_mem.ram + 4 * (V2_VEC_TRAP + 15), TRAP15_ENTRY);
}

/* With the services of v2_native_set_shadow (else the memory map only), and D4 for the call. */
static bool g_full_shadow;
/* With the text memory described to the comparisons (its writes follow MAPPING). */
static bool g_text_shadow;
static uint32_t g_d4;
/* The status register of the call; entered as an exception, with this SR in the frame. */
static uint16_t g_sr = V2_SR_S | 0x0700;
static bool g_exception;
static uint16_t g_stacked_sr;
enum { USER_STACK = 0x6000 };
/* Where the call stops (for code that waits for ever, there being no interrupt). */
static uint64_t g_stop_cycle = UINT64_MAX;

/* Calls a toy routine as generated code calls it, with routine (if any) attached to it. */
static void call(const v2_native_module *module, v2_native_fn f, uint32_t entry,
                 const v2r_routine *routine, outcome *out)
{
    const v2_native_module *modules[1] = {module};
    v2_m68k_cpu cpu;
    v2_native *n;

    reset_memory();
    init_cpu(&cpu);
    n = v2_native_create(&cpu, modules, 1);
    CHECK(n != NULL);
    if (n == NULL) {
        return;
    }
    if (module->entries != NULL) {
        v2_native_program_loaded(n, module->name, module->text, module->text_size, 0);
    }
    if (g_full_shadow) {
        v2_native_shadow shadow;

        memset(&shadow, 0, sizeof shadow);
        shadow.is_memory = t_is_memory;
        shadow.read_register = t_peek;
        shadow.register_kind = t_kind;
        shadow.system_call = t_system_call;
        shadow.frame_register = FRAME;
        shadow.frame_bits = 0x10;
        shadow.frame_handler = t_frame_handler;
        if (g_text_shadow) {
            shadow.text_memory = g_mem.text;
            shadow.text_base = TEXT;
            shadow.text_size = TEXT_SIZE;
            shadow.text_control = MAPPING;
            shadow.text_mask = TEXT_MASK;
            shadow.text_targets = t_text_targets;
        }
        v2_native_set_shadow(n, &shadow);
        cpu.hook = t_hook;
        cpu.hook_start = SYSTEM;
        cpu.hook_end = SYSTEM + 0x400;
    } else {
        v2_native_set_memory_map(n, t_is_memory, NULL);
    }
    if (routine != NULL) {
        CHECK(v2_native_attach_rewrites(n, routine, 1) == 1);
    }
    cpu.sr = g_sr;
    cpu.a[7] = STACK;
    if (g_exception) {
        /* The frame of an exception: SR, then the PC (RETURN, already there). */
        v2_write_be16(g_mem.ram + STACK - 2, g_stacked_sr);
        cpu.a[7] = STACK - 2;
        cpu.usp = USER_STACK;
    }
    cpu.a[0] = 0x4000;
    cpu.d[0] = 0x11223344u;
    cpu.d[1] = 0x0000BEEFu;
    cpu.d[2] = 0xAAAA0000u;
    cpu.d[4] = g_d4;
    cpu.cycles = 1000;
    cpu.stop_cycle = g_stop_cycle;
    v2_write_be16(g_mem.ram + COUNT, 1); /* toy_wait has two frame interrupts to wait for */
    cpu.pc = entry;
    f(&cpu);
    v2_native_rewrite_counts(n, &out->identical, &out->differed, &out->skipped);
    out->cpu = cpu;
    out->memory = g_mem;
    v2_native_destroy(n);
    v2_m68k_free(&cpu);
}

static bool same_machine(const outcome *a, const outcome *b)
{
    return memcmp(a->cpu.d, b->cpu.d, sizeof a->cpu.d) == 0 &&
           memcmp(a->cpu.a, b->cpu.a, sizeof a->cpu.a) == 0 && a->cpu.pc == b->cpu.pc &&
           a->cpu.sr == b->cpu.sr && a->cpu.cycles == b->cpu.cycles &&
           memcmp(a->memory.ram, b->memory.ram, sizeof a->memory.ram) == 0 &&
           memcmp(a->memory.video, b->memory.video, sizeof a->memory.video) == 0 &&
           memcmp(a->memory.text, b->memory.text, sizeof a->memory.text) == 0 &&
           a->memory.text_control == b->memory.text_control &&
           memcmp(a->memory.stored, b->memory.stored, sizeof a->memory.stored) == 0 &&
           a->memory.device_reads == b->memory.device_reads &&
           a->memory.device_writes == b->memory.device_writes &&
           a->memory.frame_reads == b->memory.frame_reads;
}

#define ROUTINE(entry, run, scratch, flags)                                                        \
    {"TOY", entry, run, #run, NULL, scratch, flags, 0, false, false}

static void expect(v2_native_fn f, uint32_t entry, const v2r_routine *routine, unsigned identical,
                   unsigned differed, unsigned skipped)
{
    outcome alone;
    outcome compared;

    call(&g_toy, f, entry, NULL, &alone);
    call(&g_toy, f, entry, routine, &compared);
    CHECK(compared.identical == identical);
    CHECK(compared.differed == differed);
    CHECK(compared.skipped == skipped);
    /* Whatever the comparison found, nothing of it remains. */
    CHECK(same_machine(&alone, &compared));
}

static void test_store(void)
{
    const v2r_routine right = ROUTINE(0x2000, rw_store, 0, true);
    const v2r_routine wrong_register = ROUTINE(0x2000, rw_store_wrong_register, 0, false);
    const v2r_routine wrong_byte = ROUTINE(0x2000, rw_store_wrong_byte, 0, false);
    const v2r_routine forgets = ROUTINE(0x2000, rw_store_forgets, 0, false);
    const v2r_routine extra = ROUTINE(0x2000, rw_store_extra, 0, false);
    const v2r_routine no_a1 = ROUTINE(0x2000, rw_store_no_a1, 0, false);
    const v2r_routine no_a1_scratch = ROUTINE(0x2000, rw_store_no_a1, V2R_A1, false);
    const v2r_routine flags = ROUTINE(0x2000, rw_store_flags, 0, false);
    const v2r_routine flags_result = ROUTINE(0x2000, rw_store_flags, 0, true);
    const v2r_routine device = ROUTINE(0x2000, rw_store_device, 0, false);
    outcome alone;

    /* The routine itself, with no rewrite: what every comparison must leave. */
    call(&g_toy, toy_store, 0x2000, NULL, &alone);
    CHECK(v2_read_be32(alone.memory.ram + 0x4000) == 0x11223344u);
    CHECK(alone.cpu.d[1] == 0x11223345u && alone.cpu.a[1] == 0x1234);
    CHECK(alone.cpu.pc == RETURN && alone.cpu.a[7] == STACK + 4 && alone.cpu.cycles == 1072);

    expect(toy_store, 0x2000, &right, 1, 0, 0); /* the push below the frame is not compared */
    expect(toy_store, 0x2000, &wrong_register, 0, 1, 0);
    expect(toy_store, 0x2000, &wrong_byte, 0, 1, 0);
    expect(toy_store, 0x2000, &forgets, 0, 1, 0);
    expect(toy_store, 0x2000, &extra, 0, 1, 0);
    expect(toy_store, 0x2000, &no_a1, 0, 1, 0);
    expect(toy_store, 0x2000, &no_a1_scratch, 1, 0, 0);
    expect(toy_store, 0x2000, &flags, 1, 0, 0);
    expect(toy_store, 0x2000, &flags_result, 0, 1, 0);
    expect(toy_store, 0x2000, &device, 0, 0, 1);
}

static void test_video_memory(void)
{
    const v2r_routine right = ROUTINE(0x2100, rw_video, 0, false);
    const v2r_routine wrong = ROUTINE(0x2100, rw_video_wrong, 0, false);
    outcome alone;

    call(&g_toy, toy_video, 0x2100, NULL, &alone);
    CHECK(alone.memory.video[0x10] == 0x33 && alone.memory.video[0x11] == 0x44);
    CHECK(alone.cpu.d[2] == 0xAAAA3345u);
    /* Written through the real bus in the comparisons, then put back. */
    expect(toy_video, 0x2100, &right, 1, 0, 0);
    expect(toy_video, 0x2100, &wrong, 0, 1, 0);
}

static void test_skipped(void)
{
    const v2r_routine nothing_device = ROUTINE(0x2200, rw_nothing, 0, false);
    const v2r_routine nothing_trap = ROUTINE(0x2300, rw_nothing, 0, false);
    v2r_routine nothing_loop = ROUTINE(0x2400, rw_nothing, 0, false);
    outcome compared;

    /* A device register read by the translated routine: skipped, read once (for real). */
    expect(toy_device, 0x2200, &nothing_device, 0, 0, 1);
    call(&g_toy, toy_device, 0x2200, &nothing_device, &compared);
    CHECK(compared.memory.device_reads == 1);
    /* A system call: skipped, the frame and the write undone. */
    expect(toy_trap, 0x2300, &nothing_trap, 0, 0, 1);
    /* Over its budget. */
    nothing_loop.budget = 5000;
    {
        const v2_native_module *modules[1] = {&g_toy};
        v2_m68k_cpu cpu;
        v2_native *n;
        uint64_t identical;
        uint64_t differed;
        uint64_t skipped;

        reset_memory();
        init_cpu(&cpu);
        n = v2_native_create(&cpu, modules, 1);
        v2_native_set_memory_map(n, t_is_memory, NULL);
        CHECK(v2_native_attach_rewrites(n, &nothing_loop, 1) == 1);
        cpu.sr = V2_SR_S | 0x0700;
        cpu.a[7] = STACK;
        cpu.cycles = 1000;
        cpu.stop_cycle = 30000;
        cpu.pc = 0x2400;
        toy_loop(&cpu);
        v2_native_rewrite_counts(n, &identical, &differed, &skipped);
        CHECK(identical == 0 && differed == 0 && skipped == 1);
        CHECK(cpu.cycles >= 30000 && cpu.cycles < 30010); /* then the real run, to its own stop */
        v2_native_destroy(n);
        v2_m68k_free(&cpu);
    }
}

/* Device registers: reads without side effect, writes noted (not made) and compared in order. */
static void test_registers(void)
{
    const v2r_routine device = ROUTINE(0x2200, rw_device, 0, false);
    const v2r_routine right = ROUTINE(0x2500, rw_registers, 0, false);
    const v2r_routine swapped = ROUTINE(0x2500, rw_registers_swapped, 0, false);
    const v2r_routine value = ROUTINE(0x2500, rw_registers_value, 0, false);
    const v2r_routine missing = ROUTINE(0x2500, rw_registers_missing, 0, false);
    const v2r_routine nothing_readback = ROUTINE(0x2600, rw_nothing, 0, false);
    const v2r_routine nothing_mapping = ROUTINE(0x2700, rw_nothing, 0, false);
    const v2r_routine status = ROUTINE(0x2C00, rw_status, 0, false);
    outcome alone;
    outcome compared;

    g_full_shadow = true;
    /* The register read compared: the device sees the real run's read only. */
    expect(toy_device, 0x2200, &device, 1, 0, 0);
    call(&g_toy, toy_device, 0x2200, &device, &compared);
    CHECK(compared.memory.device_reads == 1 && compared.cpu.d[0] == 0xFF);

    call(&g_toy, toy_registers, 0x2500, NULL, &alone);
    CHECK(alone.memory.device_writes == 1 && alone.memory.stored[0] == 0xBE &&
          alone.memory.stored[1] == 0xEF && alone.cpu.d[2] == 0xAAAABEF0u);
    /* The word read back is the one written (not made) in each run. */
    expect(toy_registers, 0x2500, &right, 1, 0, 0);
    call(&g_toy, toy_registers, 0x2500, &right, &compared);
    CHECK(compared.memory.device_writes == 1 && compared.cpu.d[2] == 0xAAAABEF0u);
    expect(toy_registers, 0x2500, &swapped, 0, 1, 0);
    expect(toy_registers, 0x2500, &value, 0, 1, 0);
    expect(toy_registers, 0x2500, &missing, 0, 1, 0);
    /* Read back where reads do not give the write back, or a register that maps memory. */
    expect(toy_readback, 0x2600, &nothing_readback, 0, 0, 1);
    expect(toy_mapping, 0x2700, &nothing_mapping, 0, 0, 1);
    /* Where reads reach a status, a read after a write reads the status as it is. */
    expect(toy_status, 0x2C00, &status, 1, 0, 0);
    call(&g_toy, toy_status, 0x2C00, &status, &compared);
    CHECK(compared.cpu.d[3] == 0xFF);
    g_full_shadow = false;
}

/* TRAP into translated code, translated code called from a rewrite, system calls. */
static void test_calls(void)
{
    const v2r_routine trap0 = ROUTINE(0x2800, rw_trap0, 0, false);
    const v2r_routine trap0_inline = ROUTINE(0x2800, rw_trap0_inline, 0, false);
    const v2r_routine caller = ROUTINE(0x2A00, rw_caller, 0, false);
    const v2r_routine caller_inline = ROUTINE(0x2A00, rw_store, 0, false);
    const v2r_routine iocs = ROUTINE(0x2B00, rw_iocs, 0, false);
    const v2r_routine iocs_other_a1 = ROUTINE(0x2B00, rw_iocs_other_a1, 0, false);
    const v2r_routine nothing_iocs = ROUTINE(0x2B00, rw_nothing, 0, false);
    outcome compared;

    g_full_shadow = true;
    /* The handler's memory write and device write are the rewrite's when it traps too. */
    expect(toy_trap0, 0x2800, &trap0, 1, 0, 0);
    expect(toy_trap0, 0x2800, &trap0_inline, 0, 1, 0);
    /* toy_store run from the rewrite: its pushes are not compared, its results are. */
    expect(toy_caller, 0x2A00, &caller, 1, 0, 0);
    expect(toy_caller, 0x2A00, &caller_inline, 0, 1, 0);
    /* A system call the system completes without effect, compared with its input A1. */
    g_d4 = 0x81;
    expect(toy_iocs, 0x2B00, &iocs, 1, 0, 0);
    call(&g_toy, toy_iocs, 0x2B00, &iocs, &compared);
    CHECK(compared.identical == 1);
    expect(toy_iocs, 0x2B00, &iocs_other_a1, 0, 1, 0);
    /* One it cannot complete so. */
    g_d4 = 0x46;
    expect(toy_iocs, 0x2B00, &nothing_iocs, 0, 0, 1);
    g_d4 = 0;
    g_full_shadow = false;
}

/* Waits for the frame: they end in the comparisons, each read of the register compared. */
static void test_frame_wait(void)
{
    const v2r_routine right = ROUTINE(0x2D00, rw_frame, 0, false);
    const v2r_routine blank_only = ROUTINE(0x2D00, rw_frame_blank_only, 0, false);
    const v2r_routine no_wait = ROUTINE(0x2D00, rw_frame_no_wait, 0, false);
    outcome alone;
    outcome compared;

    call(&g_toy, toy_frame, 0x2D00, NULL, &alone);
    CHECK(alone.memory.frame_reads == 3 && alone.cpu.d[6] == 0x40);
    g_full_shadow = true;
    expect(toy_frame, 0x2D00, &right, 1, 0, 0);
    call(&g_toy, toy_frame, 0x2D00, &right, &compared);
    CHECK(compared.memory.frame_reads == 3 && compared.cpu.d[6] == 0x40);
    expect(toy_frame, 0x2D00, &blank_only, 0, 1, 0);
    expect(toy_frame, 0x2D00, &no_wait, 0, 1, 0);
    g_full_shadow = false;
    /* Without the frame register: a device register, nothing to compare. */
    expect(toy_frame, 0x2D00, &right, 0, 0, 1);
}

#define HANDLER(entry, run) {"TOY", entry, run, #run, NULL, 0, false, 0, true, false}

/*
 * Exception handlers, left by RTE; the status register a routine leaves; a
 * rewrite that would wait for an interrupt.
 */
static void test_handlers(void)
{
    const v2r_routine right = HANDLER(0x2900, rw_handler);
    const v2r_routine forgets = HANDLER(0x2900, rw_handler_forgets);
    const v2r_routine masks = HANDLER(0x2900, rw_handler_masks);
    const v2r_routine as_subroutine = ROUTINE(0x2900, rw_handler, 0, false);
    const v2r_routine mask = ROUTINE(0x2E00, rw_mask, 0, false);
    const v2r_routine no_mask = ROUTINE(0x2E00, rw_nothing, 0, false);
    const v2r_routine waits = ROUTINE(0x2000, rw_waits, 0, false);
    outcome alone;
    outcome compared;

    g_full_shadow = true;
    g_exception = true;
    g_stacked_sr = V2_SR_S | 0x0300u | V2_SR_Z;
    call(&g_toy, toy_handler, 0x2900, NULL, &alone);
    CHECK(alone.cpu.pc == RETURN && alone.cpu.a[7] == STACK + 4 && alone.cpu.sr == g_stacked_sr &&
          alone.memory.ram[0x5200] == 0x44 && alone.memory.device_writes == 1);
    expect(toy_handler, 0x2900, &right, 1, 0, 0);
    expect(toy_handler, 0x2900, &forgets, 0, 1, 0);
    expect(toy_handler, 0x2900, &masks, 1, 0, 0);
    /* Taken for a subroutine, it does not return as called. */
    expect(toy_handler, 0x2900, &as_subroutine, 0, 0, 1);
    /* An interrupt of code in user mode: back to the user stack. */
    g_stacked_sr = 0x0000;
    call(&g_toy, toy_handler, 0x2900, &right, &compared);
    CHECK(compared.identical == 1 && compared.cpu.a[7] == USER_STACK &&
          compared.cpu.ssp == STACK + 4 && compared.cpu.sr == 0);
    g_exception = false;

    /* A subroutine that leaves the interrupt mask raised. */
    g_sr = V2_SR_S;
    call(&g_toy, toy_mask, 0x2E00, NULL, &alone);
    CHECK(alone.cpu.sr == (V2_SR_S | 0x0700u));
    expect(toy_mask, 0x2E00, &mask, 1, 0, 0);
    expect(toy_mask, 0x2E00, &no_mask, 0, 1, 0);
    g_sr = V2_SR_S | 0x0700;

    expect(toy_store, 0x2000, &waits, 0, 0, 1);
    g_full_shadow = false;
}

/*
 * A wait for the frame interrupt (a word its handler counts up): the
 * handler run in the comparisons each time the translated routine waits
 * doing nothing, and each time the rewrite says it waits for it. The real
 * run gets no interrupt and waits up to its stop.
 */
/* Writes to the text memory through several planes at once, MAPPING written in the run. */
static void test_text_memory(void)
{
    const v2r_routine right = ROUTINE(0x2FC0, rw_text, 0, false);
    const v2r_routine wrong = ROUTINE(0x2FC0, rw_text_one_plane, 0, false);
    outcome alone;

    g_full_shadow = true;
    g_text_shadow = true;
    call(&g_toy, toy_text, 0x2FC0, NULL, &alone);
    CHECK(v2_read_be16(alone.memory.text + 0x10) == 0x3344);
    CHECK(v2_read_be16(alone.memory.text + TEXT_PLANE + 0x10) == 0x3344);
    CHECK(v2_read_be16(alone.memory.text + 2 * TEXT_PLANE + 0x10) == 0);
    CHECK(alone.cpu.d[3] == 0x3344 && alone.memory.text_control == 0);
    expect(toy_text, 0x2FC0, &right, 1, 0, 0);
    expect(toy_text, 0x2FC0, &wrong, 0, 1, 0);
    /* Without the text memory described, MAPPING changes how memory behaves: skipped. */
    g_text_shadow = false;
    expect(toy_text, 0x2FC0, &right, 0, 0, 1);
    g_full_shadow = false;
}

static void test_frame_interrupt(void)
{
    v2r_routine right = ROUTINE(0x2F00, rw_wait, 0, false);
    const v2r_routine longer = ROUTINE(0x2F00, rw_wait_longer, 0, false);
    const v2r_routine any = ROUTINE(0x2F00, rw_wait_any, 0, false);
    outcome alone;

    g_full_shadow = true;
    g_stop_cycle = 60000;
    g_sr = V2_SR_S;
    call(&g_toy, toy_wait, 0x2F00, NULL, &alone);
    CHECK(alone.cpu.pc == 0x2F00 && alone.cpu.cycles >= 60000 &&
          v2_read_be16(alone.memory.ram + COUNT) == 1);
    g_frame_handler = 0x2F80;
    expect(toy_wait, 0x2F00, &right, 1, 0, 0);
    expect(toy_wait, 0x2F00, &longer, 0, 1, 0);
    expect(toy_wait, 0x2F00, &any, 0, 0, 1);
    /* The interrupt held back by the mask, or no handler: the routine waits up to its budget. */
    right.budget = 50000;
    g_sr = V2_SR_S | 0x0600;
    expect(toy_wait, 0x2F00, &right, 0, 0, 1);
    g_sr = V2_SR_S;
    g_frame_handler = 0;
    expect(toy_wait, 0x2F00, &right, 0, 0, 1);
    g_sr = V2_SR_S | 0x0700;
    g_stop_cycle = UINT64_MAX;
    g_full_shadow = false;
}

/* No routine at the entry, or one already rewritten: not attached; detached at the end. */
static void test_attachment(void)
{
    const v2_native_module *modules[1] = {&g_toy};
    const v2r_routine routines[3] = {ROUTINE(0x2000, rw_store, 0, false),
                                     ROUTINE(0x2002, rw_store, 0, false),
                                     ROUTINE(0x2000, rw_store, 0, false)};
    const v2r_routine other = {"OTHER", 0x2000, rw_store, "other", NULL, 0, false, 0, false, false};
    v2_m68k_cpu cpu;
    v2_native *n;

    reset_memory();
    init_cpu(&cpu);
    n = v2_native_create(&cpu, modules, 1);
    CHECK(v2_native_attach_rewrites(n, routines, 3) == 1);
    CHECK(g_toy_rewrites[TOY_STORE] != NULL);
    CHECK(v2_native_attach_rewrites(n, &other, 1) == 0); /* once per runtime */
    v2_native_destroy(n);
    CHECK(g_toy_rewrites[TOY_STORE] == NULL);
    /* Not with the comparison with the interpreter. */
    n = v2_native_create(&cpu, modules, 1);
    v2_native_set_check(n, true);
    CHECK(v2_native_attach_rewrites(n, routines, 1) == 0);
    v2_native_destroy(n);
    v2_m68k_free(&cpu);
}

static void test_relocation(void)
{
    const v2r_routine routine = {"RELOC", 0x800000, rw_reloc, "reloc", NULL, 0, false, 0, false,
                                 false};
    outcome compared;

    g_reloc_base = 0x5000;
    call(&g_reloc, reloc_routine, g_reloc_base, &routine, &compared);
    CHECK(compared.identical == 1 && compared.differed == 0);
    CHECK(g_relocated[0] == 0x5040 && g_relocated[1] == 0xE70000);
    CHECK(compared.memory.ram[0x5040] == 0x44);
}

/* ---------------------------------------------------------------------------------------------
 * Running in place of the translated code
 */

enum {
    DONE = SYSTEM + 0x300, /* the return address of the runs: the system's hook stops the CPU */
    FILLED = 0x9000,       /* rw_fill's words */
    FILL_WORDS = 2000,
    DELAYED = 0x5400,
    LINE_F_ENTRY = SYSTEM + 0x200 + 2 * V2_VEC_LINE_F, /* where the DOS calls go */
    DOS_READ_AT = 0x5600, /* a DOS call of the game ($FF3F), then one that ends it ($FF00) */
    DOS_EXIT_AT = 0x5602
};

static v2_m68k_cpu *g_run_cpu;
static v2_native *g_run_native;
static unsigned g_watched;
static uint32_t g_dos_at;    /* where the last DOS call's instruction was found */
static bool g_dos_ended;     /* the program ended by a DOS call */

/*
 * A DOS call as the system software serves it: its instruction where the
 * return address stands for it (v2_native_return_site), its arguments at
 * the user stack or above the frame. $FF3F: D0 = the long + the word that
 * follows it, back after the instruction; $FF00: the program ends (the CPU
 * stops).
 */
static void t_dos(v2_m68k_cpu *cpu)
{
    const uint32_t frame = cpu->a[7];
    uint16_t sr;
    uint32_t pc;
    uint32_t args;
    uint32_t at;
    uint16_t opcode;

    if (frame + 6u > RAM) {
        cpu->halted = true;
        return;
    }
    sr = v2_read_be16(g_mem.ram + frame);
    pc = v2_read_be32(g_mem.ram + frame + 2);
    args = (sr & V2_SR_S) ? frame + 6 : cpu->usp;
    at = v2_native_return_site(g_run_native, pc + 2) - 2;
    if (args + 6u > RAM || at + 2u > RAM) {
        cpu->halted = true;
        return;
    }
    opcode = v2_read_be16(g_mem.ram + at);
    g_dos_at = at;
    if (opcode == 0xFF00) {
        g_dos_ended = true;
        cpu->halted = true;
        return;
    }
    cpu->d[0] = v2_read_be32(g_mem.ram + args) + v2_read_be16(g_mem.ram + args + 4);
    v2_write_be32(g_mem.ram + frame + 2, pc + 2);
    v2_m68k_return_from_exception(cpu);
}

/*
 * The system's hook of the runs: TRAP #15 completed (D0 = $1234 + A1), a DOS
 * call served (t_dos), DONE stops the CPU.
 */
static bool t_run_hook(void *context, v2_m68k_cpu *cpu, uint32_t pc)
{
    (void)context;
    if (pc == TRAP15_ENTRY) {
        cpu->d[0] = 0x1234u + cpu->a[1];
        v2_m68k_return_from_exception(cpu);
        return true;
    }
    if (pc == LINE_F_ENTRY) {
        t_dos(cpu);
        return true;
    }
    cpu->halted = true;
    return true;
}

/* The interrupt taken: its request cleared, the autovector used. */
static int t_acknowledge(void *context, unsigned level)
{
    (void)context;
    (void)level;
    v2_m68k_set_irq(g_run_cpu, 0);
    return V2_M68K_AUTOVECTOR;
}

static void t_watcher(void *context, v2_m68k_cpu *cpu, uint32_t pc)
{
    (void)context;
    (void)cpu;
    if (pc == 0x2000) {
        ++g_watched;
    }
}

/* A long rewrite: FILL_WORDS words written, then D5 = COUNT as it is then. */
static void rw_fill(v2r_ctx *r)
{
    for (uint32_t i = 0; i < FILL_WORDS; ++i) {
        v2r_wr16(r, FILLED + 2u * i, (uint16_t)i);
    }
    v2r_set_d(r, 5, v2r_rd16(r, COUNT));
}

static void rw_delay(v2r_ctx *r)
{
    v2r_delay(r, 50000);
    v2r_wr16(r, DELAYED, (uint16_t)v2r_d(r, 0));
}

static void rw_watching(v2r_ctx *r)
{
    v2r_watch(r, 0x2000);
    v2r_watch(r, 0x2002);
}

/* A DOS call with a word and a long pushed, its result in D3. */
static void rw_dos(v2r_ctx *r)
{
    v2r_push16(r, 7);
    v2r_push32(r, 0x12345678u);
    v2r_set_d(r, 3, v2r_dos(r, DOS_READ_AT));
    v2r_drop(r, 6);
}

/* A DOS call that ends the program: nothing after it runs. */
static void rw_dos_exit(v2r_ctx *r)
{
    v2r_dos(r, DOS_EXIT_AT);
    v2r_set_d(r, 3, 0xDEAD);
}

typedef struct run_outcome {
    outcome o;
    bool done;         /* back at DONE */
    unsigned slices;   /* runs of the CPU it took */
    uint64_t compared; /* comparisons made (run-check) */
} run_outcome;

/*
 * Runs the routine at entry as called (DONE its return address), the
 * rewrites running in place of the translated code (compared first when
 * compared is set), in slices of `slice` cycles; between two slices, an
 * interrupt of level 6 is asked for when interrupts is set (its handler is
 * toy_tick, which counts them).
 */
static void run_call(uint32_t entry, const v2r_routine *routines, size_t count, bool compared,
                     uint16_t sr, uint64_t slice, bool interrupts, run_outcome *out)
{
    const v2_native_module *modules[1] = {&g_toy};
    v2_native_shadow shadow;
    v2_m68k_cpu cpu;
    v2_native *n;

    memset(out, 0, sizeof *out);
    reset_memory();
    init_cpu(&cpu);
    cpu.bus.acknowledge = t_acknowledge;
    g_run_cpu = &cpu;
    n = v2_native_create(&cpu, modules, 1);
    CHECK(n != NULL);
    if (n == NULL) {
        return;
    }
    v2_native_program_loaded(n, "TOY", 0x2000, SPAN, 0);
    memset(&shadow, 0, sizeof shadow);
    shadow.is_memory = t_is_memory;
    shadow.read_register = t_peek;
    shadow.register_kind = t_kind;
    shadow.system_call = t_system_call;
    v2_native_set_shadow(n, &shadow);
    cpu.hook = t_run_hook;
    cpu.hook_start = SYSTEM;
    cpu.hook_end = SYSTEM + 0x400;
    cpu.watch[0] = 0x2000;
    cpu.watch_count = 1;
    cpu.watcher = t_watcher;
    g_watched = 0;
    CHECK(v2_native_attach_rewrites(n, routines, count) == count);
    CHECK(v2_native_run_rewrites(n, compared));
    g_run_native = n;
    g_dos_at = 0;
    g_dos_ended = false;
    v2_write_be32(g_mem.ram + STACK, DONE);
    v2_write_be32(g_mem.ram + 4 * (V2_VEC_AUTOVECTOR + 6), 0x2F80); /* toy_tick */
    v2_write_be32(g_mem.ram + 4 * V2_VEC_LINE_F, LINE_F_ENTRY);
    v2_write_be16(g_mem.ram + DOS_READ_AT, 0xFF3F);
    v2_write_be16(g_mem.ram + DOS_EXIT_AT, 0xFF00);
    v2_write_be16(g_mem.ram + COUNT, 1);
    cpu.sr = sr;
    cpu.a[7] = STACK;
    cpu.ssp = (sr & V2_SR_S) ? 0 : 0x7000u; /* in user mode, the system's stack */
    cpu.a[0] = 0x4000;
    cpu.d[0] = 0x11223344u;
    cpu.d[1] = 0x0000BEEFu;
    cpu.d[2] = 0xAAAA0000u;
    cpu.d[4] = 0x81;
    cpu.cycles = 1000;
    cpu.pc = entry;
    while (!cpu.halted && out->slices < 1000) {
        if (interrupts && out->slices != 0) {
            v2_m68k_set_irq(&cpu, 6);
        }
        v2_m68k_run(&cpu, slice);
        ++out->slices;
    }
    out->done = cpu.halted && cpu.pc == DONE;
    {
        uint64_t differed;
        uint64_t skipped;

        v2_native_rewrite_counts(n, &out->compared, &differed, &skipped);
        out->o.identical = out->compared;
        out->o.differed = differed;
        out->o.skipped = skipped;
    }
    out->o.cpu = cpu;
    out->o.memory = g_mem;
    v2_native_destroy(n);
    v2_m68k_free(&cpu);
    g_run_cpu = NULL;
    g_run_native = NULL;
}

/* DOS calls from a rewrite: the arguments pushed, the system's answer, the end of a program. */
static void test_running_dos(void)
{
    const v2r_routine dos = {"TOY", 0x2000, rw_dos, "rw_dos", NULL, 0, false, 0, false, true};
    const v2r_routine dos_exit = {"TOY", 0x2000, rw_dos_exit, "rw_dos_exit", NULL, 0, false, 0,
                                  false, true};
    run_outcome out;

    /* Served as the game's own call at its instruction, back to the rewrite after it. */
    run_call(0x2000, &dos, 1, false, V2_SR_S | 0x0700, 100000, false, &out);
    CHECK(out.done && g_dos_at == DOS_READ_AT);
    CHECK(out.o.cpu.d[3] == 0x12345678u + 7u && out.o.cpu.d[0] == out.o.cpu.d[3]);
    CHECK(out.o.cpu.a[7] == STACK + 4 && out.o.cpu.sr == (V2_SR_S | 0x0700));
    CHECK(v2_read_be32(out.o.memory.ram + STACK - 6) == 0x12345678u); /* the pushes, as made */
    CHECK(v2_read_be16(out.o.memory.ram + STACK - 2) == 7);
    /* From user mode: the arguments on the user stack, the frame on the system's. */
    run_call(0x2000, &dos, 1, false, 0x0000, 100000, false, &out);
    CHECK(out.done && out.o.cpu.d[3] == 0x12345678u + 7u && out.o.cpu.sr == 0);
    /* Compared first (run-check): skipped, a DOS call cannot be compared; then it runs. */
    run_call(0x2000, &dos, 1, true, V2_SR_S | 0x0700, 100000, false, &out);
    CHECK(out.done && out.o.skipped == 1 && out.o.differed == 0);
    CHECK(out.o.cpu.d[3] == 0x12345678u + 7u);
    /* A call that ends the program: the exception of its own instruction, no coming back. */
    run_call(0x2000, &dos_exit, 1, false, V2_SR_S | 0x0700, 100000, false, &out);
    CHECK(g_dos_ended && g_dos_at == DOS_EXIT_AT && !out.done);
    CHECK(out.o.cpu.d[3] != 0xDEAD);
}

static void test_running(void)
{
    const uint16_t masked = V2_SR_S | 0x0700;
    const v2r_routine store = ROUTINE(0x2000, rw_store, 0, true);
    const v2r_routine caller = ROUTINE(0x2A00, rw_caller, 0, false);
    const v2r_routine iocs = ROUTINE(0x2B00, rw_iocs, 0, false);
    const v2r_routine handler = {"TOY", 0x2900, rw_handler, "handler", NULL, 0, false, 0, true,
                                 false};
    const v2r_routine wrong = ROUTINE(0x2000, rw_store_wrong_register, 0, false);
    run_outcome out;

    /* The rewrite instead of the routine: its effects, its time (two accesses, the RTS). */
    run_call(0x2000, &store, 1, false, masked, 100000, false, &out);
    CHECK(out.done);
    CHECK(v2_read_be32(out.o.memory.ram + 0x4000) == 0x11223344u);
    CHECK(out.o.cpu.d[1] == 0x11223345u && out.o.cpu.a[1] == 0x1234);
    CHECK((out.o.cpu.sr & V2_SR_Z) != 0);
    CHECK(out.o.cpu.a[7] == STACK + 4);
    CHECK(out.o.cpu.cycles == 1000u + 31u + 12u + 16u);
    /* The translated routine did not run: its push below the frame is not there. */
    CHECK(out.o.memory.ram[STACK - 8] == pattern(STACK - 8));

    /* Translated code called from a rewrite runs from the run loop and comes back to it. */
    run_call(0x2A00, &caller, 1, false, masked, 100000, false, &out);
    CHECK(out.done);
    CHECK(v2_read_be32(out.o.memory.ram + 0x4000) == 0x11223344u);
    CHECK(out.o.cpu.d[3] == 0x11223346u && out.o.cpu.a[7] == STACK + 4);
    CHECK(v2_read_be32(out.o.memory.ram + STACK - 8) == 0xCAFEBABEu); /* toy_store's push */

    /* A system call from a rewrite: made by the system's hook, back with RTE. */
    run_call(0x2B00, &iocs, 1, false, masked, 100000, false, &out);
    CHECK(out.done && out.o.cpu.d[2] == 0x1244u && out.o.cpu.a[1] == 0x10);

    /* An exception handler's rewrite, ended with RTE (TRAP #0 from translated code). */
    run_call(0x2800, &handler, 1, false, masked, 100000, false, &out);
    CHECK(out.done && out.o.memory.ram[0x5200] == 0x44 && out.o.memory.device_writes == 1);
    CHECK(out.o.cpu.d[1] == 7 && out.o.cpu.a[7] == STACK + 4 && out.o.cpu.sr == masked);

    /* Compared first: the difference counted, the game the rewrite's. */
    run_call(0x2000, &wrong, 1, true, masked, 100000, false, &out);
    CHECK(out.done && out.o.differed == 1);
    CHECK(out.o.cpu.d[1] == 0x11223346u);
    run_call(0x2000, &store, 1, true, masked, 100000, false, &out);
    CHECK(out.done && out.compared == 1 && out.o.differed == 0);
}

static void test_running_time(void)
{
    const v2r_routine fill = ROUTINE(0x2000, rw_fill, 0, false);
    const v2r_routine wait = ROUTINE(0x2000, rw_wait_any, 0, false);
    const v2r_routine delay = ROUTINE(0x2000, rw_delay, 0, false);
    const v2r_routine watching = ROUTINE(0x2A00, rw_watching, 0, false);
    run_outcome out;
    bool filled = true;

    /* A long rewrite is cut into slices, and an interrupt is taken in the middle of it. */
    run_call(0x2000, &fill, 1, false, V2_SR_S, 1000, true, &out);
    CHECK(out.done && out.slices > 10);
    for (uint32_t i = 0; i < FILL_WORDS; ++i) {
        filled = filled && v2_read_be16(out.o.memory.ram + FILLED + 2u * i) == (uint16_t)i;
    }
    CHECK(filled);
    CHECK(v2_read_be16(out.o.memory.ram + COUNT) > 1); /* the interrupts counted */
    CHECK(out.o.cpu.d[5] == v2_read_be16(out.o.memory.ram + COUNT));
    /* Masked, no interrupt is taken. */
    run_call(0x2000, &fill, 1, false, V2_SR_S | 0x0700, 1000, true, &out);
    CHECK(out.done && v2_read_be16(out.o.memory.ram + COUNT) == 1);

    /* A wait for an interrupt lets time pass until the interrupts come. */
    run_call(0x2000, &wait, 1, false, V2_SR_S, 1000, true, &out);
    CHECK(out.done && v2_read_be16(out.o.memory.ram + COUNT) == 3);
    CHECK(v2_read_be16(out.o.memory.ram + AFTER_COUNT) == 0x3344);

    /* A busy wait takes its time, slice by slice. */
    run_call(0x2000, &delay, 1, false, V2_SR_S | 0x0700, 1000, false, &out);
    CHECK(out.done && v2_read_be16(out.o.memory.ram + DELAYED) == 0x3344);
    CHECK(out.o.cpu.cycles >= 1000u + 50000u && out.slices >= 50);

    /* A watched address the rewrite gets to calls the watcher; others do not. */
    run_call(0x2A00, &watching, 1, false, V2_SR_S | 0x0700, 100000, false, &out);
    CHECK(out.done && g_watched == 1);
}

/* A rewrite attached only while the rewrites run: left out of the comparisons of check. */
static void test_run_only(void)
{
    const v2r_routine store = {"TOY", 0x2000, rw_store, "rw_store", NULL, 0, true, 0, false, true};
    const v2r_routine wrong = {"TOY", 0x2000, rw_store_wrong_register, "wrong", NULL, 0, false, 0,
                               false, true};
    run_outcome out;

    /* Check: the translated routine runs, nothing compared (the game as without the rewrite). */
    expect(toy_store, 0x2000, &store, 0, 0, 0);
    expect(toy_store, 0x2000, &wrong, 0, 0, 0);
    /* Running: in place of the translated routine, as any rewrite. */
    run_call(0x2000, &store, 1, false, V2_SR_S | 0x0700, 100000, false, &out);
    CHECK(out.done && v2_read_be32(out.o.memory.ram + 0x4000) == 0x11223344u);
    CHECK(out.o.cpu.cycles == 1000u + 31u + 12u + 16u);
    CHECK(out.o.memory.ram[STACK - 8] == pattern(STACK - 8));
    /* Running compared: compared first, like the others. */
    run_call(0x2000, &store, 1, true, V2_SR_S | 0x0700, 100000, false, &out);
    CHECK(out.done && out.compared == 1 && out.o.differed == 0);
    run_call(0x2000, &wrong, 1, true, V2_SR_S | 0x0700, 100000, false, &out);
    CHECK(out.done && out.o.differed == 1);
}

/* Stretches made in no time, one inside another: their accesses free, the others timed. */
static void test_untimed(void)
{
    const v2r_routine untimed = ROUTINE(0x2000, rw_untimed, 0, false);
    run_outcome out;

    run_call(0x2000, &untimed, 1, false, V2_SR_S | 0x0700, 100000, false, &out);
    CHECK(out.done);
    for (uint16_t i = 0; i < 5; ++i) {
        CHECK(v2_read_be16(out.o.memory.ram + 0x4000 + 2u * i) == i + 1u);
    }
    /* The first word away from the last access, the last one next to it, the RTS. */
    CHECK(out.o.cpu.cycles == 1000u + 31u + 12u + 16u);
}

void test_rewrite(void)
{
    make_toy_entries();
    test_running();
    test_running_time();
    test_running_dos();
    test_run_only();
    test_untimed();
    test_store();
    test_video_memory();
    test_skipped();
    test_registers();
    test_calls();
    test_frame_wait();
    test_handlers();
    test_frame_interrupt();
    test_text_memory();
    test_attachment();
    test_relocation();
}
