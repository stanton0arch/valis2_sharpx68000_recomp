/*
 * The walls of the enhanced gameplay (walls.h).
 */
#include "valis2/walls.h"

#include <stdlib.h>

enum {
    SOLID = 1, /* the solidity of a quarter: 1 and 3 solid, 2 a floor */
    FLOOR = 2,
    UNHURT = 255, /* the health of a thing nothing kills */
    WALKWAY_STAGE = 7
};

bool v2_walls_quarter_stops(unsigned solidity, bool down)
{
    solidity &= 3u;
    return (solidity & SOLID) != 0 || (solidity == FLOOR && down);
}

bool v2_walls_enemy_shot(const v2_walls_object *o)
{
    return o->kind == 2 && o->width == 1 && o->height == 1 && o->number == V2_WALLS_NO_NUMBER &&
           o->speed != 0 && !o->dying && !o->stays && !o->flag_a8 && !o->flag_b4 &&
           (o->immune || o->health_max == UNHURT);
}

/* The floors of scene 7 (a pit stopped up): their top row is the walkway drawn in front of them. */
static bool walkway(unsigned stage, unsigned type)
{
    return stage == WALKWAY_STAGE && (type == 0x34 || type == 0x3E);
}

v2_walls_box v2_walls_block_box(unsigned stage, unsigned type, unsigned number, unsigned map_width,
                                unsigned width, unsigned height)
{
    v2_walls_box b = {0, 0, 0, 0};

    if (map_width == 0) {
        return b;
    }
    b.x = (int)(number % map_width) * 16;
    b.y = (int)(number / map_width) * 16;
    b.width = (int)width * 16;
    b.height = (int)height * 16;
    if (walkway(stage, type) && b.height > V2_WALLS_WALKWAY) {
        b.y += V2_WALLS_WALKWAY;
        b.height -= V2_WALLS_WALKWAY;
    }
    return b;
}

void v2_walls_blocks_clear(v2_walls_blocks *b)
{
    b->count = 0;
}

void v2_walls_blocks_add(v2_walls_blocks *b, v2_walls_box box)
{
    if (b->count < V2_WALLS_BLOCKS && box.width > 0 && box.height > 0) {
        b->box[b->count++] = box;
    }
}

bool v2_walls_blocks_at(const v2_walls_blocks *b, int x, int y)
{
    for (unsigned i = 0; i < b->count; ++i) {
        const v2_walls_box *w = &b->box[i];

        if (x >= w->x && x < w->x + w->width && y >= w->y && y < w->y + w->height) {
            return true;
        }
    }
    return false;
}

void v2_walls_track_reset(v2_walls_track *t)
{
    t->known = false;
    t->inside = false;
    t->x = 0;
    t->y = 0;
}

bool v2_walls_track_step(v2_walls_track *t, int x, int y, v2_walls_probe probe, void *context,
                         int *at_x, int *at_y)
{
    const int dx = x - t->x;
    const int dy = y - t->y;
    const int far = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    const int points = (far + V2_WALLS_STEP - 1) / V2_WALLS_STEP;

    if (!t->known || far > V2_WALLS_LEAP) {
        t->known = true;
        t->inside = probe(context, x, y, dy > 0);
        t->x = x;
        t->y = y;
        return false;
    }
    for (int i = 1; i <= points; ++i) {
        const int px = t->x + dx * i / points;
        const int py = t->y + dy * i / points;
        const bool wall = probe(context, px, py, dy > 0);

        if (t->inside) {
            t->inside = wall;
            continue;
        }
        if (wall) {
            *at_x = px;
            *at_y = py;
            t->x = x;
            t->y = y;
            return true;
        }
    }
    t->x = x;
    t->y = y;
    return false;
}
