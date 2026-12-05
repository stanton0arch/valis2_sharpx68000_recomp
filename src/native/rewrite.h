/*
 * Routines of the game rewritten in C, compared with the translated code.
 *
 * A rewritten routine is a C function that does what one of the game's
 * routines does, from its entry to the rts that leaves it: it takes its
 * arguments from the registers and from memory, writes memory, and leaves
 * the registers as the routine does. It is written to be read (names, types,
 * comments), not to mimic the instructions: it counts no cycles and leaves
 * nothing on the stack.
 *
 * The translated code stays the code that runs. Each time a routine that has
 * a rewrite is entered, the runtime first runs, from that very state, the
 * translated routine up to its return and then the rewrite, each one alone
 * (no interrupt) and undone afterwards, and compares what they did:
 *  - the data and address registers, except those the rewrite declares
 *    scratch (changed by the routine, read by no caller), the condition
 *    codes when the rewrite declares them a result, the stack pointers and
 *    the status register's system byte;
 *  - every byte of main memory and every word of video memory either of them
 *    wrote, except what lies below the stack pointers the routine started
 *    with (its pushes: saved registers, return addresses, exception frames)
 *    and the exception frames either pushed elsewhere (on the system's stack,
 *    after going back to user mode);
 *  - in order, the device register writes, the reads of the frame register
 *    (below) and the system calls of each, a system call with the registers
 *    it takes.
 * Then the routine runs as usual. The game is thus exactly the same with or
 * without rewrites: the comparisons only tell, call after call, whether each
 * rewrite is faithful.
 *
 * What the runs may do (v2_native_set_shadow tells the runtime about the
 * machine and the system software):
 *  - read and write main memory, and the memories outside it that behave as
 *    memory (video memory, palettes, sprites); text VRAM written to several
 *    planes at once or through its bit mask (CRTC R21, R23, themselves
 *    written in the run and noted) lands as it would;
 *  - write device registers: each write is noted, not made; a later read of
 *    a register whose reads give back what was written gets the value noted
 *    (where reads reach another register, a status, they read that one);
 *  - read device registers: the value the register holds, without the side
 *    effects of a read;
 *  - wait for the frame: nothing runs between two reads, so the bit that
 *    tells the display from the blank (MFP input port, bit 4) changes at
 *    each read of it, the first read giving it as it is; a wait for the
 *    display then for the blank thus ends after a read or two, and the
 *    rewrite must read it as the routine does (each read is compared);
 *  - TRAP into translated code (the sound driver, say), back with RTE;
 *  - call the system software for what it can do without effect (switching
 *    to supervisor mode, reading the keys, the font address...): the call is
 *    completed as the system would, its effects (if any) not made; a disk
 *    read is made at once, its data written through the run's own bus (so
 *    noted, compared and undone), and so is the text the console prints
 *    (each run starting from the system's cursor and colour).
 * A comparison is skipped (and counted) when the translated routine goes
 * further: another exception or system call, a register that changes how
 * video memory behaves, a register read back after a write when its reads
 * do not give back what was written, a jump to code that is not translated
 * or that the system software watches, a stop, or more cycles than its
 * budget. A rewrite that reaches what it cannot do is skipped the same way.
 *
 * A rewrite may itself call translated code (v2r_call, v2r_trap): routines
 * not rewritten yet, the sound driver, the system software; what that code
 * does is the rewrite's doing and is compared as such.
 *
 * A routine is usually a subroutine, left by RTS. An exception handler (an
 * interrupt or a TRAP: v2r_routine.handler) is left by RTE instead: the
 * translated handler runs up to the return to the code it interrupted, and
 * the runtime makes that return after the rewrite (the frame popped, SR and
 * the stack as they were). Its status register is compared whole.
 *
 * Nothing interrupts a run alone: a routine that waits for an interrupt to
 * change memory (a counter, a flag) would wait for ever. The translated one
 * is cut short by its cycle budget; a rewrite says so (v2r_wait_for_interrupt)
 * instead of looping, and the comparison is skipped. The frame interrupt
 * (IOCS _VDISPST) is the exception: when its handler is installed (before
 * the call, or by the routine itself) and the translated routine waits doing
 * nothing (a loop that comes back to the very same state, registers included,
 * without writing or reading a device), the handler is run once, as the
 * interrupt would run it, each time; a rewrite waiting for it says so
 * (v2r_wait_for_frame_interrupt) each time its condition is not met, and
 * gets it the same way. Both thus wait for as many frame interrupts.
 *
 * Addresses: a routine is named by its program and its entry as numbered in
 * the listings; v2r_address() turns the listing addresses of a relocatable
 * program (VBOOT, SND_XDRV) into those it runs at.
 *
 * Running in place of the translated code (v2_native_run_rewrites): each
 * routine entered from the translated code runs its rewrite instead, on a
 * stack of its own (a fiber), the RTS (or RTE) made for it afterwards; what
 * it calls in C runs there too. Its accesses go through the machine's bus as
 * the CPU's do, and take time, as the translated routines take it on average
 * (RUN_SEQUENTIAL_CYCLES in rewrite.c; v2r_access_cost for the routines that
 * differ much from the average); at the end of each slice of time the
 * rewrite hands the thread back to the run loop, which takes the interrupts
 * due and lets the devices go on, and resumes it (the CPU's PC on a resume
 * address of the runtime in the meantime, as an interrupt stacks it). So:
 *  - a wait (v2r_wait_for_interrupt, v2r_wait_for_frame_interrupt) idles to
 *    the end of the slice, and the loop around it goes on as the routine's;
 *  - a busy wait, a loop that only lets time pass, must say how long it takes
 *    (v2r_delay), to the cycle as the routine's own instructions take it;
 *  - translated code called (v2r_call, v2r_trap, v2r_iocs) runs from the run
 *    loop, interrupts and all, and comes back to the rewrite at its return;
 *  - where the system software watches the game's code (the CPU calls it
 *    before the instruction there runs, see hle_watch.h), the rewrite says
 *    when it gets there (v2r_watch); where the system recognises a call by
 *    its return address, the rewrite says which (v2r_site).
 * The game then no longer runs to the cycle as with the translated code: it
 * is the same game, at much the same pace.
 */
