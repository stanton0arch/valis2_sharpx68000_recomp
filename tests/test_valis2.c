/*
 * Unit tests of the table of rewritten routines: every routine named, with
 * a function, attached once (one entry per program and address). Whether
 * each rewrite does what its routine does is checked against the translated
 * code, on the game itself (the recordings replayed).
 *
 * And the model of the enhanced jumps (jump.h): their measures against the
 * game's, their controls.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "test.h"
#include "valis2/act.h"
#include "valis2/ending.h"
#include "valis2/game.h"
#include "valis2/gameplay.h"
#include "valis2/jump.h"
#include "valis2/scenery.h"
#include "valis2/title_music.h"
#include "valis2/valis2.h"
#include "valis2/visual.h"
#include "valis2/yuko.h"

/* A jump on flat ground: its height, its length, its frames (the control held HELD frames). */
typedef struct flight {
    int height;
    int length;
    int frames;
    int first_rise; /* the dots of its first frame up */
    int fastest_fall;
} flight;

static flight fly(int held, int direction, int32_t run_up)
{
    v2_jump_body b;
    flight f = {0, 0, 0, 0, 0};
    int x = 0;
    int y = 0;

    memset(&b, 0, sizeof b);
    v2_jump_start(&b, run_up);
    for (int frame = 1; frame < 200; ++frame) {
        int dx;
        int dy;

        v2_jump_step(&b, direction, frame <= held, false, &dx, &dy);
        x += dx;
        y += dy;
        if (frame == 1) {
            f.first_rise = -dy;
        }
        f.fastest_fall = dy > f.fastest_fall ? dy : f.fastest_fall;
        f.height = -y > f.height ? -y : f.height;
        if (y >= 0 && frame > 1) {
            f.length = x;
            f.frames = frame;
            break;
        }
    }
    return f;
}

