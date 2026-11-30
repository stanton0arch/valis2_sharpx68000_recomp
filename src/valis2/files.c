/*
 * Reading the game's files: the file reader that VAL1, the act overlays,
 * MMODE and ENDING each carry a copy of.
 *
 * The game does not go through the DOS: it reads whole 1024-byte sectors
 * with the IOCS _B_READ call, from its own copies of the floppy's file
 * allocation table and root directory (read beforehand, one copy per drive).
 * A file is found by its name in the directory copy, then read cluster by
 * cluster (one sector each) along its FAT12 chain.
 *
 * The routines here are the parts of that reader that only compute; the
 * ones that read sectors call the system and stay translated.
 *
 * Each copy keeps the same small set of variables (a "reader block"):
 *   +0  word  drive the files are read from (0-3)
 *   +2  word  sector to read next (logical, from 0)
 *   +4  6 bytes  the _B_READ parameters of that sector, as d1 (unit and
 *               mode) and d2 (sector size code, track, side, sector) take them
 */
#include "valis2/routines.h"

/* Where one copy of the reader keeps its things (listing addresses). */
typedef struct file_reader {
    uint32_t vars;      /* the reader block */
    uint32_t fat;       /* FAT of each drive, $800 bytes apiece */
    uint32_t directory; /* root directory of each drive, $1800 bytes apiece */
} file_reader;

enum {
    FAT_COPY_SIZE = 0x800,
    DIRECTORY_COPY_SIZE = 0x1800,
    ENTRY_SIZE = 32,  /* a directory entry */
    NAME_SIZE = 11,   /* 8.3 name, padded with spaces, no dot */
    UNIT_BASE = 0x90, /* _B_READ unit of the first floppy drive */
    READ_MODE = 0x70, /* 1024-byte sectors, MFM */
    SIZE_CODE_1024 = 3,
    SECTORS_PER_SIDE = 8
};

static uint16_t current_drive(v2r_ctx *r, const file_reader *f)
{
    return v2r_rd16(r, v2r_address(r, f->vars));
}

/*
 * Finds a file in the directory copy of the current drive.
 * In:  A0 = its 11-byte name.
 * Out: D0 = 0 and A2 = its directory entry, or D0 = -1 (A2 on the entry
 *      that ends the directory: first byte 0).
 * The name is compared to an entry only when the first letters agree; D6
 * then counts the letters that agree, D7 counts down from 10, and both keep
 * what the last comparison left.
 */
static void find_file(v2r_ctx *r)
{
    const file_reader *f = v2r_data(r);
    const uint32_t name = v2r_a(r, 0);
    const uint32_t offset = (uint32_t)current_drive(r, f) * DIRECTORY_COPY_SIZE;
    uint32_t entry = v2r_address(r, f->directory) + (uint32_t)(int16_t)offset;

    for (;; entry += ENTRY_SIZE) {
        unsigned same = 0;

        if (v2r_rd8(r, entry) == 0) {
            v2r_set_d(r, 0, 0xFFFFFFFFu);
            break;
        }
        if (v2r_rd8(r, name) != v2r_rd8(r, entry)) {
            continue;
        }
        while (same < NAME_SIZE && v2r_rd8(r, name + same) == v2r_rd8(r, entry + same)) {
            ++same;
        }
        v2r_set_d(r, 6, same);
        v2r_set_d(r, 7, same == NAME_SIZE ? 0xFFFFu : NAME_SIZE - 1u - same);
        if (same == NAME_SIZE) {
            v2r_set_d(r, 0, 0);
            break;
        }
    }
    v2r_set_a(r, 2, entry);
}

/*
 * Follows the FAT12 chain of the current drive by one cluster.
 * In:  D6.w = a cluster.  Out: D6.w = the next one ($FFF at the end).
 * Left behind: D1 = the offset of the drive's FAT copy, A2 = the entry's
 * first byte, the upper word of D6 that of (cluster / 2) * 3.
 */
