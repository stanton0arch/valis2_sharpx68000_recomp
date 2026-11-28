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
    DEVICE = 0xE88001, /* a register */
    STACK = 0x8000,
    RETURN = 0x3000
};

typedef struct toy_memory {
    uint8_t ram[RAM];
    uint8_t video[VIDEO_SIZE];
    unsigned device_reads;
} toy_memory;

static toy_memory g_mem;

static uint8_t t_read8(void *context, uint32_t a)
{
    toy_memory *m = context;

    if (a < RAM) {
        return m->ram[a];
    }
    if (a >= VIDEO && a < VIDEO + VIDEO_SIZE) {
        return m->video[a - VIDEO];
    }
    if (a == DEVICE) {
        ++m->device_reads;
    }
    return 0xFF;
}

static uint16_t t_read16(void *context, uint32_t a)
{
    return (uint16_t)(t_read8(context, a) << 8 | t_read8(context, a + 1));
}

static void t_write8(void *context, uint32_t a, uint8_t v)
{
    toy_memory *m = context;

    if (a < RAM) {
        m->ram[a] = v;
    } else if (a >= VIDEO && a < VIDEO + VIDEO_SIZE) {
        m->video[a - VIDEO] = v;
    }
}

static void t_write16(void *context, uint32_t a, uint16_t v)
{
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
    (void)write;
    return a >= VIDEO && a < VIDEO + VIDEO_SIZE;
}

/* ---------------------------------------------------------------------------------------------
 * The toy module, written as the generated code is
 */

enum { TOY_STORE, TOY_VIDEO, TOY_DEVICE, TOY_TRAP, TOY_LOOP, TOY_COUNT };

static v2_native_rewrite *g_toy_rewrites[TOY_COUNT];
static const uint32_t g_toy_entries[TOY_COUNT] = {0x2000, 0x2100, 0x2200, 0x2300, 0x2400};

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

static const v2_native_fn g_toy_functions[TOY_COUNT] = {toy_store, toy_video, toy_device, toy_trap,
                                                        toy_loop};

static const v2_native_module g_toy = {
    "TOY",     0,    0,      false,         0x2000,          0,
    0x500,     0,    0x500,  NULL,          g_toy_functions, TOY_COUNT,
    TOY_COUNT, NULL, 0x2000, g_toy_entries, g_toy_rewrites};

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
        g_mem.ram[a] = (uint8_t)(a * 13u + 5u);
    }
    for (uint32_t a = 0; a < VIDEO_SIZE; ++a) {
        g_mem.video[a] = (uint8_t)(a ^ 0x5Au);
    }
    /* The stack below the return address: what the comparisons must not disturb either. */
    v2_write_be32(g_mem.ram + STACK, RETURN);
}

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
    v2_native_set_memory_map(n, t_is_memory, NULL);
    if (routine != NULL) {
        CHECK(v2_native_attach_rewrites(n, routine, 1) == 1);
    }
    cpu.sr = V2_SR_S | 0x0700;
    cpu.a[7] = STACK;
    cpu.a[0] = 0x4000;
    cpu.d[0] = 0x11223344u;
    cpu.d[2] = 0xAAAA0000u;
    cpu.cycles = 1000;
    cpu.stop_cycle = UINT64_MAX;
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
           memcmp(a->memory.video, b->memory.video, sizeof a->memory.video) == 0;
}

#define ROUTINE(entry, run, scratch, flags) {"TOY", entry, run, #run, NULL, scratch, flags, 0}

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

/* No routine at the entry, or one already rewritten: not attached; detached at the end. */
static void test_attachment(void)
{
    const v2_native_module *modules[1] = {&g_toy};
    const v2r_routine routines[3] = {ROUTINE(0x2000, rw_store, 0, false),
                                     ROUTINE(0x2002, rw_store, 0, false),
                                     ROUTINE(0x2000, rw_store, 0, false)};
    const v2r_routine other = {"OTHER", 0x2000, rw_store, "other", NULL, 0, false, 0};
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
    const v2r_routine routine = {"RELOC", 0x800000, rw_reloc, "reloc", NULL, 0, false, 0};
    outcome compared;

    g_reloc_base = 0x5000;
    call(&g_reloc, reloc_routine, g_reloc_base, &routine, &compared);
    CHECK(compared.identical == 1 && compared.differed == 0);
    CHECK(g_relocated[0] == 0x5040 && g_relocated[1] == 0xE70000);
    CHECK(compared.memory.ram[0x5040] == 0x44);
}

void test_rewrite(void)
{
    test_store();
    test_video_memory();
    test_skipped();
    test_attachment();
    test_relocation();
}