static void test_jump(void)
{
    v2_jump_body b;
    flight full;
    flight ahead;
    flight run;
    int previous = 0;
    bool growing = true;

    /* Held: as high as the game's jump (76 dots), at once, quicker than its 52 frames. */
    full = fly(100, 0, 0);
    CHECK(full.height >= 74 && full.height <= 78);
    CHECK(full.first_rise >= 6);
    CHECK(full.frames >= 40 && full.frames <= 50);
    CHECK(full.length == 0);
    CHECK(full.fastest_fall <= V2_JUMP_FALL_MAX / V2_JUMP_DOT);
    /* Let go sooner: lower, the longer held the higher. */
    for (int held = 1; held <= 16; ++held) {
        const flight f = fly(held, 0, 0);

        growing = growing && f.height >= previous && f.height <= full.height;
        previous = f.height;
    }
    CHECK(growing);
    CHECK(fly(1, 0, 0).height < 25);
    /* Ahead from a standstill: as far as the game's (94 dots); a run-up: a little further. */
    ahead = fly(100, 1, 0);
    CHECK(ahead.length >= 90 && ahead.length <= 100);
    run = fly(100, 1, 4 * V2_JUMP_DOT);
    CHECK(run.length > ahead.length && run.length <= 110);
    {
        const int back = fly(100, -1, 0).length; /* to the dot (whole dots rounded down) */

        CHECK(back <= -ahead.length + 1 && back >= -ahead.length - 1);
    }

    /* At least a dot up or down every frame in the air; a dot a frame at once the way held. */
    {
        bool moves = true;
        int dx;
        int dy;

        memset(&b, 0, sizeof b);
        v2_jump_start(&b, 0);
        v2_jump_step(&b, 1, true, false, &dx, &dy);
        CHECK(dx == 1 && b.vx == V2_JUMP_DOT);
        for (int frame = 0; frame < 60; ++frame) {
            v2_jump_step(&b, 1, true, false, &dx, &dy);
            moves = moves && dy != 0 && dx != 0;
        }
        CHECK(moves);
    }
    /* Turning round in the air: the other way at full speed within the jump. */
    memset(&b, 0, sizeof b);
    v2_jump_start(&b, 4 * V2_JUMP_DOT);
    CHECK(b.vx == V2_JUMP_AIR_SPEED);
    for (int frame = 0; frame < 14; ++frame) {
        int dx;
        int dy;

        v2_jump_step(&b, -1, true, false, &dx, &dy);
    }
    CHECK(b.vx == -V2_JUMP_AIR_SPEED);
    /* Nothing held: slowed down, not stopped at once. */
    {
        int dx;
        int dy;

        v2_jump_step(&b, 0, true, false, &dx, &dy);
        CHECK(b.vx < 0 && b.vx > -V2_JUMP_AIR_SPEED);
    }
    /* Never less than a dot a frame sideways: stopped below it (nothing held). */
    {
        bool whole = true;
        int frames = 0;

        while (b.vx != 0 && frames < 20) {
            int dx;
            int dy;

            v2_jump_step(&b, 0, true, false, &dx, &dy);
            whole = whole && (b.vx == 0 || b.vx <= -V2_JUMP_DOT || b.vx >= V2_JUMP_DOT);
            ++frames;
        }
        CHECK(whole && b.vx == 0 && frames <= 12);
    }
    /* Knocked back: no more rise, no more steering. */
    {
        int dx;
        int dy;

        v2_jump_step(&b, -1, true, true, &dx, &dy);
        CHECK(b.vx == 0 && b.vy >= 0);
    }
    /* A ceiling stops the rise, a wall the move sideways, the ground the model. */
    v2_jump_start(&b, V2_JUMP_AIR_SPEED);
    v2_jump_ceiling(&b);
    CHECK(b.vy == 0 && !b.held);
    v2_jump_wall(&b);
    CHECK(b.vx == 0);
    v2_jump_land(&b);
    CHECK(!b.airborne && !b.jumped && b.vy == 0);

    /* The controls: a press jumps, holding does not jump again. */
    memset(&b, 0, sizeof b);
    CHECK(v2_jump_controls(&b, true));
    v2_jump_start(&b, 0);
    CHECK(!v2_jump_controls(&b, true));
    v2_jump_land(&b);
    CHECK(!v2_jump_controls(&b, true)); /* still held at the landing */
    CHECK(!v2_jump_controls(&b, false));
    /* A press in the air waits a few frames for the ground. */
    v2_jump_start(&b, 0);
    CHECK(!v2_jump_controls(&b, true));
    CHECK(!v2_jump_controls(&b, false));
    v2_jump_land(&b);
    CHECK(v2_jump_controls(&b, false));
    v2_jump_start(&b, 0);
    CHECK(!v2_jump_controls(&b, true));
    for (int frame = 0; frame < V2_JUMP_BUFFER_FRAMES; ++frame) {
        v2_jump_controls(&b, false);
    }
    v2_jump_land(&b);
    CHECK(!v2_jump_controls(&b, false)); /* too long ago */
    /* Off a ledge: a press still jumps a few frames, then no more; no second jump. */
    v2_jump_fall(&b, 4 * V2_JUMP_DOT);
    CHECK(b.airborne && !b.jumped && b.vy == V2_JUMP_FALL_START && b.vx == 4 * V2_JUMP_DOT);
    v2_jump_controls(&b, false);
    CHECK(v2_jump_controls(&b, true));
    v2_jump_start(&b, b.vx);
    CHECK(b.vx == V2_JUMP_AIR_SPEED && b.vy == -V2_JUMP_SPEED);
    CHECK(!v2_jump_controls(&b, false));
    CHECK(!v2_jump_controls(&b, true)); /* jumped already */
    v2_jump_fall(&b, 0);
    for (int frame = 0; frame < V2_JUMP_COYOTE_FRAMES; ++frame) {
        v2_jump_controls(&b, false);
    }
    CHECK(!v2_jump_controls(&b, true));
    /* Walking off a ledge: the walk's speed kept sideways while held. */
    v2_jump_fall(&b, 4 * V2_JUMP_DOT);
    {
        int dx;
        int dy;

        v2_jump_step(&b, 1, false, false, &dx, &dy);
        CHECK(dx == 4 && dy == 2 && b.vx == 4 * V2_JUMP_DOT);
    }

    /* The choice of the program: classic by default, the body back on the ground when set. */
    CHECK(!v2_gameplay_enhanced());
    gameplay_body()->airborne = true;
    v2_gameplay_set_enhanced(true);
    CHECK(v2_gameplay_enhanced() && !gameplay_body()->airborne);
    v2_gameplay_set_enhanced(false);
    CHECK(!v2_gameplay_enhanced());
}

