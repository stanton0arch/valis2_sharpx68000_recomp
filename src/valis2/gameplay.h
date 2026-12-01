/*
 * How Yuko moves in the acts: as the game makes her (classic), or with the
 * enhanced jumps (jump.h). The program chooses, and may change its mind at
 * any time (from its menu, during a game): the change applies from the next
 * frame, Yuko then on the ground or falling.
 *
 * The enhanced jumps are made by the rewritten routines of Yuko (her
 * commands, her move, her script's steps, the act's frame: no slowdown while
 * she is in the air), only while they run in place of
 * the translated code and only in the scenes with a gravity: compared with
 * the translated code, and in the scenes where Yuko floats, she moves as the
 * game makes her.
 *
 * The setting and Yuko's body are kept by the program beside the machine, as
 * the phase (phase.h).
 */
#ifndef V2_VALIS2_GAMEPLAY_H
#define V2_VALIS2_GAMEPLAY_H

#include <stdbool.h>

#include "native/rewrite.h"
#include "valis2/jump.h"

/* The program's choice (classic by default); setting it puts Yuko's body back on the ground. */
void v2_gameplay_set_enhanced(bool on);
bool v2_gameplay_enhanced(void);

/* For the rewrites: true when the enhanced jumps move Yuko now (running, chosen, a gravity). */
bool gameplay_enhanced(v2r_ctx *r);

/* True when the enhanced jumps move Yuko now and she is in the air. */
bool gameplay_airborne(v2r_ctx *r);

/* Yuko's body in the air. */
v2_jump_body *gameplay_body(void);

/* A scene starts: Yuko on the ground. */
void gameplay_reset(void);

/*
 * A step of an action of the script running, when it is to be left out: the
 * crouch a jump starts with (its steps before the first move), the frames of
 * its animation counted as they would have been. Returns true when it was
 * left out (the next step is then due), false when it is to run.
 */
bool gameplay_skips_step(v2r_ctx *r);

#endif
