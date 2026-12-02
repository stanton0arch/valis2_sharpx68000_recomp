/*
 * The enhanced camera: the screen shows more of what lies ahead of Yuko and,
 * when she falls, more of what lies below her (gameplay.h).
 *
 * The game scrolls the screen when Yuko comes within a margin of the edges of
 * the playfield (256x192 dots): it keeps the margins as the places where she
 * pushes the screen, from its left and top (her place on the screen, a
 * sprite's: her box from 16 dots left of it to 16 right, from 16 above to 32
 * below). Its margins, 64 on the left, 128 on the right, 112 at the bottom,
 * leave 64 dots of the scenery in sight ahead of her as she walks either way,
 * and 32 below her feet as she stands: a jump ahead lands out of sight.
 *
 * Here the margins follow the way she goes: the one ahead of her lets her go
 * further (128 dots in sight ahead), the one behind her pushes the screen
 * sooner; the bottom one leaves 64 dots in sight below her feet on the
 * ground, 96 while she falls more than a block (V2_CAMERA_FALL_DEPTH) below
 * the place she left the ground from (the descent of a jump back to where it
 * started, or a step down a stair, leaves the screen as it was). The top one
 * stays the game's.
 *
 * A margin that goes away from her changes at once (the screen does not
 * move); one that comes towards her slides, and the screen follows by the
 * slide and her own move together, never more than 8 dots a frame on an axis
 * (the scroll draws a column, or a row, of cells of 8 dots a frame): across,
 * 4 dots a frame at most and only while she goes the way she looks (a stroke
 * of the sword the other way does not swing the screen round); down, 3 dots
 * a frame at most while she moves (a fall goes 5 a frame at most).
 *
 * Nothing here touches the machine: the rewrites of Yuko's move tell the
 * model how she moved, and keep the margins in the game's variables.
 */
#ifndef V2_VALIS2_CAMERA_H
#define V2_VALIS2_CAMERA_H

#include <stdbool.h>

enum {
    V2_CAMERA_LEFT = 64, /* the game's margins */
    V2_CAMERA_RIGHT = 128,
    V2_CAMERA_BOTTOM = 112,
    V2_CAMERA_LOOK_LEFT = 128, /* the left margin when she goes left: 128 dots in sight ahead */
    V2_CAMERA_LOOK_RIGHT = 64, /* the right margin when she goes right: 128 dots ahead */
    V2_CAMERA_GROUND = 80,     /* the bottom margin on the ground: 64 dots below her feet */
    V2_CAMERA_FALL = 48,       /* falling: 96 dots */
    V2_CAMERA_FALL_DEPTH = 16, /* how far below where she left the ground a fall is one */
    V2_CAMERA_SLIDE = 4,       /* the most a margin slides across in a frame */
    V2_CAMERA_SLIDE_DOWN = 3,  /* and down */
    V2_CAMERA_STEP = 8         /* the most the screen scrolls in a frame, on an axis */
};

typedef struct v2_camera {
    int look;   /* the way Yuko goes: -1 left, 1 right, 0 not yet (the game's margins) */
    int left;   /* the margins, as the game keeps them: the left one, from the screen's left */
    int right;  /* the right one, from the screen's left */
    int bottom; /* the bottom one, from the screen's top */
} v2_camera;

/* A scene starts: Yuko has not gone anywhere yet, the margins are the game's. */
void v2_camera_reset(v2_camera *c);

/*
 * Yuko's own move of a frame, DX, DY dots (FALLING: going down, more than
 * V2_CAMERA_FALL_DEPTH below the place she left the ground from; SLIDE
 * false: the margins coming towards her stay where they are this time): the
 * margins moved. True when one of them slid (the screen may follow it).
 */
bool v2_camera_move(v2_camera *c, int dx, int dy, bool falling, bool slide);

#endif
