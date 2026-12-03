/*
 * How Yuko plays in the acts: as the game makes her (classic), or enhanced.
 * The program chooses, and may change its mind at any time (from its menu,
 * during a game): the change applies from the next frame, Yuko then on the
 * ground or falling.
 *
 * Enhanced:
 *  - the jumps (jump.h);
 *  - the enemies: what is left of one killed (an explosion) is no ground any
 *    more, and a live one carries Yuko only when she comes down onto it in
 *    the air (her feet at most GAMEPLAY_ENEMY_TOP dots into its top), then as
 *    long as she stands on it: a touch from the side, from below, or walking
 *    into one whose top is at her feet, no longer throws her up and back (it
 *    hurts her as in the game, unless her sword hits first). The platforms
 *    (objects of flag A8) and the blocks (flag B4) stay as the game has them;
 *  - the camera (camera.h): more in sight ahead of her and, as she falls,
 *    below her; in the scenes that scroll on their own, the game's;
 *  - the flying enemies (flight.h): they glide and turn round instead of
 *    leaping by hops and turning square, the swoopers of act 6 at one speed,
 *    the pursuers slower and turning by degrees; their scripts run as the
 *    game has them. The bosses stay as they are.
 *
 * It is made by the rewritten routines of Yuko and the objects (her commands,
 * her move, her script's steps, the solid objects, the act's frame: no
 * slowdown while she is in the air, nor while the camera slides; an enemy's
 * frame), only while they run in place of the translated code and, for Yuko
 * and the camera, only in the scenes with a gravity: compared with the
 * translated code, and in the scenes where Yuko floats, she plays as the game
 * makes her.
 *
 * The setting, Yuko's body, the camera's state and the flyers' are kept by
 * the program beside the machine, as the phase (phase.h).
 */
#ifndef V2_VALIS2_GAMEPLAY_H
#define V2_VALIS2_GAMEPLAY_H

#include <stdbool.h>

#include "base/blob.h"
#include "native/rewrite.h"
#include "valis2/camera.h"
#include "valis2/jump.h"

enum {
    GAMEPLAY_ENEMY_TOP = 8 /* the dots her feet may be into an enemy's top as she comes onto it */
};

/* The program's choice (classic by default); setting it puts Yuko's body back on the ground. */
void v2_gameplay_set_enhanced(bool on);
bool v2_gameplay_enhanced(void);
/*
 * Yuko's body, the camera's and the flyers' state (not the choice of
 * gameplay), for a state of the game.
 */
void v2_gameplay_save_state(v2_blob *b);
bool v2_gameplay_load_state(v2_blob_reader *r);

/* For the rewrites: true when the enhanced jumps move Yuko now (running, chosen, a gravity). */
bool gameplay_enhanced(v2r_ctx *r);

/* True when the enhanced jumps move Yuko now and she is in the air. */
bool gameplay_airborne(v2r_ctx *r);

/* Yuko's body in the air. */
v2_jump_body *gameplay_body(void);

/*
 * Whether an enemy may carry Yuko now: she comes down in the air, or an enemy
 * carried her in this frame of the act or the one before.
 */
bool gameplay_enemy_may_carry(void);

/* An enemy carries her (lifted onto it). */
void gameplay_enemy_carries(void);

/* A scene starts: Yuko on the ground, the camera with the game's margins, no flyer. */
void gameplay_reset(void);

/*
 * An enemy (its fields at FIELDS) has just run its move of the frame
 * (object_move: D0, D1 the dots of its hop when it was due). When the
 * enhanced gameplay is chosen and the rewrites run, and it is one of the
 * flyers (flight.h), its place moved by its flight's dots instead.
 */
void gameplay_enemy_moved(v2r_ctx *r, uint32_t fields);

/* An object put in the slot at SLOT: a flight of its own. */
void gameplay_object_spawned(uint32_t slot);

/*
 * A frame of the act starts. The camera: the game's margins put back when the
 * enhanced gameplay no longer moves Yuko (the setting changed, a scene
 * without gravity). Returns true when a margin slid at the frame before: the
 * screen follows it in this frame, which is then to be made in no time.
 */
bool gameplay_act_frame(v2r_ctx *r);

/*
 * Yuko's own move of the frame (her action's move, not a push of a solid
 * object), when the enhanced gameplay moves her: from gameplay_move_begin to
 * gameplay_move_end, gameplay_before_push (called just before she pushes the
 * screen, scroll_pushed_by_yuko) moves the margins by what she moved.
 * Elsewhere gameplay_before_push does nothing.
 */
void gameplay_move_begin(v2r_ctx *r);
void gameplay_move_end(void);
void gameplay_before_push(v2r_ctx *r);

/*
 * A step of an action of the script running, when it is to be left out: the
 * crouch a jump starts with (its steps before the first move), the frames of
 * its animation counted as they would have been. Returns true when it was
 * left out (the next step is then due), false when it is to run.
 */
bool gameplay_skips_step(v2r_ctx *r);

#endif