#ifndef V2_NATIVE_REWRITE_H
#define V2_NATIVE_REWRITE_H

#include <stdbool.h>
#include <stdint.h>

/* Registers of v2r_routine.scratch. */
enum {
    V2R_D0 = 1u << 0,
    V2R_D1 = 1u << 1,
    V2R_D2 = 1u << 2,
    V2R_D3 = 1u << 3,
    V2R_D4 = 1u << 4,
    V2R_D5 = 1u << 5,
    V2R_D6 = 1u << 6,
    V2R_D7 = 1u << 7,
    V2R_A0 = 1u << 8,
    V2R_A1 = 1u << 9,
    V2R_A2 = 1u << 10,
    V2R_A3 = 1u << 11,
    V2R_A4 = 1u << 12,
    V2R_A5 = 1u << 13,
    V2R_A6 = 1u << 14
};

/* Condition code bits (v2r_set_flags). */
enum { V2R_C = 0x01, V2R_V = 0x02, V2R_Z = 0x04, V2R_N = 0x08, V2R_X = 0x10 };

/* Cycles the translated routine may take when compared, unless the routine sets its own. */
enum { V2R_BUDGET = 20000000 };

/* What a rewrite runs with: the registers, memory, its routine's data. */
typedef struct v2r_ctx v2r_ctx;

typedef struct v2r_routine {
    const char *module; /* program, as in the listings ("VAL1", "ACT3"...) */
    uint32_t entry;     /* listing address of the routine's first instruction */
    void (*run)(v2r_ctx *r);
    const char *name; /* for the log */
    const void *data; /* what this copy of the routine works on (v2r_data) */
    uint16_t scratch; /* V2R_D0...: registers it changes that no caller reads */
    bool flags;       /* the condition codes are a result */
    uint32_t budget;  /* cycles allowed to the translated routine, 0 for V2R_BUDGET */
    bool handler;     /* an exception handler (interrupt, TRAP), left by RTE */
    bool run_only;    /* attached only while the rewrites run (see below) */
} v2r_routine;

/*
 * A routine that loops back to its first instruction (a wait, a read tried
 * again until it works) cannot be compared at each call while the translated
 * code runs: each turn would enter it again, as a call of its own. Such a
 * rewrite is marked run_only: with --rewrites check (and probe) it is left
 * out, the routine compared as part of its callers; while the rewrites run,
 * it runs in place of the translated routine like any other (compared first
 * with run-check, its translated turns then made within the comparison).
 * A routine made of DOS calls is marked so too: neither it nor its rewrite
 * can be compared (v2r_dos), and left out of the comparisons it keeps them
 * as they were.
 */

/* The data of the routine's entry in its table. */
const void *v2r_data(const v2r_ctx *r);
/* Where a listing address of the routine's program is now (unchanged outside the program). */
uint32_t v2r_address(const v2r_ctx *r, uint32_t listing);

