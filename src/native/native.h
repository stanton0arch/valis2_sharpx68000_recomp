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
 *
 * Rewritten routines (v2_native_attach_rewrites, see native/rewrite.h): the
 * game's routines rewritten in C are compared with the translated code each
 * time the routine is entered; the translated code goes on running.
 */
#ifndef V2_NATIVE_NATIVE_H
#define V2_NATIVE_NATIVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "base/blob.h"
#include "m68k/m68k_cpu.h"

/* Native code of a routine: runs from cpu->pc until it returns, the CPU state up to date. */
typedef void (*v2_native_fn)(v2_m68k_cpu *cpu);

/* A routine rewritten in C, attached to the translated function of the same entry. */
typedef struct v2_native_rewrite v2_native_rewrite;
struct v2r_routine;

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
    uint32_t link_base; /* listing address of the first byte of the text */
    const uint32_t *function_entries; /* listing address of each function's entry */
    v2_native_rewrite **rewrites;     /* per function: the rewrite attached, or NULL */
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

/*
 * What the comparisons of rewritten routines may access outside main memory:
 * is_memory(context, address, write) is true where the bus behaves as plain
 * memory (see v2_machine_is_memory). Without it, nothing outside main memory.
 */
typedef bool (*v2_native_memory_fn)(void *context, uint32_t address, bool write);
void v2_native_set_memory_map(v2_native *n, v2_native_memory_fn is_memory, void *context);

/* How a device register behaves when written (v2_native_shadow.register_kind). */
enum {
    V2_NATIVE_REGISTER,         /* a read does not give back what was written */
    V2_NATIVE_REGISTER_STORED,  /* a read gives back what was written last */
    V2_NATIVE_REGISTER_MAPPING, /* it changes how the memories outside main memory behave */
    V2_NATIVE_REGISTER_SEPARATE /* reads and writes reach different registers (status, data) */
};

/* A system call made in a comparison: what it was and the registers it takes. */
typedef struct v2_native_call {
    uint32_t service; /* names the call (the system software's numbering); 0: not a call */
    uint16_t inputs;  /* registers it takes: bit n for Dn, bit 8 + n for An (n < 7) */
} v2_native_call;

/*
 * What the comparisons of rewritten routines may do with the devices and the
 * system software, beyond plain memory (every member but context optional):
 *  - read_register: what a read of the register at address (size 1 or 2)
 *    would give now, without side effects;
 *  - register_kind: V2_NATIVE_REGISTER... for a register written (the write
 *    itself is noted, not made);
 *  - system_call: the CPU reached pc in the system software's code (the hook
 *    range of the CPU); completes the call on cpu (registers, stack, pc) as
 *    the system would, with none of its other effects, and describes it in
 *    call. False when the call cannot be completed so;
 *  - frame_register, frame_bits: the byte register a program polls to wait
 *    for the frame (the MFP's input port) and its bits that follow the frame
 *    (vertical display). Nothing runs between two reads in a comparison:
 *    there, these bits change at each read (the first read gives them as
 *    they are), so that a wait for the display then for the blank ends; each
 *    read is compared, in order, with the device writes. 0: none;
 *  - frame_handler: the handler the frame interrupt calls now (the system's
 *    call numbered frame_service installs another, A1, or takes it away, A1
 *    = 0), 0 for none. Nothing interrupts a comparison; but when the code
 *    waits doing nothing (a loop that comes back to the very same state
 *    without writing, reading a device or calling the system), the handler
 *    is run once, as the interrupt would run it, and so on each time; a
 *    rewrite that waits does the same (v2r_wait_for_frame_interrupt);
 *  - text_memory: a memory (text_size bytes seen from text_base) where a
 *    write lands as two word registers say (text_control, text_mask: which
 *    planes at once, which bits kept). Writes of these registers are then
 *    noted as any other (and read back), not skipped, and the comparison's
 *    writes to that memory land as text_targets says (the planes reached,
 *    offsets from text_base, and the bits changed) with the values the
 *    comparison wrote to them, else those they had before it. NULL: writing
 *    these registers skips the comparison;
 *  - run_begins: called as each run of a comparison begins (the system
 *    software keeps for the runs a state of its own: the console's cursor).
 */