/* Frames of a move of DX, DY dots until no margin slides any more (at most LIMIT). */
static int camera_settles(v2_camera *c, int dx, int dy, bool falling, int limit, bool *bounded)
{
    int frames = 0;

    *bounded = true;
    for (;;) {
        const v2_camera before = *c;
        bool slid;

        if (frames == limit) {
            return frames;
        }
        slid = v2_camera_move(c, dx, dy, falling, true);
        /* The screen follows a slide and her move together: never more than 8 dots a frame. */
        if ((before.right - c->right) + (dx > 0 ? dx : 0) > V2_CAMERA_STEP ||
            (c->left - before.left) - (dx < 0 ? dx : 0) > V2_CAMERA_STEP ||
            (before.bottom - c->bottom) + (dy > 0 ? dy : 0) > V2_CAMERA_STEP) {
            *bounded = false;
        }
        if (!slid) {
            return frames;
        }
        ++frames;
    }
}

static void test_camera(void)
{
    v2_camera c;
    bool bounded;
    int frames;

    /* At first the game's margins: nothing moves while Yuko stands still. */
    v2_camera_reset(&c);
    CHECK(c.look == 0 && c.left == V2_CAMERA_LEFT && c.right == V2_CAMERA_RIGHT &&
          c.bottom == V2_CAMERA_BOTTOM);
    CHECK(!v2_camera_move(&c, 0, 0, false, true));
    CHECK(c.right == V2_CAMERA_RIGHT && c.bottom == V2_CAMERA_BOTTOM);
    /* Walking right: the margin ahead slides 4 dots a frame, the bottom one 3, to their places. */
    frames = camera_settles(&c, 4, 0, false, 100, &bounded);
    CHECK(bounded && frames == (V2_CAMERA_RIGHT - V2_CAMERA_LOOK_RIGHT + V2_CAMERA_SLIDE - 1) /
                                   V2_CAMERA_SLIDE);
    CHECK(c.look == 1 && c.right == V2_CAMERA_LOOK_RIGHT && c.left == V2_CAMERA_LEFT &&
          c.bottom == V2_CAMERA_GROUND);
    /* Faster moves leave less to the slide; 8 dots a frame leave nothing. */
    v2_camera_reset(&c);
    CHECK(v2_camera_move(&c, 7, 0, false, true) && c.right == V2_CAMERA_RIGHT - 1);
    CHECK(!v2_camera_move(&c, 8, 8, false, true) && c.right == V2_CAMERA_RIGHT - 1 &&
          c.bottom == V2_CAMERA_BOTTOM - V2_CAMERA_SLIDE_DOWN);
    /* Turning round: the margin now behind her at once, the one ahead slides as she walks. */
    v2_camera_reset(&c);
    camera_settles(&c, 4, 0, false, 100, &bounded);
    CHECK(v2_camera_move(&c, -4, 0, false, true));
    CHECK(c.look == -1 && c.right == V2_CAMERA_RIGHT && c.left == V2_CAMERA_LEFT + V2_CAMERA_SLIDE);
    /* Stopped (or a stroke of the sword the other way): the slide waits. */
    CHECK(!v2_camera_move(&c, 0, 0, false, true) && c.left == V2_CAMERA_LEFT + V2_CAMERA_SLIDE);
    frames = camera_settles(&c, -2, 0, false, 100, &bounded);
    CHECK(bounded && c.left == V2_CAMERA_LOOK_LEFT &&
          frames == (V2_CAMERA_LOOK_LEFT - V2_CAMERA_LEFT - 1) / V2_CAMERA_SLIDE);
    /* Slides left out (standing on a solid object): only the margins going away from her move. */
    CHECK(!v2_camera_move(&c, 4, 0, false, false));
    CHECK(c.look == 1 && c.left == V2_CAMERA_LEFT && c.right == V2_CAMERA_RIGHT);
    /* Falling: the bottom margin slides, 3 dots a frame at most; landed, back at once. */
    v2_camera_reset(&c);
    camera_settles(&c, 4, 0, false, 100, &bounded);
    frames = camera_settles(&c, 0, 5, true, 100, &bounded);
    CHECK(bounded && c.bottom == V2_CAMERA_FALL && frames >= 10 && frames <= 11);
    CHECK(!v2_camera_move(&c, 0, 0, false, true) && c.bottom == V2_CAMERA_GROUND);
    camera_settles(&c, 0, 6, true, 100, &bounded);
    CHECK(bounded && c.bottom == V2_CAMERA_FALL);
    CHECK(c.right == V2_CAMERA_LOOK_RIGHT); /* a fall straight down leaves the look as it was */
}