/* Registers: n from 0 to 7 (A7, the stack pointer, belongs to the runtime). */
uint32_t v2r_d(const v2r_ctx *r, unsigned n);
uint32_t v2r_a(const v2r_ctx *r, unsigned n);
void v2r_set_d(v2r_ctx *r, unsigned n, uint32_t value);
void v2r_set_d16(v2r_ctx *r, unsigned n, uint16_t value); /* low word, as a .w operation */
void v2r_set_d8(v2r_ctx *r, unsigned n, uint8_t value);   /* low byte, as a .b operation */
void v2r_set_a(v2r_ctx *r, unsigned n, uint32_t value);   /* n from 0 to 6 */
void v2r_set_flags(v2r_ctx *r, unsigned ccr);             /* V2R_C..., X included */

/* The status register; written as MOVE to SR does (the stack pointers switched when S changes). */
uint16_t v2r_sr(const v2r_ctx *r);
void v2r_set_sr(v2r_ctx *r, uint16_t sr);

/* Waits for an interrupt (to change a flag, a counter): in a run alone, skips the comparison. */
void v2r_wait_for_interrupt(v2r_ctx *r);
/* Waits for the frame interrupt: in a run alone, its handler run once (skipped without one). */
void v2r_wait_for_frame_interrupt(v2r_ctx *r);
/*
 * A busy wait of so many cycles (a loop that only lets time pass), as the
 * routine's instructions take them: running, the time passes, interrupts and
 * all; compared, nothing (the cycles are counted for the time model).
 */
void v2r_delay(v2r_ctx *r, uint64_t cycles);
/*
 * The machine's time, in cycles of its CPU: running, the clock that every
 * access, delay and interrupt moves on (what a busy wait that looks at
 * something meanwhile takes off what is left of it); compared, 0.
 */
uint64_t v2r_cycles(const v2r_ctx *r);

/*
 * Running: main memory looked at aside from the game (what a rewrite keeps
 * track of for the program, not what its routine reads): no time, nothing
 * the time model remembers of the accesses, unlike an access in no time
 * (v2r_untimed_begin); 0 outside main memory, and compared.
 */
uint8_t v2r_peek8(const v2r_ctx *r, uint32_t address);
uint16_t v2r_peek16(const v2r_ctx *r, uint32_t address);
uint32_t v2r_peek32(const v2r_ctx *r, uint32_t address);
/*
 * What each memory access of the routine costs from now on, in cycles (its
 * instructions doing much more, or much less, between two accesses than
 * most: a decoder, a copy), 0 for the usual model; returns the cost it
 * replaces, to be put back when the routine returns. Running, the time the
 * accesses take; compared, counted for the time model.
 */
unsigned v2r_access_cost(v2r_ctx *r, unsigned cycles);
/*
 * Loading: files read, unpacked and made ready where they go, between two
 * parts of the game. With instant loading on (v2_native_set_instant_loading)
 * and the rewrites running, the memory accesses made between
 * v2r_loading_begin and v2r_loading_end (by this rewrite, the rewrites it
 * calls and any entered meanwhile) take no time: the game loads as on a
 * machine infinitely fast. Device registers still take their time (a wait for
 * the frame stays a wait), and so do busy waits (v2r_delay) and the system's
 * calls. The pair nests, and is forgotten when the routine returns; compared,
 * nothing changes.
 */
void v2r_loading_begin(v2r_ctx *r);
void v2r_loading_end(v2r_ctx *r);
/*
 * True while the rewrites run with instant loading on: the game may then
 * leave out what only shows that it loads (a window asking for a disk, a
 * notice that data is being read). Compared, false: the game as it is.
 */
bool v2r_instant_loading(const v2r_ctx *r);
/*
 * A stretch made in no time, whatever instant loading says (a part of the
 * game that would run late on the machine, when the program wants it on
 * time): as in a loading scope, the memory accesses made between
 * v2r_untimed_begin and v2r_untimed_end while the rewrites run take no
 * time; device registers, busy waits and the system's calls keep theirs.
 * The pair nests, and is forgotten when the routine returns; compared,
 * nothing changes.
 */
void v2r_untimed_begin(v2r_ctx *r);
void v2r_untimed_end(v2r_ctx *r);
/*
 * True while the routine runs in place of the translated code; false when it
 * is compared with it (the game as it is, whatever the program's settings).
 */
bool v2r_running(const v2r_ctx *r);
/*
 * The routine gets to a listing address the system software may watch (the
 * watcher is then called, as the CPU would before the instruction there);
 * compared, nothing.
 */
