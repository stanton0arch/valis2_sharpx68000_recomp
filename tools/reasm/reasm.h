/*
 * valis2_reasm: rebuilds the game's programs from the sources written by
 * valis2_disasm, with vasm, and checks them against the originals.
 */
#ifndef V2_TOOLS_REASM_REASM_H
#define V2_TOOLS_REASM_REASM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Options given to vasm for every source. */
#define REASM_VASM_COMMON "-quiet", "-no-opt", "-m68000", "-x"

/*
 * Runs vasm on source, writing output and, in messages, what vasm prints.
 * format_args are the output format options (NULL-terminated). Each line vasm
 * prints is logged; *message_lines counts them. Returns false when vasm cannot
 * be started or fails.
 */
bool reasm_assemble(const char *vasm, const char *source, const char *output,
                    const char *messages, const char *const *format_args,
                    unsigned *message_lines);

/*
 * Instruction set check: every canonical 68000 encoding the decoder accepts,
 * with three patterns of extension words, is written as Motorola text and
 * assembled back with vasm, in dir. Returns true when vasm gives back every
 * encoding; *instructions is the number of encodings checked.
 */
bool selftest_run(const char *vasm, const char *dir, unsigned *instructions);

#endif
