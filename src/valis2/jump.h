/*
 * The enhanced jumps: Yuko in the air moved by speeds and a gravity, instead
 * of the steps of her action's script (gameplay.h).
 *
 * The game makes a jump of steps of fixed speed: three frames crouching, a
 * rise of 4 dots a frame, a float at the top, a fall of 4 dots a frame at
 * once; a jump ahead follows a fixed arc, any other direction held ends it,
 * and a jump starts again as long as up is held. Here a jump leaves the
 * ground at the frame the control is pressed; its rise slows down under the
 * gravity and the fall speeds up, to a limit; letting the control go cuts the
 * rise short (a small jump); the direction held steers Yuko in the air (and
 * turns her round) without ending the jump; the speed she had is kept. A
 * press a little before landing jumps at the landing, a press a little after
 * walking off a ledge still jumps; holding the control does not jump again.
 *
 * The model keeps the game's own measures: a jump held rises as high as the
 * game's (76 dots), a jump ahead goes about as far (99 dots from a
 * standstill, 103 with a run-up, against the game's 94); the fall off a
 * ledge keeps the walk's speed sideways, as the game's.
 *
 * The game has two sets of Yuko's scripts in the scenes with a gravity: in
 * the first, her jump held rises 76 dots; in the second, loaded by an item
 * of act 2 and by every scene from act 3 on, 128 dots, at 4 dots a frame
 * sideways (a jump ahead rises 132 dots and goes 127 ahead before it falls),
 * and the places to reach are made for it. A jump takes the shape of the
 * game's of the moment (v2_jump_shape_for, from the height of its script,
 * v2_jump_script_height): the low one above, or a high one, 128 dots high,
 * at 4 dots a frame sideways (about 250 dots ahead with a run-up, as the
 * game's), steered as quickly; its first move up is 8 dots, as the game's
 * (the screen scrolls 8 dots a frame at most).
 *
 * In the air, Yuko moves at least a dot up or down every frame (the dot
 * taken from the frames after, which move that much less), and sideways a
 * dot a frame at least or not at all: a frame of the act that pushes the
 * screen sideways alone, or on a slant again after a frame that did not,
 * draws both of its edges and takes the time of two frames; one that goes on
 * pushing it on a slant draws one of them and takes one (the game's own arc
 * never goes straight sideways). The top of a jump keeps the pace of the
 * rest of it.
 *
 * Speeds and the fractions of a dot not yet moved are in 1/256 of a dot (a
 * frame's move); y grows downwards. Nothing here touches the machine: the
 * rewrites of Yuko's routines read the controls, move her against the map
 * and tell the model what she met.
 */
#ifndef V2_VALIS2_JUMP_H
#define V2_VALIS2_JUMP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    V2_JUMP_DOT = 256,
    V2_JUMP_SPEED = 1620,      /* up, as a jump starts: 6.33 dots a frame */
    V2_JUMP_GRAVITY_HELD = 72, /* rising, the control held: 0.28 a frame */
    V2_JUMP_GRAVITY = 88,      /* otherwise: 0.34 */
    V2_JUMP_CUT_SPEED = 640,   /* the rise left when the control is let go: 2.5 */
    V2_JUMP_FALL_MAX = 1280,   /* 5 dots a frame */
    V2_JUMP_FALL_START = 512,  /* walking off a ledge: 2 dots a frame */
    V2_JUMP_AIR_SPEED = 576,   /* sideways in a jump: 2.25 dots a frame */
    V2_JUMP_WALK_SPEED = 1024, /* sideways in a fall off a ledge: the walk's 4 */
    V2_JUMP_ACCEL = 64,        /* towards the direction held: 0.25 a frame */
    V2_JUMP_TURN = 128,        /* against the move: 0.5 */
    V2_JUMP_DRAG = 32,         /* no direction held: 0.125 */
    V2_JUMP_COYOTE_FRAMES = 6, /* after walking off a ledge: a jump still starts */
    V2_JUMP_BUFFER_FRAMES = 6  /* a press in the air waits so long for the ground */
};

