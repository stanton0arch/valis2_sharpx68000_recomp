/*
 * The enhanced flight of the flying enemies (gameplay.h).
 *
 * The game moves an enemy by hops: every F_MOVE_PERIOD frames (2 to 5 for
 * most flyers), it adds its direction's step times its speed over 4 to its
 * place (objects.h: 32 directions whose larger component is 4, so a diagonal
 * goes 1.41 times as fast as an axis). Its script turns it every few hops,
 * square or back (the zigzags of act 2, the rectangles of act 4), aims some of
 * them at Yuko as fast as she walks or twice as fast, and leaves the speed of
 * act 6's swoopers to whatever the slot's object before them had (0, 11 or 23
 * dots a frame).
 *
 * Here the script runs as the game has it (its actions, their durations, its
 * aims and shots); only the move of each frame changes, by the flyer's family:
 *  - smooth: each hop spread over the frames of its period (the glide), at
 *    the same speed along a diagonal as along an axis, and a velocity that
 *    closes V2_FLIGHT_EASE/256 of its gap to the script's each frame (the
 *    inertia: a turn takes about ten frames);
 *  - swoop (act 6): as smooth, at V2_FLIGHT_SWOOP_SPEED whatever the slot
 *    held before, their diagonals as fast as the game makes them (5.7 dots a
 *    frame);
 *  - pursue: as smooth, never faster than V2_FLIGHT_PURSUE_MAX, and turning
 *    by one of the 32 directions at most a frame (about 11 degrees);
 *  - dart (act 6): as smooth, the darts that cross the screen in a straight
 *    line four times as fast as Yuko walks.
 * The bosses, and the enemies that walk, fall or barely move, keep their
 * hops. A flyer's first frame goes at the script's velocity (no start from a
 * standstill, as in the game).
 *
 * The entry: at its first frame in sight, a flyer slows down to
 * V2_FLIGHT_ENTRY_SHARE of its velocity (a third), then aims at a velocity
 * that grows back to the script's over V2_FLIGHT_ENTRY_FRAMES frames; a dart
 * goes at V2_FLIGHT_DART_ENTRY at most from the start until the end of its
 * entry, then speeds up with the inertia. The paths stay the scripts', only
 * shorter as they come in.
 *
 * The velocities are in 1/256 of a dot; the dots of each frame are whole,
 * the fraction kept for the next one: over a script's action, a flyer covers
 * the distance its hops would have (less what a turn rounds off).
 *
 * Nothing here touches the machine: the rewrite of an enemy's frame gives the
 * model the hop of the script and takes the dots to move.
 */
#ifndef V2_VALIS2_FLIGHT_H
#define V2_VALIS2_FLIGHT_H

#include <stdbool.h>
#include <stdint.h>

enum {
    V2_FLIGHT_ONE = 256,        /* a dot, in the units of the velocities */
    V2_FLIGHT_EASE = 51,        /* the share of the gap the velocity closes each frame, over 256 */
    V2_FLIGHT_SWOOP_SPEED = 4,  /* the swoopers' speed (the script's unit: 4 = 4 dots an axis) */
    V2_FLIGHT_PURSUE_MAX = 768, /* a pursuer's top velocity: 3 dots a frame */
    V2_FLIGHT_TURN_COS = 16069, /* a pursuer's largest turn a frame, 360/32 degrees: cos, sin */
    V2_FLIGHT_TURN_SIN = 3196,  /* (over 16384) */
    V2_FLIGHT_TURN_ONE = 16384,
    V2_FLIGHT_ENTRY_FRAMES = 20,  /* the frames of a flyer's entry, from its first in sight */
    V2_FLIGHT_ENTRY_SHARE = 3,    /* it comes into sight at 1/3 of its velocity */
    V2_FLIGHT_DART_ENTRY = 1024   /* a dart's top velocity until its entry is over: 4 dots */
};

typedef enum v2_flight_kind {
    V2_FLIGHT_NONE, /* hops as the game has them */
    V2_FLIGHT_SMOOTH,
    V2_FLIGHT_SWOOP,
    V2_FLIGHT_PURSUE,
    V2_FLIGHT_DART
} v2_flight_kind;

/* A flyer's state, one per slot of the objects. */
typedef struct v2_flight {
    bool flying; /* the flyer has moved once: its velocity is its own */
    int vx;      /* its velocity, 1/256 of a dot a frame */
    int vy;
    int fx; /* the fraction of a dot not moved yet, 1/256 */
    int fy;
    bool seen;      /* it has come into sight */
    unsigned entry; /* the frames of its entry gone, from its first in sight */
} v2_flight;

/* The family of the enemy of TYPE in the scene STAGE (from 1). */
v2_flight_kind v2_flight_kind_of(unsigned stage, unsigned type);

/* A new object in the slot. */
void v2_flight_reset(v2_flight *f);

/*
 * A frame of a flyer of the family KIND whose script makes the hop HX, HY
 * dots every PERIOD frames (0 counts as 1; a hop of 0, 0 when it stays or its
 * direction is none), IN_SIGHT when some of it is in sight as the frame
 * starts: its velocity changed, the whole dots it moves this frame in *DX,
 * *DY.
 */
void v2_flight_step(v2_flight *f, v2_flight_kind kind, int hx, int hy, unsigned period,
                    bool in_sight, int *dx, int *dy);

#endif