/* The reads of a direction held (or of none) the music mode goes to another song at. */
static unsigned music_mode_moves(v2_music_mode_held *held, uint32_t way, unsigned reads,
                                 unsigned *first, unsigned *last)
{
    unsigned moves = 0;

    for (unsigned i = 0; i < reads; ++i) {
        const uint32_t go = v2_music_mode_way(held, way);

        if (go != 0) {
            CHECK(go == way);
            if (moves++ == 0) {
                *first = i;
            }
            *last = i;
        }
    }
    return moves;
}

/* The music mode's directions: a press moves once, a direction held repeats after a pause. */
static void test_music_mode(void)
{
    enum { DELAY = V2_MUSIC_MODE_REPEAT_DELAY, EVERY = V2_MUSIC_MODE_REPEAT_EVERY };
    v2_music_mode_held held = {0, 0};
    unsigned first = 0;
    unsigned last = 0;

    /* Nothing held: nothing. */
    CHECK(music_mode_moves(&held, 0, 100, &first, &last) == 0);
    /* A press of a read, of a few reads, of just under the pause: one song. */
    CHECK(music_mode_moves(&held, 0x02, 1, &first, &last) == 1 && first == 0);
    CHECK(music_mode_moves(&held, 0, 1, &first, &last) == 0);
    CHECK(music_mode_moves(&held, 0x02, 6, &first, &last) == 1 && first == 0);
    CHECK(music_mode_moves(&held, 0, 1, &first, &last) == 0);
    CHECK(music_mode_moves(&held, 0x01, DELAY, &first, &last) == 1 && first == 0);
    /* Held on: the next song at the end of the pause, then one every EVERY reads. */
    CHECK(music_mode_moves(&held, 0x01, 1, &first, &last) == 1 && first == 0);
    CHECK(music_mode_moves(&held, 0x01, EVERY * 10, &first, &last) == 10 && first == EVERY - 1 &&
          last == EVERY * 10 - 1);
    /* Held from the start: 1 + 1 + (reads - DELAY - 1) / EVERY songs. */
    CHECK(music_mode_moves(&held, 0, 1, &first, &last) == 0);
    CHECK(music_mode_moves(&held, 0x02, 111, &first, &last) == 1 + 1 + (111 - DELAY - 1) / EVERY &&
          last == DELAY + EVERY * ((111 - DELAY - 1) / EVERY));
    /* The other way pressed while one is held: at once, the pause again. */
    CHECK(music_mode_moves(&held, 0x01, DELAY, &first, &last) == 1 && first == 0);
    /* Both: a change too (the game then takes the next song). */
    CHECK(music_mode_moves(&held, 0x03, 1, &first, &last) == 1);
    /* Let go then pressed again: at once. */
    CHECK(music_mode_moves(&held, 0, 1, &first, &last) == 0);
    CHECK(music_mode_moves(&held, 0x03, 1, &first, &last) == 1);
    /* The pace held: a song a few times a second, the pause under half a second. */
    CHECK(DELAY > EVERY && EVERY >= 6 && DELAY <= 28);
}