static void next_cluster(v2r_ctx *r)
{
    const file_reader *f = v2r_data(r);
    const uint32_t drive_offset = (uint32_t)current_drive(r, f) * FAT_COPY_SIZE;
    const uint16_t cluster = (uint16_t)v2r_d(r, 6);
    const uint32_t pair = (uint32_t)(cluster >> 1) * 3u; /* two 12-bit entries in 3 bytes */
    const uint32_t entry =
        v2r_address(r, f->fat) + (uint32_t)(int16_t)drive_offset + (uint32_t)(int16_t)pair;
    uint16_t next;

    if ((cluster & 1u) == 0) {
        next = (uint16_t)((v2r_rd8(r, entry + 1) << 8 | v2r_rd8(r, entry)) & 0xFFF);
    } else {
        next = (uint16_t)((v2r_rd8(r, entry + 2) << 8 | v2r_rd8(r, entry + 1)) >> 4);
    }
    v2r_set_d(r, 1, drive_offset);
    v2r_set_d(r, 6, (pair & 0xFFFF0000u) | next);
    v2r_set_a(r, 2, entry);
}

/*
 * The _B_READ parameters of the reader's next sector, into the reader block
 * and the registers: D1.w = unit and mode, D2 = size code, track, side and
 * sector of the track (from 1). The floppies have 8 sectors of 1024 bytes
 * per track side, both sides of a track one after the other.
 * D0.w is left with that sector of the track.
 */
static void sector_parameters(v2r_ctx *r)
{
    const file_reader *f = v2r_data(r);
    const uint32_t vars = v2r_address(r, f->vars);
    const uint16_t drive = v2r_rd16(r, vars);
    const uint16_t sector = v2r_rd16(r, vars + 2);
    const uint8_t in_track = (uint8_t)(sector % SECTORS_PER_SIDE + 1);

    v2r_wr8(r, vars + 4, (uint8_t)(UNIT_BASE + (drive & 3u)));
    v2r_wr8(r, vars + 5, READ_MODE);
    v2r_wr8(r, vars + 6, SIZE_CODE_1024);
    v2r_wr8(r, vars + 7, (uint8_t)(sector / (2 * SECTORS_PER_SIDE)));
    v2r_wr8(r, vars + 8, (uint8_t)(sector / SECTORS_PER_SIDE % 2));
    v2r_wr8(r, vars + 9, in_track);
    v2r_set_d16(r, 0, in_track);
    v2r_set_d16(r, 1, v2r_rd16(r, vars + 4));
    v2r_set_d(r, 2, v2r_rd32(r, vars + 6));
}

/* ---------------------------------------------------------------------------------------------
 * The copies
 */

static const file_reader k_val1 = {0x0C9A62, 0xE78000, 0xE79000}; /* copies in text VRAM */
static const file_reader k_act3 = {0x01197C, 0x00D97C, 0x00E97C};
static const file_reader k_act4 = {0x0124C0, 0x00E4C0, 0x00F4C0};
static const file_reader k_act5 = {0x01BE14, 0x017E14, 0x018E14};
static const file_reader k_mmode = {0x00D322, 0x009322, 0x00A322};
static const file_reader k_ending = {0x018718, 0x014718, 0x015718};

#define ROUTINE(module, entry, run, copy)                                                          \
    {module, entry, run, #run, &copy, 0, false, 0, false, false}
#define READER(module, find, next, params, copy)                                                   \
    ROUTINE(module, find, find_file, copy), ROUTINE(module, next, next_cluster, copy),             \
        ROUTINE(module, params, sector_parameters, copy)

const v2r_routine v2_valis2_files[] = {
    READER("VAL1", 0x08F514, 0x08F552, 0x08F63C, k_val1),
    READER("ACT3", 0x00B0E4, 0x00B122, 0x00B20C, k_act3),
    READER("ACT4", 0x00B92C, 0x00B96A, 0x00BA54, k_act4),
    READER("ACT5", 0x010A36, 0x010A74, 0x010B5E, k_act5),
    READER("MMODE", 0x0087AA, 0x0087E8, 0x0088D2, k_mmode),
    READER("ENDING", 0x009DE0, 0x009E1E, 0x009F08, k_ending),
};

const size_t v2_valis2_file_count = sizeof v2_valis2_files / sizeof v2_valis2_files[0];
