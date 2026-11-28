/*
 * Native code: the game's 68000 programs translated to C ahead of time.
 *
 * valis2_recomp turns each program into C functions, one per routine of the
 * program (a routine being the code reached from an entry point without going
 * through another one). A function can be entered at any of its instructions,
 * so that execution can stop after any instruction and resume there; it works
 * on the v2_m68k_cpu structure exactly as the interpreter does, cycle counts
 * included, and calls the routines it calls directly, falling back to the
 * lookup below for the others.
 *
 * A module is the native code of one program file. It only runs while the
 * program is in memory, as the system software reports it: a module is
 * activated when the very program file it was generated from (same CRC-32)
 * is loaded at the address it was compiled for (anywhere for relocatable
 * programs), and deactivated when another program is loaded over it. Each
 * entry from the run loop also checks the opcode at the address.
 *
 * Comparison mode (v2_native_set_check): every time native code is entered,
 * the instructions it runs are run again by the interpreter from the same
 * state, the device accesses being replayed rather than repeated; registers,
 * cycle count, memory writes and device accesses must agree. The interpreter's
 * result is kept, and the first differences are logged. For testing the
 * translation, several times slower. Watchers then run from the run loop
 * only, between compared runs (they change memory outside the bus).
 */
#ifndef V2_NATIVE_NATIVE_H
#define V2_NATIVE_NATIVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "m68k/m68k_cpu.h"

/* Native code of a routine: runs from cpu->pc until it returns, the CPU state up to date. */
typedef void (*v2_native_fn)(v2_m68k_cpu *cpu);

/* One per word of a module's code range. */
typedef struct v2_native_entry {
    uint16_t function; /* index in the module's functions + 1, 0 where no instruction starts */
    uint16_t opcode;   /* first word of that instruction */
} v2_native_entry;

typedef struct v2_native_module {
    const char *name;
    uint32_t file_crc;  /* CRC-32 of the program file the code was generated from */
    uint32_t file_size;
    bool relocatable;   /* .X program: runs wherever it is loaded */
    uint32_t text;      /* absolute program: address of the text; relocatable: 0 */
    uint32_t prologue;  /* bytes with code before the text (the header of a .Z program) */
    uint32_t text_size;
    uint32_t data_size;
    uint32_t span;      /* bytes covered by entries: prologue, then text */
    const v2_native_entry *entries;
    const v2_native_fn *functions;
    uint32_t function_count;
    uint32_t instruction_count;
    uint32_t *base;     /* relocatable: the text address the generated code works with */
} v2_native_module;

/*
 * The modules built into the executable: written by valis2_recomp when the
 * disk images were present at build time, else none (src/native/no_code.c).
 */
extern const v2_native_module *const v2_native_registry[];
extern const size_t v2_native_registry_count;

typedef struct v2_native v2_native;

/*
 * Attaches the native code of the given modules to the CPU (none active yet).
 * The CPU's main memory view (fast_ram) must be set. NULL when out of memory.
 */
v2_native *v2_native_create(v2_m68k_cpu *cpu, const v2_native_module *const *modules,
                            size_t count);
/* Detaches it from the CPU and frees it. */
void v2_native_destroy(v2_native *n);

/*
 * A program of size bytes (text and data) now lies at text; file_crc is the
 * CRC-32 of its file, 0 for a program that is not one of the game's.
 */
void v2_native_program_loaded(v2_native *n, const char *name, uint32_t text, uint32_t size,
                              uint32_t file_crc);

/* Native code for pc (from generated code, for calls it does not resolve itself), or NULL. */
v2_native_fn v2_native_find(v2_m68k_cpu *cpu, uint32_t pc);

/* Comparison mode, see above. */
void v2_native_set_check(v2_native *n, bool on);
/* Comparisons made and comparisons that differed. */
void v2_native_check_counts(const v2_native *n, uint64_t *made, uint64_t *differed);

/* Number of active modules. */
size_t v2_native_active_count(const v2_native *n);

/* Logs what ran natively, module by module, and the comparisons made. */
void v2_native_log_summary(const v2_native *n);

#endif
