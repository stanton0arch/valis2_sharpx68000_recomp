/*
 * The ending: the overlay ENDING, loaded by VAL1 at $8000 after the last act.
 *
 * It plays the ending scenes from a script of its own (E_PACHI.ADT: pairs of
 * an instant, in steps of three frames, and a command), with pictures in 256
 * colours, a mouth or rectangles of animation, palettes faded, then the cast
 * over a scrolling picture, and last the screen of the contest with a ticker
 * of text that runs for ever. It carries copies of the game's sound driver,
 * of the disk reader of the overlays and of parts of the visual scenes'
 * player (ending.c reuses their rewrites).
 */
#ifndef V2_VALIS2_ENDING_H
#define V2_VALIS2_ENDING_H

#include <stddef.h>

#include "native/rewrite.h"

/* The routines rewritten in ending.c, attached to the translated code. */
extern const v2r_routine v2_ending_table[];
extern const size_t v2_ending_table_count;

/*
 * Rewrites that cannot be attached (they loop back to their first
 * instruction): compared only from live states of the game, when probes are
 * asked for.
 */
extern const v2r_routine v2_ending_probes[];
extern const size_t v2_ending_probes_count;

#endif
