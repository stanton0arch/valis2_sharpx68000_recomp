/*
 * The game's code rewritten in C, routine by routine.
 *
 * Each rewritten routine is checked against the translated code of the same
 * routine every time the game enters it (see native/rewrite.h); the
 * translated code keeps running. The rewrites are grouped by what they do,
 * one source file each, and a routine the game carries several copies of
 * (one per program) is written once, with a table of what each copy works on.
 */
#ifndef V2_VALIS2_VALIS2_H
#define V2_VALIS2_VALIS2_H

#include <stddef.h>

#include "native/rewrite.h"

/* Every rewritten routine (count of them in *count), for v2_native_attach_rewrites(). */
const v2r_routine *v2_valis2_routines(size_t *count);

/*
 * The rewrites that cannot be attached (routines that loop back to their
 * first instruction, each turn of the loop would count as a call), compared
 * by probes only, for v2_native_probe_rewrites().
 */
const v2r_routine *v2_valis2_probe_routines(size_t *count);

#endif