typedef struct v2_native_shadow {
    void *context;
    v2_native_memory_fn is_memory;
    uint16_t (*read_register)(void *context, uint32_t address, unsigned size);
    unsigned (*register_kind)(void *context, uint32_t address);
    bool (*system_call)(void *context, v2_m68k_cpu *cpu, uint32_t pc, v2_native_call *call);
    uint32_t frame_register;
    uint8_t frame_bits;
    uint32_t (*frame_handler)(void *context);
    uint32_t frame_service;
    uint8_t *text_memory;
    uint32_t text_base;
    uint32_t text_size;
    uint32_t text_control;
    uint32_t text_mask;
    unsigned (*text_targets)(uint32_t offset, uint16_t control, uint16_t mask, uint16_t lanes,
                             uint32_t planes[4], uint16_t *bits);
    void (*run_begins)(void *context);
} v2_native_shadow;
void v2_native_set_shadow(v2_native *n, const v2_native_shadow *shadow);

/*
 * Attaches the rewritten routines to the translated functions of the same
 * entries, in the modules built in (process-wide: one runtime at a time).
 * Returns how many were attached; the others are logged. Not with the
 * comparison mode above.
 */
size_t v2_native_attach_rewrites(v2_native *n, const struct v2r_routine *routines, size_t count);
/*
 * Probes, a means to compare the rewrites of routines the game does not call
 * (a set piece no script chooses, an error path) or that cannot be attached
 * (a routine that loops back to its first instruction): after the rewrites
 * are attached, each routine of a module that has not been called yet is
 * compared, as if called, from the state of the game at a few of the entries
 * of the module's attached routines (the 200th, 5 000th, 100 000th and
 * 1 000 000th), a return address pushed for it, until a probe of it is
 * identical (its cycle budget cut down). As every comparison, a probe is
 * undone: the game is the same with or without. `extra` are rewrites
 * compared by probes only (never attached). Returns how many of them were
 * found.
 */
size_t v2_native_probe_rewrites(v2_native *n, const struct v2r_routine *extra, size_t count);
/* Comparisons of rewritten routines: identical, different, skipped. */
void v2_native_rewrite_counts(const v2_native *n, uint64_t *identical, uint64_t *differed,
                              uint64_t *skipped);
/*
 * From now on the attached rewrites run in place of the translated code (see
 * native/rewrite.h), each one compared with it first when compared is set
 * (the game is then the rewrites', each routine still checked). Not with the
 * probes. False when there are no rewrites.
 */
bool v2_native_run_rewrites(v2_native *n, bool compared);
/*
 * Instant loading (see v2r_loading_begin in native/rewrite.h): while the
 * rewrites run, what they load takes no time, and they may leave out what
 * only shows that the game loads. Off by default (the game as it is).
 */
void v2_native_set_instant_loading(v2_native *n, bool on);
/*
 * The return address a system call stacked, as the game's code would have
 * it: while the rewrites run, a resume address of the runtime stands for the
 * place in the routine the rewrite said (v2r_site), else for the routine's
 * entry; any other is unchanged.
 */
uint32_t v2_native_return_site(const v2_native *n, uint32_t address);

/*
 * States of the game (native/rewrite.h, v2r_safe_point): while the rewrites
 * run, fn(context) is called at each safe point where every routine under way
 * can be taken up again by one of the resumes given (they must outlive the
 * runtime); NULL: no states.
 */
struct v2r_resume;
typedef void (*v2_native_safe_point_fn)(void *context);
void v2_native_set_safe_point(v2_native *n, v2_native_safe_point_fn fn, void *context,
                              const struct v2r_resume *resumes, size_t count);

/*
 * The native code's state: the modules active, and, while the rewrites run,
 * the routines under way (it can only be taken from the function called at a
 * safe point). Read back over a native code made for the same CPU, after the
 * machine's state (the routines under way then go on from where they were as
 * the CPU reaches them). False when it cannot be taken or read, why saying so.
 */
bool v2_native_save_state(const v2_native *n, v2_blob *b, const char **why);
bool v2_native_load_state(v2_native *n, v2_blob_reader *r, const char **why);

/* Logs what ran natively, module by module, and the comparisons made. */
void v2_native_log_summary(const v2_native *n);

#endif
