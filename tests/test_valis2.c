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
#include "valis2/scenery.h"
#include "valis2/valis2.h"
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
    /* The same table comes back on a second call. */
    {
        size_t again = 0;

        CHECK(v2_valis2_routines(&again) == all);
        CHECK(again == count);
    }
}
