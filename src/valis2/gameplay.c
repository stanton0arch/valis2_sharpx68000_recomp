/*
 * The program's choice of gameplay and Yuko's body in the air (gameplay.h).
 */
#include "valis2/gameplay.h"

#include "valis2/yuko.h"

enum {
    JUMP_FIRST = 5, /* the jumps' actions: 5, 6 on the spot, 7, 8 ahead */
    JUMP_LAST = 8
};

static bool g_enhanced;
static v2_jump_body g_body;

void v2_gameplay_set_enhanced(bool on)
{
    g_enhanced = on;
    v2_jump_reset(&g_body);
}

bool v2_gameplay_enhanced(void)
{
    return g_enhanced;
}

bool gameplay_enhanced(v2r_ctx *r)
{
    if (!g_enhanced || !v2r_running(r)) {
        return false;
    }
    if (o_rd16(r, V_GRAVITY) == 0) {
        if (g_body.airborne) {
            v2_jump_reset(&g_body);
        }
        return false;
    }
    return true;
}

bool gameplay_airborne(v2r_ctx *r)
{
    return g_enhanced && g_body.airborne && gameplay_enhanced(r);
}

v2_jump_body *gameplay_body(void)
{
    return &g_body;
}

void gameplay_reset(void)
{
    v2_jump_reset(&g_body);
}

bool gameplay_skips_step(v2r_ctx *r)
{
    uint32_t fields;
    uint16_t type;

    if (!g_body.skip_windup || !gameplay_enhanced(r)) {
        return false;
    }
    fields = object_fields(r);
    if (o_rd8(r, fields + F_KIND) != 0) {
        return false; /* not Yuko */
    }
    type = o_rd16(r, fields - SLOT_FIELDS + SLOT_TYPE);
    if (type < JUMP_FIRST || type > JUMP_LAST || o_rd8(r, fields + F_SPEED) != 0) {
        g_body.skip_windup = false; /* the jump moves (or was replaced): its script goes on */
        return false;
    }
    if (o_rd8(r, fields + F_ANIMATED) != 0) {
        const uint8_t frame = (uint8_t)(o_rd8(r, fields + F_FRAME) + 1u);

        o_wr8(r, fields + F_FRAME, frame >= o_rd8(r, fields + F_FRAMES) ? 0 : frame);
    }
    object_step_next(r);
    return true;
}
