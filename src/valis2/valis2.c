/*
 * The table of every rewritten routine, made of the tables of the source files.
 */
#include "valis2/valis2.h"

#include <stdlib.h>
#include <string.h>

#include "valis2/routines.h"

typedef struct table {
    const v2r_routine *routines;
    const size_t *count;
} table;

static const table k_tables[] = {
    {v2_valis2_files, &v2_valis2_file_count},
    {v2_valis2_lzss, &v2_valis2_lzss_count},
};

const v2r_routine *v2_valis2_routines(size_t *count)
{
    static v2r_routine *all;
    static size_t total;

    if (all == NULL) {
        size_t n = v2_valis2_script_routines(NULL) + v2_valis2_display_routines(NULL);

        for (size_t t = 0; t < sizeof k_tables / sizeof k_tables[0]; ++t) {
            n += *k_tables[t].count;
        }
        all = malloc(n * sizeof *all);
        if (all == NULL) {
            *count = 0;
            return NULL;
        }
        for (size_t t = 0; t < sizeof k_tables / sizeof k_tables[0]; ++t) {
            memcpy(all + total, k_tables[t].routines, *k_tables[t].count * sizeof *all);
            total += *k_tables[t].count;
        }
        total += v2_valis2_script_routines(all + total);
        total += v2_valis2_display_routines(all + total);
    }
    *count = total;
    return all;
}
