/*
 * The enemies the enhanced gameplay (gameplay.h) makes easier to beat: the
 * small flyers of act 5 (scenes 13 and 14) that fire lasers.
 *
 * The game takes a hit's strength off an enemy's health: a shot's (1 to 5,
 * by weapon and level), and the sword's (1) at each frame it is in the
 * enemy. Those flyers have 15 or 20 points: 15 to 20 shots of the gun, or
 * the sword held in one for as many frames. Enhanced, a flyer falls at its
 * V2_STRIKES_FATAL-th strike: a strike is a stroke of Yuko's that hits it,
 * by her sword or by a shot fired during the stroke (or by what that shot
 * spawned). A stroke is a press of the attack key, as long as it is held
 * (the game swings the sword and fires again and again while it is). The
 * hits of a stroke that has struck the flyer already (the sword held in it,
 * the shots that come after) do not count again; each hit still takes the
 * game's strength off its health. The touch of a magic that hurts by touch
 * counts as the last stroke. A flyer that turns into the next one (its script
 * spawns it, then ends) hands it its strikes.
 *
 * Yuko may come down onto those flyers and stand on them: their touch, and
 * that of their lasers, no longer hurts her then (as the enhanced gameplay
 * carries her on an enemy, gameplay.h); from the side or from below it does.
 *
 * Nothing here touches the machine.
 */
#ifndef V2_VALIS2_STRIKES_H
#define V2_VALIS2_STRIKES_H

#include <stdbool.h>
#include <stdint.h>

enum {
    V2_STRIKES_FATAL = 3 /* the strike a flyer falls at */
};

/* What an enemy of TYPE in STAGE is to the enhanced gameplay. */
typedef enum v2_strikes_kind {
    V2_STRIKES_NONE,  /* as the game has it */
    V2_STRIKES_FLYER, /* falls at its third strike, harmless from above */
    V2_STRIKES_LASER  /* a flyer's laser: harmless from above */
} v2_strikes_kind;

v2_strikes_kind v2_strikes_kind_of(unsigned stage, unsigned type);

/* True when STAGE has some of those enemies. */
bool v2_strikes_stage(unsigned stage);

/* The strikes of an enemy: Yuko's strokes (numbered as they come, from 1) that hit it. */
typedef struct v2_strikes {
    unsigned count;
    uint32_t strokes[V2_STRIKES_FATAL];
} v2_strikes;

void v2_strikes_reset(v2_strikes *s);

/* A hit of the stroke STROKE: true when it is a strike (the stroke had not struck it yet). */
bool v2_strikes_hit(v2_strikes *s, uint32_t stroke);

/* True once the enemy has had the strike it falls at. */
bool v2_strikes_fatal(const v2_strikes *s);

#endif
