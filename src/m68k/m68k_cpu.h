/*
 * Motorola 68000 interpreter.
 *
 * Instructions are decoded by v2_m68k_decode() and kept in a direct-mapped
 * cache. Each cache entry stores the bytes it was decoded from and is only
 * reused while memory still holds the same bytes, so code that is loaded,
 * unpacked or patched at run time (overlays, self-modifying routines) never
 * runs from a stale decoding.
 *
 * The host provides the bus: byte and word accesses (long accesses are made of
 * two word accesses, high word first, as on the 68000), instruction fetches,
 * interrupt acknowledge and the RESET line. Addresses passed to the bus are
 * masked to 24 bits.
 *
 * Exceptions follow the 68000 rules: stack frame of PC and SR (plus the access
 * information for bus and address errors), supervisor mode, vector table at
 * address 0. Interrupts are taken between instructions when the requested
 * level is above the mask in SR (level 7 is edge-triggered).
 *
 * Cycle counts are those of the MC68000 User's Manual: four cycles per
 * instruction word fetched and per word read or written, plus the internal
 * periods of each instruction, with the exact data-dependent times of
 * multiplications, divisions, shifts and bit operations, exceptions and
 * interrupts. Bus wait states are not modelled.
 *
 * The host can also:
 *  - reserve an address range whose execution calls a hook instead of
 *    decoding memory (high-level emulation of system services);
 *  - watch a few addresses and be called before they execute;
 *  - get a bitmap of every instruction address the interpreter executed;
 *  - run native code instead of interpreting (see below).
 *
 * Native code: when native_enter is set, v2_m68k_run() offers it every
 * instruction it would interpret, after taking the pending interrupts, as the
 * interpreter does. native_enter either declines (the instruction is then
 * interpreted) or runs code translated from the program, which works on this
 * structure as the interpreter does and returns as soon as the cycle count
 * reaches stop_cycle. v2_m68k_run() sets stop_cycle to the end of its slice;
 * it drops to 0 when an interrupt the CPU must take is requested
 * (v2_m68k_set_irq) or when the host asks to yield, so that the native code
 * gives control back at the same instruction boundary the interpreter would
 * take it. Native code returns after any instruction that changes the
 * interrupt mask, raises an exception or reaches code it does not hold.
 */
#ifndef V2_M68K_M68K_CPU_H
#define V2_M68K_M68K_CPU_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "m68k/m68k.h"

enum {
    V2_SR_C = 0x0001,
    V2_SR_V = 0x0002,
    V2_SR_Z = 0x0004,
    V2_SR_N = 0x0008,
    V2_SR_X = 0x0010,
    V2_SR_IPL = 0x0700,
    V2_SR_S = 0x2000,
    V2_SR_T = 0x8000,
    V2_SR_MASK = 0xA71F
};

/* Exception vector numbers. */
enum {
    V2_VEC_BUS_ERROR = 2,
    V2_VEC_ADDRESS_ERROR = 3,
    V2_VEC_ILLEGAL = 4,
    V2_VEC_ZERO_DIVIDE = 5,
    V2_VEC_CHK = 6,
    V2_VEC_TRAPV = 7,
    V2_VEC_PRIVILEGE = 8,
    V2_VEC_TRACE = 9,
    V2_VEC_LINE_A = 10,
    V2_VEC_LINE_F = 11,
    V2_VEC_SPURIOUS = 24,
    V2_VEC_AUTOVECTOR = 24, /* + level */
    V2_VEC_TRAP = 32        /* + trap number */
};

/* Returned by the interrupt acknowledge callback to request the autovector. */
enum { V2_M68K_AUTOVECTOR = -1, V2_M68K_WATCH_MAX = 8, V2_M68K_HISTORY = 64 };

typedef struct v2_m68k_bus {
    void *context;
    uint8_t (*read8)(void *context, uint32_t address);
    uint16_t (*read16)(void *context, uint32_t address); /* address is even */
    void (*write8)(void *context, uint32_t address, uint8_t value);
    void (*write16)(void *context, uint32_t address, uint16_t value);
    /* Copies up to capacity instruction bytes at address; returns how many are readable. */
    size_t (*fetch)(void *context, uint32_t address, uint8_t *out, size_t capacity);
    /* Vector number for an interrupt of this level, or V2_M68K_AUTOVECTOR. Optional. */
    int (*acknowledge)(void *context, unsigned level);
    /* RESET instruction. Optional. */
    void (*reset)(void *context);
} v2_m68k_bus;

