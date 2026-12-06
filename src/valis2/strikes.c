/*
 * The enemies the enhanced gameplay makes easier to beat (strikes.h).
 */
#include "valis2/strikes.h"

#include <stddef.h>

/* The enemies: a range of types in a range of scenes (a type's number means another enemy
 * elsewhere). */
typedef struct enemy {
    unsigned char first_stage;
    unsigned char last_stage;
    unsigned char first_type;
    unsigned char last_type;
    v2_strikes_kind kind;
} enemy;

static const enemy k_enemies[] = {
    /* act 5, scenes 13 and 14: small zigzags, each turning into the next one */
    {13, 14, 0x32, 0x35, V2_STRIKES_FLYER},
    {13, 14, 0x51, 0x51, V2_STRIKES_LASER},
};

v2_strikes_kind v2_strikes_kind_of(unsigned stage, unsigned type)
{
    for (size_t i = 0; i < sizeof k_enemies / sizeof k_enemies[0]; ++i) {
        const enemy *e = &k_enemies[i];

        if (stage >= e->first_stage && stage <= e->last_stage && type >= e->first_type &&
            type <= e->last_type) {
            return e->kind;
        }
    }
    return V2_STRIKES_NONE;
}

bool v2_strikes_stage(unsigned stage)
{
    for (size_t i = 0; i < sizeof k_enemies / sizeof k_enemies[0]; ++i) {
        if (stage >= k_enemies[i].first_stage && stage <= k_enemies[i].last_stage) {
            return true;
        }
    }
    return false;
}

void v2_strikes_reset(v2_strikes *s)
{
    s->count = 0;
    for (size_t i = 0; i < V2_STRIKES_FATAL; ++i) {
        s->strokes[i] = 0;
    }
}

bool v2_strikes_hit(v2_strikes *s, uint32_t stroke)
{
    for (unsigned i = 0; i < s->count; ++i) {
        if (s->strokes[i] == stroke) {
            return false;
        }
    }
    if (s->count >= V2_STRIKES_FATAL) {
        return false; /* (fallen already) */
    }
    s->strokes[s->count++] = stroke;
    return true;
}

bool v2_strikes_fatal(const v2_strikes *s)
{
    return s->count >= V2_STRIKES_FATAL;
}