/* The high jump: the speeds of the low one scaled, the gravity of its fall kept. */
enum {
    V2_JUMP_HIGH_SPEED = 2048,       /* 8 dots a frame */
    V2_JUMP_HIGH_GRAVITY_HELD = 67,  /* 0.26 */
    V2_JUMP_HIGH_AIR_SPEED = 1024,   /* 4 dots a frame */
    V2_JUMP_HIGH_ACCEL = 114,        /* as many frames to reach it as the low one */
    V2_JUMP_HIGH_TURN = 228,
    V2_JUMP_HIGH_DRAG = 57
};

/* The game's jump held: the height of each set of scripts, in dots. */
enum { V2_JUMP_GAME_HEIGHT = 76, V2_JUMP_GAME_HIGH_HEIGHT = 128 };

typedef enum v2_jump_shape {
    V2_JUMP_LOW,  /* the game's jump rises 76 dots */
    V2_JUMP_HIGH  /* 128 */
} v2_jump_shape;

typedef struct v2_jump_body {
    bool airborne;    /* the model moves Yuko: she left the ground */
    bool jumped;      /* by a jump (else she walked off something) */
    bool held;        /* the jump control held since the jump started: the rise not cut */
    bool up;          /* the jump control held at the last frame */
    bool skip_windup; /* the jump's script is to start at its rise (its crouch left out) */
    v2_jump_shape shape; /* of the jump (a fall off a ledge: the low one's steering) */
    int32_t vx;          /* speeds, 1/256 of a dot a frame */
    int32_t vy;
    int32_t fx; /* fractions of a dot not moved yet, 0 to 255 */
    int32_t fy;
    unsigned coyote; /* frames left in which a fall off a ledge may still become a jump */
    unsigned buffer; /* frames left of a press waiting for the ground */
} v2_jump_body;

/* On the ground, still. */
void v2_jump_reset(v2_jump_body *b);

/*
 * The jump control of a frame (once a frame, before the rest): true when a
 * jump is to start now (pressed, or pressed a little earlier, while on the
 * ground or just off a ledge). v2_jump_start then makes it.
 */
bool v2_jump_controls(v2_jump_body *b, bool up);

/* A jump of SHAPE starts, with the speed sideways Yuko had (kept up to the jump's own). */
void v2_jump_start(v2_jump_body *b, int32_t vx, v2_jump_shape shape);

/*
 * The height of the game's jump held, in dots, from its script (that of the
 * jump on the spot): COUNT steps of 16 bytes at most (kind 0: a command, 1:
 * an action, else the end), DIRECTIONS the game's 32 steps (x, y words, 4
 * dots a component at most). The moves of its actions of duration (action
 * 3) at the speed and in the direction set (commands 18, 20), with the rise
 * it pushes (command 48): 4 dots a frame added while the script does not
 * move up or down itself, spent as much when it does, and after its end.
 */
int v2_jump_script_height(const uint8_t *steps, size_t count, const int16_t directions[64]);

/* The shape of a jump for the game's of HEIGHT dots: the nearer one. */
v2_jump_shape v2_jump_shape_for(int height);

/* Yuko left the ground without a jump (walked off a ledge), with the speed she had. */
void v2_jump_fall(v2_jump_body *b, int32_t vx);

/*
 * A frame in the air: the speeds changed by the controls (direction -1, 0
 * or 1 sideways, the jump control) and the gravity, and the move of the
 * frame in whole dots. Knocked back, Yuko stops rising and no longer steers.
 */
void v2_jump_step(v2_jump_body *b, int direction, bool up, bool knocked, int *dx, int *dy);

/* What the move met: the ground (the model lets Yuko go), a wall, a ceiling. */
void v2_jump_land(v2_jump_body *b);
void v2_jump_wall(v2_jump_body *b);
void v2_jump_ceiling(v2_jump_body *b);

#endif
