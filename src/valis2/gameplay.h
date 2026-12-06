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
 *    (objects of flag A8) stay as the game has them;
 *  - the small flyers of act 5 that fire lasers (strikes.h): they fall at
 *    their third strike, and neither they nor their lasers hurt Yuko as she
 *    comes down onto them or stands on them;
 *  - the walls (walls.h): an enemy's shot ends as it meets one (Yuko's go on
 *    through them, as in the game); the blocks of act 3 that the explosive
 *    breaks (flag B4) are walls of the map for her, no longer solid objects
 *    that lift her onto them and slow the action down;
 *  - the camera (camera.h): more in sight ahead of her and, as she falls,
 *    below her; in the scenes that scroll on their own, the game's;
 *  - the flying enemies (flight.h): they glide and turn round instead of
 *    leaping by hops and turning square, the swoopers of act 6 at one speed,
 *    the pursuers slower and turning by degrees; they slow down as they come
 *    into sight, the darts of act 6 most of all; their scripts run as the game
 *    has them. The bosses stay as they are;
 *  - how the enemies come into sight (appear.h): made out of sight above and
 *    at the left too, kept a little past the edges of the screen, faded in
 *    when they show up in the middle of it; not in the scenes of a boss;
 *  - the pace: in the scenes of a boss, the act's frames are made in no time
 *    (the fight at the pace of the display, where the machine slows down as
 *    the boss, its parts and its shots fill the frame); everywhere, Yuko's
 *    health gauge drawn again in no time as a hit or an item changes it (the
 *    machine stops the action for up to 7 frames to draw it again, twice).
 *    What the game does in each frame is unchanged.
 *
 * It is made by the rewritten routines of Yuko and the objects (her commands,
 * her move, her script's steps, the solid objects, the act's frame: no
 * slowdown while she is in the air, nor while the camera slides, nor in a
 * boss's scene; her hurt and the items, for the gauge; an enemy's frame, the
 * objects found on the map; her tests of the map, for the blocks; her
 * attack key, her shots, their hits and an enemy's touch, for the flyers), only
 * while they run in place of the translated code and, for Yuko and the
 * camera, only in the scenes with a gravity: compared with the translated
 * code, and in the scenes where Yuko floats, she plays as the game makes her.
 *
 * The setting, Yuko's body, the camera's state, the flyers', the enemies' and
 * their shots' are kept by the program beside the machine, as the phase
 * (phase.h), and so is the opacity of the sprites of the enemies fading in,
 * for the display.
 */
#ifndef V2_VALIS2_GAMEPLAY_H
#define V2_VALIS2_GAMEPLAY_H

#include <stdbool.h>

#include "base/blob.h"
#include "native/rewrite.h"
#include "valis2/camera.h"
#include "valis2/jump.h"
#include "video/sprite_alpha.h"

enum {
    GAMEPLAY_ENEMY_TOP = 8 /* the dots her feet may be into an enemy's top as she comes onto it */
};

/* The program's choice (classic by default); setting it puts Yuko's body back on the ground. */
void v2_gameplay_set_enhanced(bool on);
bool v2_gameplay_enhanced(void);
/*
 * Yuko's body, the camera's, the flyers' and the enemies' state (not the
 * choice of gameplay), for a state of the game.
 */
void v2_gameplay_save_state(v2_blob *b);
bool v2_gameplay_load_state(v2_blob_reader *r);

/* The opacity of the sprites, for the display (video.h): those of the enemies fading in. */
const v2_sprite_alpha *v2_gameplay_sprite_alpha(void);

/* For the rewrites: true when the enhanced jumps move Yuko now (running, chosen, a gravity). */
bool gameplay_enhanced(v2r_ctx *r);

/* True when the enhanced jumps move Yuko now and she is in the air. */
bool gameplay_airborne(v2r_ctx *r);

/* Yuko's body in the air. */
v2_jump_body *gameplay_body(void);

/*
 * A jump starts (the speed sideways Yuko had kept), of the shape of the
 * game's jump of the moment (jump.h): that of its script for the jump on
 * the spot, in the bank of Yuko's scripts (read in no time).
 */
void gameplay_jump_start(v2r_ctx *r);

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

/*
 * An object put in the slot at SLOT: a flight of its own, come from the map
 * or not; the strikes of its parent (gameplay_child_spawn) or none; the
 * stroke of Yuko's it comes from (strikes.h): its parent's, else her last
 * (her shots are spawned during their stroke).
 */
void gameplay_object_spawned(uint32_t slot);

/* The objects spawned from gameplay_map_spawn(true) to (false) come from the map of the scene. */
void gameplay_map_spawn(bool on);

/*
 * The objects spawned from gameplay_child_spawn(FIELDS) to
 * gameplay_child_spawn(0) are children of the object whose fields are at
 * FIELDS: they take its strikes and its stroke (strikes.h).
 */
void gameplay_child_spawn(uint32_t fields);

/*
 * Whether the attack key is HELD as Yuko's action of the frame is chosen: a
 * new press is a new stroke (strikes.h).
 */
void gameplay_attack_key(bool held);

/*
 * The object whose fields are at FIELDS (one of Yuko's shots) has taken the
 * entry at ENTRY of the table of shots: the entry is of its stroke.
 */
void gameplay_shot_taken(uint32_t fields, uint32_t entry);

/*
 * An enemy (fields at FIELDS) hurt by a hit of Yuko's: the shot of the entry
 * at SHOT of the table of shots, else (SHOT 0) her sword or a magic by touch,
 * of her last stroke. When the enhanced gameplay is chosen and the rewrites
 * run, and it is one of the flyers that fall at their third strike
 * (strikes.h): the strike counted, and its health spent ($FFFF) at that one.
 * Its reads and its write take no time, and none is made otherwise.
 */
void gameplay_enemy_struck(v2r_ctx *r, uint32_t fields, uint32_t shot);

/*
 * True when the touch of an enemy (fields at FIELDS, its top at TOP on the
 * screen) does not hurt Yuko: the enhanced gameplay moves her, it is one of
 * the flyers of strikes.h or their lasers, and she comes down onto it or
 * stands on it (her feet at most GAMEPLAY_ENEMY_TOP dots into its top, as an
 * enemy may carry her: gameplay_enemy_may_carry). Its reads take no time, and
 * none is made when the enhanced gameplay is not chosen.
 */
bool gameplay_enemy_harmless(v2r_ctx *r, uint32_t fields, uint16_t top);

/*
 * True when the enemies come into sight as the enhanced gameplay has them
 * (appear.h): chosen, the rewrites running, a scene without a boss.
 */
bool gameplay_appear(v2r_ctx *r);

/*
 * True when the scanners of the map look beyond their blocks (appear.h): as
 * gameplay_appear, in a scene whose view follows Yuko. The enhanced view
 * shows less above her than the game's, the rows beyond make up for it; a
 * scene that scrolls on its own keeps the game's view and its blocks.
 */
bool gameplay_looks_beyond(v2r_ctx *r);

/*
 * True when the frames of the act are to be made in no time (from Yuko's
 * timers to the objects, the frame of a push too): the enhanced gameplay
 * chosen, the rewrites running, a scene of a boss (appear.h).
 */
bool gameplay_full_pace(v2r_ctx *r);

/*
 * True when Yuko's health gauge is to be drawn again in no time, as a hit or
 * an item changes her health (with the music that follows): the enhanced
 * gameplay chosen, the rewrites running.
 */
bool gameplay_quick_gauge(v2r_ctx *r);

/*
 * An enemy made from the map that the game removes as it leaves the screen
 * (fields at FIELDS, its place in V_SCREEN_X, V_SCREEN_Y): true when it is
 * kept (V_OFF_SCREEN cleared).
 */
bool gameplay_enemy_kept(v2r_ctx *r, uint32_t fields);

/*
 * An enemy's place of the frame is made (V_SCREEN_X, V_SCREEN_Y), just
 * before it is drawn and tested: whether it comes into sight, and how.
 */
void gameplay_enemy_placed(v2r_ctx *r, uint32_t fields);

/*
 * True when the enemy is kept out of sight past the game's limits, or is a
 * shot that met a wall: neither drawn nor tested.
 */
bool gameplay_enemy_hidden(uint32_t fields);

/*
 * An enemy's place of the frame is made (V_SCREEN_X, V_SCREEN_Y) and it
 * stays: when the enhanced gameplay is chosen and the rewrites run, and it is
 * an enemy's shot (walls.h), true when it meets a wall on its way (it ends,
 * neither drawn nor tested).
 */
bool gameplay_enemy_stopped(v2r_ctx *r, uint32_t fields);

/*
 * True when the object (fields at FIELDS) is a block of the act (flag B4)
 * that is a wall of the map for Yuko (walls.h), as the enhanced gameplay
 * moves her: the game then no longer tests it as a solid object. Its read
 * takes no time, and none is made otherwise.
 */
bool gameplay_block_object(v2r_ctx *r, uint32_t fields);

/* True when the point X, Y of the screen (Yuko's tests) is in a block of the act that is a wall. */
bool gameplay_block_wall(v2r_ctx *r, uint16_t x, uint16_t y);

/* The enemy's block drawn (its sprites end at V_SPRITE_FIRST): their opacity as it fades in. */
void gameplay_enemy_drawn(v2r_ctx *r, uint32_t fields);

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
