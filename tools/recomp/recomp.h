/*
 * valis2_recomp: static recompilation of the game's 68000 programs into C.
 *
 * Input: the static analysis of valis2_disasm (with its hints, and execution
 * traces for code the analysis did not reach). Output: C sources for the
 * native executable (see src/native/native.h for what the code must do), or
 * the instruction corpus of the unit test that compares the generated code
 * with the interpreter.
 *
 * A program becomes a module. Its instructions are split into functions: a
 * function starts at every routine entry the analysis found (call targets,
 * handlers, table entries, the program start) and holds the instructions its
 * entry reaches without passing through another entry; an instruction reached
 * from two entries starts a function of its own. Every instruction of a
 * function is a label the function can be entered at.
 */
#ifndef V2_TOOLS_RECOMP_RECOMP_H
#define V2_TOOLS_RECOMP_RECOMP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "m68k/m68k.h"

enum { RC_NAME_CAPACITY = 16, RC_MAX_VOLATILE = 16 };

#define RC_NO_FUNCTION UINT32_MAX /* rc_insn.function of an instruction outside every function */

typedef struct rc_insn {
    uint32_t pc;       /* address as in the listings */
    v2_m68k_insn insn; /* decoded at pc */
    uint32_t function; /* owning function, RC_NO_FUNCTION when left to the interpreter */
    bool watch;        /* an address the system software may watch */
    bool interpreted;  /* not translated (the run loop interprets it) */
} rc_insn;

typedef struct rc_function {
    uint32_t entry;   /* listing address */
    uint32_t low;     /* lowest instruction address */
    size_t *members;  /* instruction indices, in address order */
    size_t count;
} rc_function;

typedef struct rc_range {
    uint32_t start;
    uint32_t end;
} rc_range;

typedef struct rc_module {
    char name[RC_NAME_CAPACITY];
    bool relocatable;     /* .X program: its addresses are relative to where it is loaded */
    uint32_t link_base;   /* listing address of the first byte of the text */
    uint32_t prologue;    /* bytes of code before the text (.Z header) */
    uint32_t text_size;
    uint32_t data_size;
    uint32_t span;        /* prologue + text */
    const uint8_t *image; /* span bytes, from link_base - prologue */
    /* Relocation marks of the text (.X): one byte per text byte, 4 where a relocated long
       starts, 2 where a relocated word starts, else 0. NULL without relocations. */
    const uint8_t *relocs;
    rc_range volatiles[RC_MAX_VOLATILE];
    size_t volatile_count;
    rc_insn *insns; /* by address */
    size_t insn_count;
    size_t insn_capacity;
    long *index;    /* per word of the span: instruction index starting there, or -1 */
    rc_function *functions;
    size_t function_count;
    uint32_t file_crc;
    uint32_t file_size;
} rc_module;

/* ---- program.c */

/* Adds an instruction (in address order is not required). False when out of memory. */
bool rc_add_insn(rc_module *m, uint32_t pc, const v2_m68k_insn *insn);
/*
 * Sorts the instructions, builds the word index, marks the watched ones and
 * those left to the interpreter, and splits the code into functions starting
 * at the given entries (plus whatever needs one). False when out of memory.
 */
bool rc_finish(rc_module *m, const uint32_t *entries, size_t entry_count,
               const uint32_t *watched, size_t watched_count);
void rc_free(rc_module *m);

/* Instruction starting at a listing address, or NULL. */
const rc_insn *rc_insn_at(const rc_module *m, uint32_t pc);
/* True when the word at pc is rewritten by the program as it runs. */
bool rc_is_volatile(const rc_module *m, uint32_t pc);
/* Relocation mark (0, 2 or 4) of the text byte at a listing address. */
unsigned rc_reloc_at(const rc_module *m, uint32_t pc);

/* Writes the module's C sources: functions spread over chunk files, and its tables. */
typedef struct rc_output {
    FILE **chunks;     /* function bodies, assigned in turn by size */
    size_t chunk_count;
    size_t *chunk_size; /* instructions written to each */
    FILE *header;      /* prototypes and base variables */
    FILE *tables;      /* entry tables and module descriptors */
} rc_output;

void rc_write_module(const rc_module *m, rc_output *out);

/* ---- emit.c */

/* Name of a function ("v2n_VAL1_0801A2"). */
void rc_function_name(const rc_module *m, size_t function, char *out, size_t capacity);
/* C expression of the runtime address of a listing address of the module. */
void rc_address(const rc_module *m, uint32_t pc, char *out, size_t capacity);
/* C expression of the text address of the module. */
void rc_base(const rc_module *m, char *out, size_t capacity);
/* Writes the C function. */
void rc_emit_function(FILE *out, const rc_module *m, size_t function);
/* Why an instruction cannot be translated, or NULL when it can. */
const char *rc_untranslatable(const rc_module *m, const rc_insn *ri);

/* ---- corpus.c */

/*
 * Writes the instruction corpus of the unit test: count pseudo-random valid
 * instructions (every mnemonic, size and addressing mode combination at least
 * once), their bytes, and their native code as a module "CORPUS" at $1000.
 */
bool rc_write_corpus(const char *path, unsigned count, uint32_t seed);

#endif