/* The title screen's music: started once, over when its nine tracks have ended. */
static void test_title_music(void)
{
    enum { RAM = 0x200000, PLAYING = 0x042CEC, ON = 0x042CEE, TRACKS = 0x0B583E };
    static uint8_t ram[RAM];
    const char *loop = strstr(v2_title_music_script, "MSTART(");

    /* The song asked for without its loop, after the driver and its samples. */
    CHECK(strncmp(v2_title_music_script, "TOKUSHU(8)\n", 11) == 0);
    CHECK(loop != NULL && strncmp(loop, "MSTART(43,0)\n", 13) == 0);
    memset(ram, 0, sizeof ram);
    CHECK(!v2_title_music_ended(ram, sizeof ram)); /* nothing started */
    ram[ON] = 0x00;
    ram[ON + 1] = 0xFF;
    ram[PLAYING + 1] = 42;
    CHECK(!v2_title_music_ended(ram, sizeof ram)); /* another song */
    ram[PLAYING + 1] = V2_TITLE_MUSIC_SONG;
    for (unsigned track = 0; track < 9; ++track) {
        ram[TRACKS + track * 0x30 + 3] = 0x10; /* the low byte alone: not where it goes on */
    }
    ram[TRACKS + 8 * 0x30 + 1] = 0x0B; /* the last track still going */
    CHECK(!v2_title_music_ended(ram, sizeof ram));
    ram[TRACKS + 8 * 0x30 + 1] = 0;
    CHECK(v2_title_music_ended(ram, sizeof ram));
    CHECK(!v2_title_music_ended(ram, TRACKS + 9 * 0x30 - 1)); /* memory too short */
    CHECK(!v2_title_music_ended(NULL, 0));
}

/* Whether the table holds every routine of a file's table. */
static bool holds(const v2r_routine *all, size_t count, const v2r_routine *part, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        size_t j = 0;

        while (j < count && !(all[j].entry == part[i].entry && all[j].run == part[i].run)) {
            ++j;
        }
        if (j == count) {
            return false;
        }
    }
    return true;
}

