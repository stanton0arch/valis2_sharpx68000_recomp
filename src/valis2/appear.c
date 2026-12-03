/*
 * How the enemies come into sight in the enhanced gameplay (appear.h).
 */
#include "valis2/appear.h"

bool v2_appear_boss_scene(unsigned stage)
{
    switch (stage) {
    case 3:
    case 5:
    case 6:
    case 8:
    case 12:
    case 15:
    case 18:
    case 21:
        return true;
    default:
        return false;
    }
}

/* The length of [A0, A1) within [B0, B1) (0 when apart). */
static int overlap(int a0, int a1, int b0, int b1)
{
    const int low = a0 > b0 ? a0 : b0;
    const int high = a1 < b1 ? a1 : b1;

    return high > low ? high - low : 0;
}

static int overlap_x(const v2_appear_box *b)
{
    return overlap(b->x, b->x + b->width, V2_APPEAR_VIEW_LEFT, V2_APPEAR_VIEW_RIGHT);
}

static int overlap_y(const v2_appear_box *b)
{
    return overlap(b->y, b->y + b->height, V2_APPEAR_VIEW_TOP, V2_APPEAR_VIEW_BOTTOM);
}

bool v2_appear_in_sight(const v2_appear_box *b)
{
    return overlap_x(b) > 0 && overlap_y(b) > 0;
}

bool v2_appear_past_game(const v2_appear_box *b)
{
    return b->x <= V2_APPEAR_GAME_LEFT || b->x > V2_APPEAR_GAME_RIGHT ||
           b->y <= V2_APPEAR_GAME_TOP || b->y > V2_APPEAR_GAME_BOTTOM;
}

bool v2_appear_kept(const v2_appear_box *b)
{
    if (v2_appear_in_sight(b)) {
        return true;
    }
    return b->x > V2_APPEAR_GAME_LEFT - V2_APPEAR_KEEP_LEFT &&
           b->x <= V2_APPEAR_GAME_RIGHT + V2_APPEAR_KEEP_RIGHT &&
           b->y > V2_APPEAR_GAME_TOP - V2_APPEAR_KEEP_TOP && b->y <= V2_APPEAR_GAME_BOTTOM;
}

bool v2_appear_pops(const v2_appear_box *b, int moved_x, int moved_y)
{
    const int ax = moved_x < 0 ? -moved_x : moved_x;
    const int ay = moved_y < 0 ? -moved_y : moved_y;

    /* Come in from an edge, it shows at most what it moved across that edge. */
    return overlap_x(b) > ax + V2_APPEAR_SLACK && overlap_y(b) > ay + V2_APPEAR_SLACK;
}

uint8_t v2_appear_alpha(unsigned frame)
{
    if (frame == 0 || frame >= V2_APPEAR_FADE_FRAMES) {
        return 255;
    }
    return (uint8_t)((255u * frame + V2_APPEAR_FADE_FRAMES / 2u) / V2_APPEAR_FADE_FRAMES);
}