typedef struct v2_m68k_cpu v2_m68k_cpu;

/*
 * Called instead of executing an instruction in the hook range. The hook must
 * move the PC (or halt or stop the CPU); returning false halts the CPU.
 */
typedef bool (*v2_m68k_hook)(void *context, v2_m68k_cpu *cpu, uint32_t pc);
/* Called before the instruction at a watched address executes. */
typedef void (*v2_m68k_watcher)(void *context, v2_m68k_cpu *cpu, uint32_t pc);
/* Called when an exception is taken (after the stack frame is built). Optional. */
typedef void (*v2_m68k_exception_observer)(void *context, v2_m68k_cpu *cpu, unsigned vector,
                                           uint32_t stacked_pc);
/*
 * Runs native code from cpu->pc, or returns false (nothing done) when there is
 * none for that address. See the description of native code above.
 */
typedef bool (*v2_m68k_native_enter)(void *context, v2_m68k_cpu *cpu);

struct v2_m68k_cpu {
    uint32_t d[8];
    uint32_t a[8]; /* a[7] is the stack pointer of the current mode */
    uint32_t pc;
    uint16_t sr;
    uint32_t usp; /* user stack pointer while in supervisor mode */
    uint32_t ssp; /* supervisor stack pointer while in user mode */

    bool stopped;       /* STOP: waiting for an interrupt */
    bool halted;        /* double fault or hook failure; only a reset leaves this state */
    bool yield;         /* set by the host (from a callback) to leave v2_m68k_run() early */
    unsigned irq_level; /* interrupt level requested by the devices, 0-7 */

    uint64_t cycles;       /* total cycles */
    uint64_t run_end;      /* cycle at which the current v2_m68k_run() slice ends */
    uint64_t stop_cycle;   /* native code returns once cycles reach it */
    uint64_t instructions; /* instructions executed by the interpreter */
    uint64_t native_instructions; /* instructions executed by native code */
    uint32_t last_pc;      /* address of the last instruction started */
    /* Addresses of the last instructions, the newest at (instructions - 1) % V2_M68K_HISTORY. */
    uint32_t history[V2_M68K_HISTORY];

    v2_m68k_bus bus;

    uint32_t hook_start, hook_end; /* [start, end): v2_m68k_hook instead of execution */
    v2_m68k_hook hook;
    void *hook_context;

    uint32_t watch[V2_M68K_WATCH_MAX];
    unsigned watch_count;
    v2_m68k_watcher watcher;
    void *watch_context;
    /* Watched address whose watcher already ran for the instruction about to start (odd: none). */
    uint32_t watch_done;
    /* Native code returns before a watched address instead of calling the watcher itself, so
       that the run loop calls it outside native code (for comparisons with the interpreter). */
    bool watch_outside_native;

    v2_m68k_exception_observer on_exception;
    void *exception_context;

    /* Optional: one bit per even address, set when the interpreter starts an instruction there
       (1 MiB). */
    uint8_t *exec_map;

    /* Optional native code (see above). */
    v2_m68k_native_enter native_enter;
    void *native_context;

    /*
     * Main memory as native code may access it without the bus: bytes below
     * fast_read_size are read from fast_ram, bytes below fast_write_size are
     * written there. Both are 0 when every access must go through the bus. The
     * interpreter always uses the bus.
     */
    uint8_t *fast_ram;
    uint32_t fast_read_size;
    uint32_t fast_write_size;

    struct v2_m68k_internal *internal;
};

enum { V2_M68K_EXEC_MAP_SIZE = (1u << 24) / 16 };

/* Allocates the decoding cache. Returns false when out of memory. */
bool v2_m68k_init(v2_m68k_cpu *cpu, const v2_m68k_bus *bus);
void v2_m68k_free(v2_m68k_cpu *cpu);

/* Reset exception: supervisor mode, IPL 7, SSP and PC read from addresses 0 and 4. */
void v2_m68k_reset(v2_m68k_cpu *cpu);

/* Runs for about this many cycles (less if halted, stopped or asked to yield). Returns the cycles
 * run. */
