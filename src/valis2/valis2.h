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

#include <stdbool.h>
#include <stddef.h>

#include "base/blob.h"
#include "native/rewrite.h"

/* Every rewritten routine (count of them in *count), for v2_native_attach_rewrites(). */
const v2r_routine *v2_valis2_routines(size_t *count);

/*
 * The rewrites that cannot be attached (routines that loop back to their
 * first instruction, each turn of the loop would count as a call), compared
 * by probes only, for v2_native_probe_rewrites().
 */
const v2r_routine *v2_valis2_probe_routines(size_t *count);

/*
 * The points where the rewritten routines can be taken up again from a state
 * of the game (native/rewrite.h), for v2_native_set_safe_point(): the act's
 * frame loop at the start of each frame (its safe point), the main program
 * waiting for it, the boot program waiting for the main program to end.
 */
const v2r_resume *v2_valis2_resumes(size_t *count);

/*
 * What the rewritten routines keep beside the machine, for a state of the
 * game: Yuko's body in the air and the camera of the enhanced gameplay (not
 * the choice of gameplay, which is the program's), the phase, the writers of
 * the language's scripts. (What only lives within a cutscene or a visual
 * scene is not kept: a state is taken in the action.)
 */
bool v2_valis2_save_state(v2_blob *b);
bool v2_valis2_load_state(v2_blob_reader *r);

/* text.c: the writers of the language's scripts chosen (GLANG's, VAL1's), for the above. */
void v2_text_save_state(v2_blob *b);
void v2_text_load_state(v2_blob_reader *r);

#endif