void test_valis2(void)
{
    size_t count = 0;
    const v2r_routine *all = v2_valis2_routines(&count);
    bool unique = true;
    bool complete = true;

    CHECK(all != NULL);
    CHECK(count > 500);
    if (all == NULL) {
        return;
    }
    for (size_t i = 0; i < count; ++i) {
        const v2r_routine *a = &all[i];

        if (a->module == NULL || a->name == NULL || a->run == NULL || a->name[0] == '\0') {
            complete = false;
            continue;
        }
        for (size_t j = i + 1; j < count; ++j) {
            if (all[j].module != NULL && all[j].entry == a->entry &&
                strcmp(all[j].module, a->module) == 0) {
                unique = false;
            }
        }
    }
    CHECK(complete);
    CHECK(unique);
    /* VAL1's object engine, and its scenery, scroll and collisions. */
    CHECK(v2_objects_table_count + v2_object_command_count + v2_object_action_count +
              v2_object_motion_count + v2_object_sprite_count ==
          90);
    CHECK(v2_scroll_table_count + v2_scenery_table_count + v2_yuko_scenery_table_count +
              v2_collisions_table_count + v2_items_table_count ==
          97);
    CHECK(holds(all, count, v2_scroll_table, v2_scroll_table_count));
    CHECK(holds(all, count, v2_scenery_table, v2_scenery_table_count));
    CHECK(holds(all, count, v2_yuko_scenery_table, v2_yuko_scenery_table_count));
    CHECK(holds(all, count, v2_collisions_table, v2_collisions_table_count));
    CHECK(holds(all, count, v2_items_table, v2_items_table_count));
    /* Yuko: the controls, her commands, her magic, her action and her state. */
    CHECK(v2_controls_table_count + v2_yuko_table_count + v2_yuko_command_table_count +
              v2_yuko_magic_table_count + v2_yuko_state_table_count ==
          39);
    CHECK(holds(all, count, v2_controls_table, v2_controls_table_count));
    CHECK(holds(all, count, v2_yuko_table, v2_yuko_table_count));
    CHECK(holds(all, count, v2_yuko_command_table, v2_yuko_command_table_count));
    CHECK(holds(all, count, v2_yuko_magic_table, v2_yuko_magic_table_count));
    CHECK(holds(all, count, v2_yuko_state_table, v2_yuko_state_table_count));
    /* The visual scenes: the player in the three overlays (and its copies in MMODE and ENDING),
     * the scenes of ACT3, ACT4 and ACT5 (their main programs included). */
    CHECK(v2_visual_player_table_count == 16 + 18 + 20 + 6 + 3);
    CHECK(v2_visual_act3_table_count + v2_visual_act4_table_count == 32 + 2);
    CHECK(v2_visual_act5_table_count == 78 + 1);
    CHECK(holds(all, count, v2_visual_player_table, v2_visual_player_table_count));
    CHECK(holds(all, count, v2_visual_act3_table, v2_visual_act3_table_count));
    CHECK(holds(all, count, v2_visual_act4_table, v2_visual_act4_table_count));
    CHECK(holds(all, count, v2_visual_act5_table, v2_visual_act5_table_count));
    {
        unsigned handlers = 0;
        unsigned handlers_act5 = 0;

        for (size_t i = 0; i < v2_visual_act3_table_count; ++i) {
            handlers += v2_visual_act3_table[i].handler ? 1u : 0u;
        }
        for (size_t i = 0; i < v2_visual_act4_table_count; ++i) {
            handlers += v2_visual_act4_table[i].handler ? 1u : 0u;
        }
        for (size_t i = 0; i < v2_visual_act5_table_count; ++i) {
            handlers_act5 += v2_visual_act5_table[i].handler ? 1u : 0u;
        }
        CHECK(handlers == 10);      /* the frame interrupts, left by RTE */
        CHECK(handlers_act5 == 15); /* those of ACT5 */
    }
    /* The act and its screens. */
    {
        static const struct {
            const v2r_routine *table;
            const size_t *count;
            size_t expected;
        } act[] = {
            {v2_status_bar_table, &v2_status_bar_table_count, 28},
            {v2_act_loading_table, &v2_act_loading_table_count, 30},
            {v2_yuko_death_table, &v2_yuko_death_table_count, 17},
            {v2_equipment_table, &v2_equipment_table_count, 90},
            {v2_map_objects_table, &v2_map_objects_table_count, 16},
            {v2_act_frame_table, &v2_act_frame_table_count, 65}, /* the frame loop, KYSMP.DAT */
        };
        size_t total = 0;
        unsigned handlers_act = 0;

        for (size_t t = 0; t < sizeof act / sizeof act[0]; ++t) {
            CHECK(*act[t].count == act[t].expected);
            CHECK(holds(all, count, act[t].table, *act[t].count));
            total += *act[t].count;
            for (size_t i = 0; i < *act[t].count; ++i) {
                handlers_act += act[t].table[i].handler ? 1u : 0u;
            }
        }
        CHECK(total == 246);
        /* The readers of files and pictures, made at run time: VAL1's and the opening's. */
        CHECK(v2_file_system_routines(NULL) == 13 * 2 + 5);
        CHECK(v2_file_loading_routines(NULL) == 11 * 2 + 4 + 2);
        CHECK(handlers_act == 2); /* the equipment screen's palette, the frame counter */
    }
    /* The game's flow: VAL1's start and sequence, the developer menu, the overlays' reader
     * (six copies), their start and handlers, VBOOT, the cutscene engine's rest (two copies). */
    {
        static const struct {
            const v2r_routine *table;
            const size_t *count;
            size_t expected;
        } flow[] = {
            {v2_game_flow_table, &v2_game_flow_table_count, 50}, /* the main loop included */
            {v2_developer_menu_table, &v2_developer_menu_table_count, 20},
            {v2_overlays_table, &v2_overlays_table_count, 87 + 13}, /* + the reads tried again */
            {v2_boot_table, &v2_boot_table_count, 10}, /* + the starts of VBOOT, SND_XDRV */
        };
        unsigned handlers_flow = 0;

        for (size_t t = 0; t < sizeof flow / sizeof flow[0]; ++t) {
            CHECK(*flow[t].count == flow[t].expected);
            CHECK(holds(all, count, flow[t].table, *flow[t].count));
            for (size_t i = 0; i < *flow[t].count; ++i) {
                handlers_flow += flow[t].table[i].handler ? 1u : 0u;
            }
        }
        CHECK(handlers_flow == 40 + 3); /* the overlays' exception handlers, VBOOT's */
        CHECK(v2_valis2_cutscene_routines(NULL) == 69 + 77);
    }
    /* The opening's own routines, the ending's. */
    CHECK(v2_opening_table_count == 4);
    CHECK(holds(all, count, v2_opening_table, v2_opening_table_count));
    CHECK(v2_ending_table_count == 26);
    CHECK(holds(all, count, v2_ending_table, v2_ending_table_count));
    /* The main loops: VAL1's, the act's frame loop (above), the music mode's. */
    CHECK(v2_music_mode_table_count == 1);
    CHECK(holds(all, count, v2_music_mode_table, v2_music_mode_table_count));
    /* 10.11, then the opening's copies of the readers (13 + 11), its decoder (2), its own (4),
     * its script runner and start (2), the sound driver's switches (2), the ending (26), the
     * main loops (3), the main programs of the visual scenes' players (3); attached only while
     * the rewrites run: the readers' reads tried again (13), the waits for the frame (2 copies of
     * 2), the routines made of DOS calls (VBOOT's start, SND_XDRV's start and file reader, the
     * opening driver's three file readers, the five of KYSMP.DAT). */
    CHECK(count == 1416 + 13 + 11 + 2 + 4 + 2 + 2 + 26 + 3 + 3 + 13 + 4 + 11);
    {
        size_t run_only = 0;

        for (size_t i = 0; i < count; ++i) {
            run_only += all[i].run_only ? 1u : 0u;
        }
        CHECK(run_only == 13 + 4 + 11);
    }
    /* The rewrites compared by probes only: named, with a function, never attached. */
    {
        size_t probes = 0;
        const v2r_routine *probe = v2_valis2_probe_routines(&probes);
        bool apart = true;

        CHECK(probe != NULL);
        CHECK(probes == 7 + 14 + 25 + 3 + 1 + 3 + 1);
        for (size_t i = 0; probe != NULL && i < probes; ++i) {
            for (size_t j = 0; j < count; ++j) {
                if (all[j].entry == probe[i].entry && strcmp(all[j].module, probe[i].module) == 0) {
                    apart = false;
                }
            }
            CHECK(probe[i].run != NULL && probe[i].name != NULL);
        }
        CHECK(apart);
    }
    /* The same table comes back on a second call. */
    {
        size_t again = 0;

        CHECK(v2_valis2_routines(&again) == all);
        CHECK(again == count);
    }
    test_jump();
    test_camera();
    test_music_mode();
    test_title_music();
}