void v2r_watch(v2r_ctx *r, uint32_t listing);
/*
 * The listing address the next call of translated code or of the system
 * (v2r_call, v2r_trap, v2r_iocs) returns to in the routine: running, the
 * system software sees it as the return address (it recognises some of the
 * game's calls by where they are made); compared, nothing.
 */
void v2r_site(v2r_ctx *r, uint32_t listing);

/*
 * States of the game taken up again (v2_native_save_state, native/native.h).
 * A routine under way keeps on its fiber's C stack where it is and what its
 * locals hold, which no state can hold; but at some points of some routines
 * nothing more is needed than where they are, the game's memory and
 * registers holding the rest. Each such point has a v2r_resume: the routine,
 * the point (its safe point, or the translated code or DOS call it waits
 * for) and a function that runs the rest of the routine from there. A state
 * is taken at a safe point only, when every routine under way (the one at its
 * safe point, those waiting below it) has one.
 *
 * v2r_safe_point: the routine is at its safe point. While the rewrites run
 * and the program wants states (v2_native_set_safe_point), the program is
 * called there (the state as it is then: the PC on the routine's resume
 * address); compared, or when a routine under way cannot be taken up again,
 * nothing. It takes no time, and touches neither memory nor registers.
 */
void v2r_safe_point(v2r_ctx *r);

typedef enum v2r_resume_kind {
    V2R_RESUME_SAFE_POINT, /* the routine at its safe point (v2r_safe_point) */
    V2R_RESUME_CALL,       /* waiting for the translated code it called (v2r_call) */
    V2R_RESUME_DOS         /* waiting for the DOS call it made (v2r_dos) */
} v2r_resume_kind;

typedef struct v2r_resume {
    const char *module;
    uint32_t entry; /* the routine: the listing address of its first instruction */
    v2r_resume_kind kind;
    uint32_t at; /* CALL, DOS: the listing address given to v2r_call or v2r_dos; else 0 */
    /* The rest of the routine from there (after the call: as v2r_call or v2r_dos returns). */
    void (*run)(v2r_ctx *r);
} v2r_resume;

/* Memory, big-endian, addresses on 24 bits; words and longs at even addresses. */
uint8_t v2r_rd8(v2r_ctx *r, uint32_t address);
uint16_t v2r_rd16(v2r_ctx *r, uint32_t address);
uint32_t v2r_rd32(v2r_ctx *r, uint32_t address);
void v2r_wr8(v2r_ctx *r, uint32_t address, uint8_t value);
void v2r_wr16(v2r_ctx *r, uint32_t address, uint16_t value);
void v2r_wr32(v2r_ctx *r, uint32_t address, uint32_t value);

/*
 * Translated code called from a rewrite, with the registers as the rewrite
 * left them (and leaving them as that code does):
 *  - v2r_call: the routine at a listing address of the rewrite's program (or
 *    an absolute address), as JSR calls it, up to its RTS;
 *  - v2r_trap: TRAP #n, up to the RTE of its handler (the sound driver's
 *    TRAP #0, the system's TRAP #15...);
 *  - v2r_iocs: an IOCS call, D0 set to d0 first (all 32 bits, as the game
 *    sets them), then TRAP #15.
 */
void v2r_call(v2r_ctx *r, uint32_t listing);
void v2r_trap(v2r_ctx *r, unsigned n);
void v2r_iocs(v2r_ctx *r, uint32_t d0);

/*
 * The routine's stack, for what it hands the system on it (the arguments of
 * a DOS call): pushed as the routine pushes them, through the memory like
 * its own pushes, then dropped as it drops them. The stack pointer must be
 * back where the routine got it when the rewrite returns.
 */
void v2r_push16(v2r_ctx *r, uint16_t value);
void v2r_push32(v2r_ctx *r, uint32_t value);
void v2r_drop(v2r_ctx *r, uint32_t bytes);
/* A program's start that puts its stack pointer elsewhere (it ends through the DOS). */
void v2r_set_stack(v2r_ctx *r, uint32_t sp);

/*
 * A DOS call: the one whose line-F instruction lies at a listing address of
 * the routine's program (the system software reads its number there, as at
 * the game's own call, and the routine goes on after it), with its arguments
 * pushed on the stack (v2r_push16, v2r_push32); returns D0 as the call leaves
 * it. Running: the system software serves it as the game's own, a program it
 * starts (_EXEC) running to its end in the meantime; a call that ends the
 * program (_EXIT, _KEEPPR, _EXIT2) does not come back, the rewrite with it.
 * Compared: the comparison is skipped (a DOS call cannot be made without its
 * effects), as it is for the translated routine.
 */
uint32_t v2r_dos(v2r_ctx *r, uint32_t listing);

#endif
