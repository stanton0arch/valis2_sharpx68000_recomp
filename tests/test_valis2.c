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
#include "valis2/valis2.h"

void test_valis2(void)
{
    size_t count = 0;
    const v2r_routine *all = v2_valis2_routines(&count);
    size_t val1_objects = 0;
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
        /* VAL1's object engine lies between the scripts' spawning and the sprite routines. */
        if (strcmp(a->module, "VAL1") == 0 && a->entry >= 0x082BCE && a->entry <= 0x085A9E) {
            ++val1_objects;
        }
    }
    CHECK(complete);
    CHECK(unique);
    CHECK(val1_objects == 90);
    /* The same table comes back on a second call. */
    {
        size_t again = 0;

        CHECK(v2_valis2_routines(&again) == all);
        CHECK(again == count);
    }
}
