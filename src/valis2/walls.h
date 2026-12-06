/*
 * The walls of the enhanced gameplay (gameplay.h): what ends the enemies'
 * shots, and the blocks of the act as walls for Yuko.
 *
 * The game moves an enemy's shot straight through the scenery: only Yuko and
 * the edges of the screen end it. Enhanced, an enemy's shot ends as it meets
 * a wall: a solid quarter of a block of the map, a floor as it comes down
 * onto it, or a block of the act (below). An enemy's shot is an object an
 * enemy spawns (none of the map's), of one sprite, that moves and that
 * nothing hurts (immune, or a health of 255): the bullets of the enemies, the
 * shots of the bosses of act 2; not what Yuko can shoot down, nor her own
 * shots, which keep going through the walls. A shot is followed along its
 * way from its centre, a point every V2_WALLS_STEP dots at most; one made in
 * a wall (its enemy in it, or behind it) goes on until it has come out, and
 * one moved far at once (by its script) starts its way again there.
 *
 * The blocks of the act are the objects of flag B4 (the rocks and floors of
 * scene 7 that only the explosive breaks): the game tests them against Yuko
 * as solid objects. Walking onto one of the floors lifts her onto its top row
 * (the walkway drawn in front of it, V2_WALLS_WALKWAY dots above the floor
 * around it), and each frame she stands on one, or against one, is followed
 * by a second frame: the action at half its pace or less. Enhanced, a block of
 * the act is a wall of the map for Yuko (her feet, her head, her sides) and
 * for the shots, from its top (from below the walkway for the floors), and
 * the game no longer tests it as a solid object; its explosion is no wall.
 *
 * Nothing here touches the machine: the places are in the map's dots.
 */
#ifndef V2_VALIS2_WALLS_H
#define V2_VALIS2_WALLS_H

#include <stdbool.h>

enum {
    V2_WALLS_STEP = 4,     /* the dots of a shot's way between two points tested */
    V2_WALLS_LEAP = 64,    /* a shot moved farther at once starts its way again */
    V2_WALLS_WALKWAY = 16, /* the dots at the top of a floor of scene 7 that are no wall */
    V2_WALLS_BLOCKS = 63,  /* the blocks of the act noted at most (the objects' slots) */
    V2_WALLS_NO_NUMBER = 0xFFFF
};

/*
 * Whether a quarter of a block of the map (its solidity, two bits: 0 empty,
 * 2 a floor, 1 and 3 solid) stops a shot (DOWN: it comes down).
 */
bool v2_walls_quarter_stops(unsigned solidity, bool down);

/* What tells an enemy's shot among the objects. */
typedef struct v2_walls_object {
    unsigned kind;  /* 2: an enemy (or a thing of one) */
    unsigned width; /* in sprites */
    unsigned height;
    unsigned number; /* its number in the act, V2_WALLS_NO_NUMBER if none (spawned) */
    unsigned speed;
    unsigned health_max;
    bool immune;
    bool dying;
    bool stays; /* kept off the screen */
    bool flag_a8;
    bool flag_b4;
} v2_walls_object;

bool v2_walls_enemy_shot(const v2_walls_object *o);

/* A box in the map's dots. */
typedef struct v2_walls_box {
    int x;
    int y;
    int width;
    int height;
} v2_walls_box;

/*
 * The wall of a block of the act of TYPE in STAGE, of WIDTH x HEIGHT sprites,
 * numbered NUMBER (its block of the map) in a map MAP_WIDTH blocks wide.
 */
v2_walls_box v2_walls_block_box(unsigned stage, unsigned type, unsigned number, unsigned map_width,
                                unsigned width, unsigned height);

/* The blocks of the act that are walls. */
typedef struct v2_walls_blocks {
    v2_walls_box box[V2_WALLS_BLOCKS];
    unsigned count;
} v2_walls_blocks;

void v2_walls_blocks_clear(v2_walls_blocks *b);
void v2_walls_blocks_add(v2_walls_blocks *b, v2_walls_box box);
bool v2_walls_blocks_at(const v2_walls_blocks *b, int x, int y);

/* The way of an enemy's shot. */
typedef struct v2_walls_track {
    bool known;  /* a point of it tested */
    bool inside; /* that point in a wall */
    int x;       /* that point */
    int y;
} v2_walls_track;

void v2_walls_track_reset(v2_walls_track *t);

/* Whether the point X, Y of the map is in a wall for a shot (DOWN: coming down). */
typedef bool (*v2_walls_probe)(void *context, int x, int y, bool down);

/*
 * The shot's centre now at X, Y: its way from the last point tested, one
 * point every V2_WALLS_STEP dots at most. True when it meets a wall coming
 * from out of one (the point met in *AT_X, *AT_Y).
 */
bool v2_walls_track_step(v2_walls_track *t, int x, int y, v2_walls_probe probe, void *context,
                         int *at_x, int *at_y);

#endif
