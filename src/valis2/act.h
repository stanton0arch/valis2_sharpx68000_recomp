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

/*
 * file_system.c: one copy of the reader (VAL1's, or the opening's in GLANG),
 * where it keeps its state and its copies of the directories and FATs
 * (listing addresses).
 */
typedef struct fs_copy {
    uint32_t unit;        /* word: $90 drive A, $91 drive B, $80 hard disk */
    uint32_t fat_source;  /* long: the FAT as read (12-bit entries) */
    uint32_t fat_table;   /* long: the FAT unpacked into words */
    uint32_t dir_sector;  /* word: the directory's first sector */
    uint32_t fat_sector;  /* word: the FAT's */
    uint32_t sector;      /* word: the sector to read next, $FFF: the file is read */
    uint32_t index;       /* word: the entry found, $FFFF: none */
    uint32_t cluster;     /* word: its first cluster */
    uint32_t size;        /* long: its size */
    uint32_t name;        /* long: the name sought (8 + 3 characters, an attribute) */
    uint32_t buffer;      /* long: where the next sector goes */
    uint32_t to_buffer;   /* word: $FFFF: sectors go to buffer, else to the spare sector */
    uint32_t position;    /* long: _B_READ's D2 (size code, cylinder, head, record) */
    uint32_t sector_read; /* word: set by a sector read */
    uint32_t read_count;  /* word: cleared by a sector read */
    uint32_t spare_sector;
    uint32_t dir_a, dir_b, dir_hard;     /* the directories */
    uint32_t fat_a, fat_b, fat_hard;     /* the FATs as read */
    uint32_t table_a, table_b;           /* and unpacked */
    uint32_t drive_a, read_subdirectory; /* the entries of two of its routines */
} fs_copy;

extern const fs_copy v2_fs_val1;
extern const fs_copy v2_fs_glang;

void fs_drive_a_of(v2r_ctx *r, const fs_copy *c);
void fs_drive_b_of(v2r_ctx *r, const fs_copy *c);
void fs_open_of(v2r_ctx *r, const fs_copy *c);
void fs_read_file_of(v2r_ctx *r, const fs_copy *c);

/* VAL1's copy. */
void fs_drive_a(v2r_ctx *r);
void fs_drive_b(v2r_ctx *r);
void fs_open(v2r_ctx *r);
void fs_read_file(v2r_ctx *r);
void fs_check_disk(v2r_ctx *r);

/* file_loading.c (VAL1's copy) */
void load_file(v2r_ctx *r);
void unpack_picture(v2r_ctx *r);

/* The tables of each file; the readers' copies are made at run time (out NULL counts them). */
size_t v2_file_system_routines(v2r_routine *out);
size_t v2_file_loading_routines(v2r_routine *out);
extern const v2r_routine v2_file_system_probes[]; /* loops on their first instruction */
extern const size_t v2_file_system_probes_count;
extern const v2r_routine v2_file_loading_probes[]; /* loops on their first instruction */
extern const size_t v2_file_loading_probes_count;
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
/* The act's frame loop taken up again from a state of the game, at its safe point. */
extern const v2r_resume v2_act_frame_resumes[];
extern const size_t v2_act_frame_resumes_count;

#endif
