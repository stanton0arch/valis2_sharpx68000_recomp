/*
 * The tables of rewritten routines, one per source file of src/valis2.
 */
#ifndef V2_VALIS2_ROUTINES_H
#define V2_VALIS2_ROUTINES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "native/rewrite.h"

/* files.c: the file reader (directory, FAT12 chain, sector parameters). */
extern const v2r_routine v2_valis2_files[];
extern const size_t v2_valis2_file_count;

/* lzss.c: the LZSS decoder and its window. */
extern const v2r_routine v2_valis2_lzss[];
extern const size_t v2_valis2_lzss_count;

/* lzss.c: one copy's decoder, for the rewrites that unpack (A1 packed data, A2 out; D0 size). */
typedef struct lzss_copy lzss_copy;
extern const lzss_copy v2_lzss_snd_xdrv;
extern const lzss_copy v2_lzss_ending;
extern const lzss_copy v2_lzss_act3;
extern const lzss_copy v2_lzss_act4;
extern const lzss_copy v2_lzss_act5;
void lzss_unpack(v2r_ctx *r, const lzss_copy *copy);

/*
 * script_engines.c: the script engine of the cutscenes (both copies), made
 * at run time from the copies' addresses; out NULL counts them.
 */
size_t v2_valis2_script_routines(v2r_routine *out);

/* display_libraries.c: the display services of the cutscenes (both copies), likewise. */
size_t v2_valis2_display_routines(v2r_routine *out);

#endif
