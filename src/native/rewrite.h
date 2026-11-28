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
 *    scratch (changed by the routine, read by no caller), and the condition
 *    codes when the rewrite declares them a result;
 *  - every byte of main memory and every word of video memory either of them
 *    wrote, except the routine's own pushes below its return address (saved
 *    registers, return addresses of the routines it calls).
 * Then the routine runs as usual. The game is thus exactly the same with or
 * without rewrites: the comparisons only tell, call after call, whether each
 * rewrite is faithful.
 *
 * A comparison is skipped (and counted) when the translated routine does
 * something that cannot be run alone or undone: an exception or a system
 * call, an access to a device register (anything but main memory and the
 * memories v2_native_set_memory_map allows), a change of the status
 * register's system byte, a jump to code that is not translated or that the
 * system software watches, or more cycles than its budget. A rewrite that
 * reaches what it cannot do (a device register, a word at an odd address)
 * is skipped the same way.
 *
 * Addresses: a routine is named by its program and its entry as numbered in
 * the listings; v2r_address() turns the listing addresses of a relocatable
 * program (VBOOT, SND_XDRV) into those it runs at.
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
} v2r_routine;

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

/* Memory, big-endian, addresses on 24 bits; words and longs at even addresses. */
uint8_t v2r_rd8(v2r_ctx *r, uint32_t address);
uint16_t v2r_rd16(v2r_ctx *r, uint32_t address);
uint32_t v2r_rd32(v2r_ctx *r, uint32_t address);
void v2r_wr8(v2r_ctx *r, uint32_t address, uint8_t value);
void v2r_wr16(v2r_ctx *r, uint32_t address, uint16_t value);
void v2r_wr32(v2r_ctx *r, uint32_t address, uint32_t value);

#endif
