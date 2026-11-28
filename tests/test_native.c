/*
 * Tests of the native code: every instruction of the corpus written by
 * valis2_recomp (native_corpus.c, pseudo-random instructions covering every
 * mnemonic, size and addressing mode) runs from several random states, once
 * interpreted and once as generated C, and both must leave the same
 * registers, flags, cycle count and memory. The corpus has nothing of the
 * game.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "base/bytes.h"
#include "base/crc32.h"
#include "m68k/m68k.h"
#include "m68k/m68k_cpu.h"
#include "native/native.h"
#include "test.h"

extern const v2_native_module v2n_module_CORPUS;
extern const uint8_t v2n_corpus_image[];
extern const uint32_t v2n_corpus_size;
extern const uint32_t v2n_corpus_count;
extern const uint32_t v2n_corpus_addresses[];

enum { RAM = 0x10000, BASE = 0x1000, STATES = 3, REPORTED = 12 };

typedef struct memory {
    uint8_t bytes[RAM];
} memory;

static memory g_reference;
static memory g_interpreted;
static memory g_native;

/* Beyond the memory, reads give a pattern of the address and writes are lost. */
static uint8_t m_read8(void *context, uint32_t a)
{
    const memory *m = context;

    return a < RAM ? m->bytes[a] : (uint8_t)(a * 7u + (a >> 8));
}

static uint16_t m_read16(void *context, uint32_t a)
{
    return (uint16_t)(m_read8(context, a) << 8 | m_read8(context, a + 1));
}

static void m_write8(void *context, uint32_t a, uint8_t v)
{
    memory *m = context;

    if (a < RAM) {
        m->bytes[a] = v;
    }
}

static void m_write16(void *context, uint32_t a, uint16_t v)
{
    m_write8(context, a, (uint8_t)(v >> 8));
    m_write8(context, a + 1, (uint8_t)v);
}

static size_t m_fetch(void *context, uint32_t a, uint8_t *out, size_t capacity)
{
    for (size_t i = 0; i < capacity; ++i) {
        out[i] = m_read8(context, a + (uint32_t)i);
    }
    return capacity;
}

