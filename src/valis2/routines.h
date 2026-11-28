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

#endif
