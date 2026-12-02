/*
 * The phase of the game noted by the rewritten routines (phase.h).
 */
#include "valis2/phase.h"

#include "valis2/scenery.h"

enum { STAGES = 21 };

static v2_phase g_phase = V2_PHASE_NONE;

unsigned v2_phase_stage(const uint8_t *ram, uint32_t ram_size)
{
    unsigned stage;

    if (ram == NULL || ram_size < V_STAGE + 2u) {
        return 0;
    }
    stage = (unsigned)ram[V_STAGE] << 8 | ram[V_STAGE + 1u];
    return stage >= 1 && stage <= STAGES ? stage : 0;
}

v2_phase v2_phase_now(void)
{
    return g_phase;
}

void v2_phase_note(v2_phase phase)
{
    g_phase = phase < V2_PHASE_COUNT ? phase : V2_PHASE_NONE;
}

const char *v2_phase_name(v2_phase phase)
{
    static const char *const names[V2_PHASE_COUNT] = {
        [V2_PHASE_NONE] = "none",
        [V2_PHASE_OPENING] = "the opening",
        [V2_PHASE_CUTSCENE] = "a cutscene",
        [V2_PHASE_NEW_GAME] = "the window of a new game",
        [V2_PHASE_MENU] = "a menu of the game",
        [V2_PHASE_ACT] = "the action",
        [V2_PHASE_VISUAL] = "a visual scene",
    };

    return phase < V2_PHASE_COUNT ? names[phase] : "?";
}