static uint32_t random32(uint32_t *state)
{
    uint32_t x = *state;

    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

typedef struct cpu_state {
    uint32_t d[8];
    uint32_t a[8];
    uint32_t pc;
    uint16_t sr;
    uint32_t usp;
    uint32_t ssp;
} cpu_state;

/* An even address in memory, now and then an odd one or one outside it. */
static uint32_t random_address(uint32_t *state)
{
    const uint32_t r = random32(state);

    switch (r % 16u) {
    case 0:
        return (random32(state) & 0xFFFFu) | 1u;
    case 1:
        return random32(state);
    default:
        return 0x2000u + (random32(state) % 0xC000u & ~1u);
    }
}

static void random_state(cpu_state *s, uint32_t pc, uint32_t *state)
{
    for (unsigned i = 0; i < 8; ++i) {
        const uint32_t r = random32(state);

        s->d[i] = (r & 3u) == 0 ? (random32(state) & 0xFu) : random32(state);
        s->a[i] = random_address(state);
    }
    s->a[7] = 0x8000u + (random32(state) % 0x6000u & ~1u);
    s->usp = 0x8000u + (random32(state) % 0x6000u & ~1u);
    s->ssp = 0x8000u + (random32(state) % 0x6000u & ~1u);
    s->sr = (uint16_t)(V2_SR_IPL | (random32(state) & 0x1Fu) |
                       ((random32(state) % 5u) != 0 ? V2_SR_S : 0));
    s->pc = pc;
}

static void apply(v2_m68k_cpu *cpu, const cpu_state *s)
{
    memcpy(cpu->d, s->d, sizeof cpu->d);
    memcpy(cpu->a, s->a, sizeof cpu->a);
    cpu->pc = s->pc;
    cpu->sr = s->sr;
    if (s->sr & V2_SR_S) {
        cpu->usp = s->usp;
        cpu->ssp = 0;
    } else {
        cpu->ssp = s->ssp;
        cpu->usp = 0;
    }
    cpu->cycles = 1000;
    cpu->stopped = false;
    cpu->halted = false;
    cpu->irq_level = 0;
}

static bool same_cpu(const v2_m68k_cpu *x, const v2_m68k_cpu *y)
{
    return memcmp(x->d, y->d, sizeof x->d) == 0 && memcmp(x->a, y->a, sizeof x->a) == 0 &&
           (x->pc & V2_M68K_ADDRESS_MASK) == (y->pc & V2_M68K_ADDRESS_MASK) && x->sr == y->sr &&
           x->usp == y->usp && x->ssp == y->ssp && x->cycles == y->cycles &&
           x->stopped == y->stopped && x->halted == y->halted;
}

static void report(uint32_t pc, const v2_m68k_cpu *interpreted, const v2_m68k_cpu *native,
                   bool memory_differs)
{
    v2_m68k_insn insn;
    char text[96];

    v2_m68k_decode(v2n_corpus_image + (pc - BASE), v2n_corpus_size - (pc - BASE), pc, &insn);
    v2_m68k_format(&insn, text, sizeof text, NULL, NULL);
    fprintf(stderr, "native code differs at $%04X (%s):", (unsigned)pc, text);
    for (unsigned i = 0; i < 8; ++i) {
        if (interpreted->d[i] != native->d[i]) {
            fprintf(stderr, " D%u %08X/%08X", i, (unsigned)interpreted->d[i], (unsigned)native->d[i]);
        }
        if (interpreted->a[i] != native->a[i]) {
            fprintf(stderr, " A%u %08X/%08X", i, (unsigned)interpreted->a[i], (unsigned)native->a[i]);
        }
    }
    if (interpreted->pc != native->pc) {
        fprintf(stderr, " PC %06X/%06X", (unsigned)interpreted->pc, (unsigned)native->pc);
    }
    if (interpreted->sr != native->sr) {
        fprintf(stderr, " SR %04X/%04X", interpreted->sr, native->sr);
    }
    if (interpreted->cycles != native->cycles) {
        fprintf(stderr, " cycles %llu/%llu", (unsigned long long)interpreted->cycles,
                (unsigned long long)native->cycles);
    }
    if (interpreted->stopped != native->stopped || interpreted->halted != native->halted) {
        fprintf(stderr, " stopped/halted %d%d/%d%d", interpreted->stopped, interpreted->halted,
                native->stopped, native->halted);
    }
    if (memory_differs) {
        for (uint32_t a = 0; a < RAM; ++a) {
            if (g_interpreted.bytes[a] != g_native.bytes[a]) {
                fprintf(stderr, " memory $%04X %02X/%02X", (unsigned)a, g_interpreted.bytes[a],
                        g_native.bytes[a]);
                break;
            }
        }
    }
    fprintf(stderr, " (interpreted/native)\n");
}

static void init_cpu(v2_m68k_cpu *cpu, memory *m)
{
    v2_m68k_bus bus;

    memset(&bus, 0, sizeof bus);
    bus.context = m;
    bus.read8 = m_read8;
    bus.read16 = m_read16;
    bus.write8 = m_write8;
    bus.write16 = m_write16;
    bus.fetch = m_fetch;
    v2_m68k_init(cpu, &bus);
}

static void test_corpus(void)
{
    const v2_native_module *modules[1] = {&v2n_module_CORPUS};
    v2_m68k_cpu interpreted;
    v2_m68k_cpu native;
    v2_native *n;
    uint32_t state = 0x6B43A9B5u;
    unsigned differences = 0;
    unsigned cases = 0;

    CHECK(v2n_corpus_count >= 1000);
    CHECK(v2n_module_CORPUS.instruction_count == v2n_corpus_count);
    /* Random memory, the corpus at $1000, the vectors pointing to even addresses above it. */
    for (uint32_t a = 0; a < RAM; ++a) {
        g_reference.bytes[a] = (uint8_t)random32(&state);
    }
    for (unsigned v = 0; v < 256; ++v) {
        v2_write_be32(g_reference.bytes + 4u * v, 0xF000u + 4u * v);
    }
    memcpy(g_reference.bytes + BASE, v2n_corpus_image, v2n_corpus_size);
    memcpy(&g_native, &g_reference, sizeof g_native);

    init_cpu(&interpreted, &g_interpreted);
    init_cpu(&native, &g_native);
    native.fast_ram = g_native.bytes;
    native.fast_read_size = RAM;
    native.fast_write_size = RAM;
    n = v2_native_create(&native, modules, 1);
    CHECK(n != NULL);
    if (n == NULL) {
        return;
    }
    v2_native_program_loaded(n, "CORPUS", BASE, v2n_corpus_size,
                             v2_crc32(v2n_corpus_image, v2n_corpus_size));
    CHECK(v2_native_active_count(n) == 1);

    for (uint32_t i = 0; i < v2n_corpus_count; ++i) {
        for (unsigned k = 0; k < STATES; ++k) {
            cpu_state s;
            bool memory_same;

            random_state(&s, v2n_corpus_addresses[i], &state);
            memcpy(&g_interpreted, &g_reference, sizeof g_interpreted);
            memcpy(&g_native, &g_reference, sizeof g_native);
            apply(&interpreted, &s);
            apply(&native, &s);
            v2_m68k_run(&interpreted, 1);
            v2_m68k_run(&native, 1);
            ++cases;
            memory_same = memcmp(&g_interpreted, &g_native, sizeof g_native) == 0;
            if (!same_cpu(&interpreted, &native) || !memory_same) {
                if (differences++ < REPORTED) {
                    report(s.pc, &interpreted, &native, !memory_same);
                }
            }
        }
    }
    CHECK(differences == 0);
    /* Every case ran natively, none was left to the interpreter. */
    CHECK(native.native_instructions == cases);
    CHECK(native.instructions == 0);
    if (differences != 0) {
        fprintf(stderr, "native code: %u of %u cases differ from the interpreter\n", differences,
                cases);
    }
    v2_native_destroy(n);
    v2_m68k_free(&interpreted);
    v2_m68k_free(&native);
}

/* A module is only active for the program file it was made from, at its address. */
static void test_activation(void)
{
    const v2_native_module *modules[1] = {&v2n_module_CORPUS};
    v2_m68k_cpu cpu;
    v2_native *n;
    const uint32_t crc = v2_crc32(v2n_corpus_image, v2n_corpus_size);

    memcpy(g_native.bytes + BASE, v2n_corpus_image, v2n_corpus_size);
    init_cpu(&cpu, &g_native);
    cpu.fast_ram = g_native.bytes;
    cpu.fast_read_size = RAM;
    cpu.fast_write_size = RAM;
    n = v2_native_create(&cpu, modules, 1);
    CHECK(n != NULL);
    if (n == NULL) {
        return;
    }
    v2_native_program_loaded(n, "CORPUS", BASE, v2n_corpus_size, crc ^ 1u);
    CHECK(v2_native_active_count(n) == 0);
    v2_native_program_loaded(n, "CORPUS", BASE + 2, v2n_corpus_size, crc);
    CHECK(v2_native_active_count(n) == 0);
    v2_native_program_loaded(n, "corpus", BASE, v2n_corpus_size, crc);
    CHECK(v2_native_active_count(n) == 1);
    CHECK(v2_native_find(&cpu, v2n_corpus_addresses[0]) != NULL);
    CHECK(v2_native_find(&cpu, v2n_corpus_addresses[0] + v2n_corpus_size) == NULL);
    /* Another program over it switches it off. */
    v2_native_program_loaded(n, "OTHER", BASE + 0x100, 0x100, 0);
    CHECK(v2_native_active_count(n) == 0);
    CHECK(v2_native_find(&cpu, v2n_corpus_addresses[0]) == NULL);
    v2_native_destroy(n);
    CHECK(cpu.native_enter == NULL);
    v2_m68k_free(&cpu);
}

static unsigned g_watched;

static void count_watch(void *context, v2_m68k_cpu *cpu, uint32_t pc)
{
    (void)context;
    (void)cpu;
    (void)pc;
    ++g_watched;
}

/*
 * The corpus starts with two NOPs, the second one compiled as a watched
 * address. Its watcher runs exactly once per execution, whether the native
 * code reaches it or the run loop enters the native code there, and from the
 * run loop only when watchers must stay outside native code.
 */
static void test_watch(void)
{
    const v2_native_module *modules[1] = {&v2n_module_CORPUS};
    v2_m68k_cpu cpu;
    v2_native *n;

    memcpy(&g_native, &g_reference, sizeof g_native);
    memcpy(g_native.bytes + BASE, v2n_corpus_image, v2n_corpus_size);
    init_cpu(&cpu, &g_native);
    cpu.fast_ram = g_native.bytes;
    cpu.fast_read_size = RAM;
    cpu.fast_write_size = RAM;
    n = v2_native_create(&cpu, modules, 1);
    CHECK(n != NULL);
    if (n == NULL) {
        return;
    }
    v2_native_program_loaded(n, "CORPUS", BASE, v2n_corpus_size,
                             v2_crc32(v2n_corpus_image, v2n_corpus_size));
    cpu.watch[0] = BASE + 2;
    cpu.watch_count = 1;
    cpu.watcher = count_watch;
    for (unsigned outside = 0; outside < 2; ++outside) {
        /* Reached by the native code (or by the run loop, outside native code). */
        cpu.watch_outside_native = outside != 0;
        g_watched = 0;
        cpu.pc = BASE;
        cpu.cycles = 1000;
        cpu.native_instructions = 0;
        cpu.instructions = 0;
        v2_m68k_run(&cpu, 8); /* two NOPs */
        CHECK(g_watched == 1);
        CHECK(cpu.native_instructions == 2);
        CHECK(cpu.instructions == 0);
        CHECK(cpu.pc == BASE + 4);
        /* Entered at the watched address. */
        g_watched = 0;
        cpu.pc = BASE + 2;
        cpu.native_instructions = 0;
        v2_m68k_run(&cpu, 4);
        CHECK(g_watched == 1);
        CHECK(cpu.native_instructions == 1);
        CHECK(cpu.instructions == 0);
    }
    /* The interpreter calls it once too. */
    cpu.watch_outside_native = false;
    g_watched = 0;
    cpu.pc = BASE;
    CHECK(v2_m68k_interpret(&cpu, 2) == 2);
    CHECK(g_watched == 1);
    CHECK(cpu.instructions == 2);
    CHECK(cpu.pc == BASE + 4);
    v2_native_destroy(n);
    v2_m68k_free(&cpu);
}

/* An interrupt the CPU must take makes the native code return; a masked one does not. */
static void test_interrupt_request(void)
{
    v2_m68k_cpu cpu;

    init_cpu(&cpu, &g_native);
    cpu.sr = V2_SR_S | 0x0500;
    cpu.stop_cycle = 5000;
    v2_m68k_set_irq(&cpu, 5);
    CHECK(cpu.irq_level == 5 && cpu.stop_cycle == 5000);
    v2_m68k_set_irq(&cpu, 6);
    CHECK(cpu.irq_level == 6 && cpu.stop_cycle == 0);
    cpu.sr = V2_SR_S | V2_SR_IPL;
    cpu.stop_cycle = 5000;
    v2_m68k_set_irq(&cpu, 7);
    CHECK(cpu.stop_cycle == 0);
    v2_m68k_free(&cpu);
}

void test_native(void)
{
    test_activation();
    test_corpus();
    test_watch();
    test_interrupt_request();
}
