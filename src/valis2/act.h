/*
 * The act and its screens (VAL1): what runs around the object engine, the
 * scenery and Yuko during an act, rewritten in the files below.
 *
 *  - file_system.c: VAL1's second file reader. Unlike the reader of files.c
 *    (whose tables lie in text VRAM), it keeps for each floppy drive a copy of
 *    the root directory and of the FAT, the FAT12 entries unpacked into words,
 *    and reads a file sector after sector into memory; a disk is told by its
 *    file DISKNO.TXT, and a window asks for the right one when it is not in
 *    its drive;
 *  - file_loading.c: the files read by number: the list of names (a text,
 *    loaded at start) gives each number its name and its drive and disk; the
 *    pictures (a set of files IPL.A68, .XGD, .X68 for the dots, .XPA for the
 *    palette, .XSP), packed or not, drawn into the graphic page.
 *
 * Where a routine calls one not rewritten yet, the C calls the translated
 * code (v2r_call); the comparisons check what that code does as well.
 */
#ifndef V2_VALIS2_ACT_H
#define V2_VALIS2_ACT_H

#include "valis2/yuko.h"

/* Routines of VAL1 the files below call. */
enum {
    SUPER_ENTER = 0x08C2AE, /* _B_SUPER in, then out */
    SUPER_LEAVE = 0x08C2C4,
    WAIT_DISPLAY = 0x08C2D4, /* the frame waited for: the display, then the blank */
    WAIT_BLANK = 0x08C2E0,
    READ_WORD = 0x08B090,     /* the script engine: the next word of a text */
    PARSE_DECIMAL = 0x08AF88, /* its number */
    WINDOW_OPEN = 0x08F9FE,   /* the display services: a window opened, defined */
    WINDOW_DEFINE = 0x08FA54,
    WRITE_TEXT = 0x08CFF6, /* a text written in the window */
    FRAME_BACK = 0x090260, /* what lay under a window's frame put back */
    PALETTE_FROM_TABLE = 0x08DDC4,
    GJIWA_STEP = 0x08DEB4, /* a step of a palette fade */
    LZSS_UNPACK = 0x0928B0 /* VAL1's fast LZSS decoder (A1 packed, A2 out) */
};

/* file_system.c */
void fs_drive_a(v2r_ctx *r);
void fs_drive_b(v2r_ctx *r);
void fs_open(v2r_ctx *r);
void fs_read_file(v2r_ctx *r);
void fs_check_disk(v2r_ctx *r);

/* file_loading.c */
void load_file(v2r_ctx *r);
void unpack_picture(v2r_ctx *r);

/* The tables of each file. */
extern const v2r_routine v2_file_system_table[];
extern const size_t v2_file_system_table_count;
extern const v2r_routine v2_file_loading_table[];
extern const size_t v2_file_loading_table_count;
extern const v2r_routine v2_status_bar_table[];
extern const size_t v2_status_bar_table_count;
extern const v2r_routine v2_act_loading_table[];
extern const size_t v2_act_loading_table_count;
extern const v2r_routine v2_yuko_death_table[];
extern const size_t v2_yuko_death_table_count;
extern const v2r_routine v2_equipment_table[];
extern const size_t v2_equipment_table_count;
extern const v2r_routine v2_map_objects_table[];
extern const size_t v2_map_objects_table_count;
extern const v2r_routine v2_act_frame_table[];
extern const size_t v2_act_frame_table_count;

#endif