uint64_t v2_m68k_run(v2_m68k_cpu *cpu, uint64_t cycles);

/* Writes SR, switching the stack pointers when the S bit changes. */
void v2_m68k_set_sr(v2_m68k_cpu *cpu, uint16_t sr);
/* The user and supervisor stack pointers whatever the current mode. */
uint32_t v2_m68k_get_usp(const v2_m68k_cpu *cpu);
uint32_t v2_m68k_get_ssp(const v2_m68k_cpu *cpu);
void v2_m68k_set_usp(v2_m68k_cpu *cpu, uint32_t value);
void v2_m68k_set_ssp(v2_m68k_cpu *cpu, uint32_t value);

/* Takes an exception as the CPU would (frame on the supervisor stack, vector fetch). */
void v2_m68k_exception(v2_m68k_cpu *cpu, unsigned vector, uint32_t stacked_pc);
/*
 * The same, with the internal time beyond the frame writes and the vector
 * read: 10 for TRAP and the like (34 cycles in all with the opcode fetch), 14
 * for a division by zero.
 */
void v2_m68k_exception_timed(v2_m68k_cpu *cpu, unsigned vector, uint32_t stacked_pc,
                             unsigned internal);

/*
 * Sets the interrupt level the devices request (0-7). When the CPU must take
 * it (above the mask in SR, or level 7), native code is asked to return at
 * the end of its instruction.
 */
void v2_m68k_set_irq(v2_m68k_cpu *cpu, unsigned level);

/*
 * For native code, inside v2_m68k_run(): the address error of a word or long
 * access to an odd address by the instruction at last_pc. Does not return.
 */
void v2_m68k_address_error(v2_m68k_cpu *cpu, uint32_t address, bool write);

/*
 * For native code at a watched address: calls the watcher (unless the run
 * loop already did for this instruction). True when the watcher moved the PC
 * or halted the CPU, the native code then returns.
 */
bool v2_m68k_native_watch(v2_m68k_cpu *cpu, uint32_t pc);

/*
 * Interprets exactly count instructions (fewer if the CPU halts or stops),
 * without taking interrupts and without native code; hooks and watchers run
 * as usual. Returns the number interpreted. For comparisons with native code.
 */
uint64_t v2_m68k_interpret(v2_m68k_cpu *cpu, uint64_t count);

/*
 * Calls f, native code working on the CPU, with the access faults and halts
 * it may cause caught: false when one of them, or v2_m68k_abort(), cut it
 * short (the CPU state is then left as it was at that point, for the caller
 * to restore). For code whose effects are undone afterwards; f takes no
 * interrupt.
 */
bool v2_m68k_call_guarded(v2_m68k_cpu *cpu, void (*f)(v2_m68k_cpu *cpu));
/* Inside v2_m68k_call_guarded() (from a bus callback, say): ends the call at once. */
void v2_m68k_abort(v2_m68k_cpu *cpu);

/* Stack and memory helpers for hooks; they use the bus like the CPU does. */
void v2_m68k_push16(v2_m68k_cpu *cpu, uint16_t value);
void v2_m68k_push32(v2_m68k_cpu *cpu, uint32_t value);
uint16_t v2_m68k_pop16(v2_m68k_cpu *cpu);
uint32_t v2_m68k_pop32(v2_m68k_cpu *cpu);
uint8_t v2_m68k_read8(v2_m68k_cpu *cpu, uint32_t address);
uint16_t v2_m68k_read16(v2_m68k_cpu *cpu, uint32_t address);
uint32_t v2_m68k_read32(v2_m68k_cpu *cpu, uint32_t address);
void v2_m68k_write8(v2_m68k_cpu *cpu, uint32_t address, uint8_t value);
void v2_m68k_write16(v2_m68k_cpu *cpu, uint32_t address, uint16_t value);
void v2_m68k_write32(v2_m68k_cpu *cpu, uint32_t address, uint32_t value);

/* Returns from an exception handler: pops SR then PC (RTE). */
void v2_m68k_return_from_exception(v2_m68k_cpu *cpu);

/* Number of decoding cache hits and misses since init (statistics). */
void v2_m68k_cache_stats(const v2_m68k_cpu *cpu, uint64_t *hits, uint64_t *misses);

#endif
