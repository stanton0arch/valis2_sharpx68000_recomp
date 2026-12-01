/*
 * Unit tests of the table of rewritten routines: every routine named, with
 * a function, attached once (one entry per program and address). Whether
 * each rewrite does what its routine does is checked against the translated
 * code, on the game itself (the recordings replayed).
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "test.h"
#include "valis2/act.h"
#include "valis2/ending.h"
#include "valis2/game.h"
#include "valis2/scenery.h"
#include "valis2/valis2.h"
#include "valis2/visual.h"
#include "valis2/yuko.h"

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
}
