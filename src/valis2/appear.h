/*
 * How the enemies come into sight in the enhanced gameplay (gameplay.h).
 *
 * The game makes an enemy where the map has it as soon as its block comes to
 * an edge of the screen, looked at by the scanners of the scene (map_objects.c:
 * a column past each side, a row above, a row below, the corners): at the
 * right and below, out of sight (past the playfield, under the status bar); at
 * the left, out of sight up to 32 dots wide; above, an enemy 32 dots tall
 * shows up to half of itself at once. It removes an enemy as soon as its place
 * leaves the screen by a few dots, and forgets it: the enemy is made again at
 * its place of the map the next time the scanners look there, often in sight
 * (some come and go in a loop at the top of the screen).
 *
 * Enhanced, in the scenes without a boss:
 *  - where the view follows Yuko (the enhanced camera, which shows less above
 *    her than the game's), the scanners of the top look at
 *    V2_APPEAR_ROWS_ABOVE more rows above, those of the left at
 *    V2_APPEAR_COLUMNS_LEFT more columns, the corners with them, for the
 *    enemies only (the items keep the game's edges): an enemy up to 48 dots
 *    tall or wide is made out of sight, then comes in. A scene that scrolls on
 *    its own keeps the game's view and its blocks: looking further there would
 *    make enemies the game never makes;
 *  - an enemy made from the map is kept past the game's limits by
 *    V2_APPEAR_KEEP_LEFT, _TOP and _RIGHT dots, and as long as some of it is in
 *    sight: one that leaves by a little comes back as it went, instead of being
 *    made again at its place; out of sight there, it takes no sprites and
 *    nothing is tested against it;
 *  - one that comes into sight without coming in from an edge (made in sight,
 *    or put there by its script) fades in over V2_APPEAR_FADE_FRAMES frames,
 *    its sprites drawn more and more opaque by the program's display (the
 *    machine has no such thing: video/sprite_alpha.h); it is hit and hurts as
 *    the game has it.
 * The flyers also slow down as they come into sight (flight.h).
 *
 * Nothing here touches the machine. The places are in the sprites'
 * coordinates: the playfield goes from 16 to 272 across, 16 to 208 down (the
 * status bar is drawn over the sprites below it).
 */
#ifndef V2_VALIS2_APPEAR_H
#define V2_VALIS2_APPEAR_H

#include <stdbool.h>
#include <stdint.h>

enum {
    V2_APPEAR_VIEW_LEFT = 16, /* the playfield, in the sprites' coordinates */
    V2_APPEAR_VIEW_RIGHT = 272,
    V2_APPEAR_VIEW_TOP = 16,
    V2_APPEAR_VIEW_BOTTOM = 208,
    V2_APPEAR_GAME_LEFT = -0x20, /* the game's limits: removed at or past them (the left, the */
    V2_APPEAR_GAME_TOP = -0x11,  /* top), or past them (the right, the bottom) */
    V2_APPEAR_GAME_RIGHT = 0x120,
    V2_APPEAR_GAME_BOTTOM = 0x120,
    V2_APPEAR_ROWS_ABOVE = 2,   /* the rows the scanners of the top look at besides the game's */
    V2_APPEAR_COLUMNS_LEFT = 1, /* the columns those of the left look at besides the game's */
    V2_APPEAR_KEEP_LEFT = 64,   /* the dots an enemy is kept past the game's limits */
    V2_APPEAR_KEEP_TOP = 96,    /* (more at the top: some leap 64 dots up from out of sight) */
    V2_APPEAR_KEEP_RIGHT = 64,
    V2_APPEAR_FADE_FRAMES = 12, /* the frames of a fade in */
    /* The dots an enemy may show beyond what it moved in from an edge. */
    V2_APPEAR_SLACK = 2,
    /* The types of the map from this one on are enemies, those before items. */
    V2_APPEAR_FIRST_ENEMY = 0x32
};

/* A block of sprites: its place on the screen (its top left), its size in dots. */
typedef struct v2_appear_box {
    int x;
    int y;
    int width;
    int height;
} v2_appear_box;

/* True in the scenes of a boss, where the enemies come as the game has them. */
bool v2_appear_boss_scene(unsigned stage);

/* True when some of the box is in sight. */
bool v2_appear_in_sight(const v2_appear_box *b);

/* True when the box's place is past the game's limits (the game removes it). */
bool v2_appear_past_game(const v2_appear_box *b);

/* True when an enemy the game removes is kept: within the enhanced limits, or in sight. */
bool v2_appear_kept(const v2_appear_box *b);

/*
 * True when an enemy coming into sight shows more than it came in by (it
 * moved MOVED_X, MOVED_Y dots on the screen since the frame before, 0, 0 at
 * its first frame): it did not come in from an edge, and fades in.
 */
bool v2_appear_pops(const v2_appear_box *b, int moved_x, int moved_y);

/*
 * The opacity (0-255) at FRAME of a fade in (1 to V2_APPEAR_FADE_FRAMES - 1);
 * 255 after it, or without one (0).
 */
uint8_t v2_appear_alpha(unsigned frame);

#endif
