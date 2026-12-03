/*
 * An opacity for the sprites, given by a program beside the machine: the
 * X68000 has none (a sprite's dots hide what is behind them). Each of the 128
 * sprites has one, with the sprite's words as they were when it was given:
 * the renderer (video.h) blends the sprite's dots with what is behind them
 * only while the sprite still holds those words, so that any other use of the
 * sprite shows it opaque again.
 */
#ifndef V2_VIDEO_SPRITE_ALPHA_H
#define V2_VIDEO_SPRITE_ALPHA_H

#include <stdint.h>

enum { V2_SPRITE_ALPHA_COUNT = 128, V2_SPRITE_OPAQUE = 255 };

typedef struct v2_sprite_alpha {
    uint8_t alpha[V2_SPRITE_ALPHA_COUNT];     /* 0 unseen to V2_SPRITE_OPAQUE */
    uint16_t words[V2_SPRITE_ALPHA_COUNT][3]; /* X, Y, pattern and colour, as given */
} v2_sprite_alpha;

#endif
