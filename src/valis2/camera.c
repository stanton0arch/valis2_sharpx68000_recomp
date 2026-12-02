/*
 * The enhanced camera (camera.h): the margins of the scroll by the way Yuko goes.
 */
#include "valis2/camera.h"

void v2_camera_reset(v2_camera *c)
{
    c->look = 0;
    c->left = V2_CAMERA_LEFT;
    c->right = V2_CAMERA_RIGHT;
    c->bottom = V2_CAMERA_BOTTOM;
}

static int magnitude(int value)
{
    return value < 0 ? -value : value;
}

/* What a margin may slide this frame, besides a move of SIZE dots on its axis. */
static int slide_left(int size, int most)
{
    const int left = V2_CAMERA_STEP - size;

    return left <= 0 ? 0 : left < most ? left : most;
}

/*
 * A margin moved towards its target: at once when that takes it away from
 * Yuko, else by STEP dots at most. Returns true when it slid.
 *
 * AWAY_WHEN_LESS: the margin goes away from her when it gets smaller (the
 * left one, a place on her left), else when it gets larger (the right and
 * bottom ones, places on her right and below her).
 */
static bool margin_towards(int *margin, int target, bool away_when_less, int step)
{
    const bool away = away_when_less ? target <= *margin : target >= *margin;
    int next;

    if (away) {
        *margin = target;
        return false;
    }
    next = target > *margin ? (*margin + step < target ? *margin + step : target)
                            : (*margin - step > target ? *margin - step : target);
    if (next == *margin) {
        return false;
    }
    *margin = next;
    return true;
}

bool v2_camera_move(v2_camera *c, int dx, int dy, bool falling, bool slide)
{
    const int side = dx > 0 ? 1 : dx < 0 ? -1 : 0;
    const int across = slide ? slide_left(magnitude(dx), V2_CAMERA_SLIDE) : 0;
    const int down =
        slide && (dx != 0 || dy != 0) ? slide_left(magnitude(dy), V2_CAMERA_SLIDE_DOWN) : 0;
    bool slid = false;

    if (side != 0) {
        c->look = side;
    }
    /* Across: the margin ahead slides only while she goes that way (her look). */
    slid |= margin_towards(&c->left, c->look < 0 ? V2_CAMERA_LOOK_LEFT : V2_CAMERA_LEFT, true,
                           side < 0 ? across : 0);
    slid |= margin_towards(&c->right, c->look > 0 ? V2_CAMERA_LOOK_RIGHT : V2_CAMERA_RIGHT, false,
                           side > 0 ? across : 0);
    slid |= margin_towards(&c->bottom, falling ? V2_CAMERA_FALL : V2_CAMERA_GROUND, false, down);
    return slid;
}
