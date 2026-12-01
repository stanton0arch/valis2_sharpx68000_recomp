/*
 * The second file reader (act.h): a copy of the root directory and of the
 * FAT of a floppy disk kept in memory, files read sector after sector. VAL1
 * carries it, and the opening (GLANG) an exact copy of it at other
 * addresses: it is written once, each copy's addresses in an fs_copy.
 *
 * The disks are 2HD floppies of 1024-byte sectors, 8 a track, two heads: the
 * FAT from sector 1 (two sectors), the root directory from sector 5 (six
 * sectors, 192 entries of 32 bytes), the data from sector 11 (cluster 2). A
 * drive's FAT is unpacked from its 12-bit entries into words (the entry of
 * cluster n at 2(n - 2)), so that the sector after sector s is the entry of
 * s - 9, plus 9; $FFF ends the file. Drive A ($90) and B ($91) each have
 * their own copies; a third set, for a hard disk ($80), is never used.
 *
 * The reader's state: the drive (unit), the sector to read next, the entry
 * found and its first cluster and size, the name sought and the address the
 * next sector goes to.
 *
 * VAL1 adds a check of the disk in a drive (its file DISKNO.TXT), with a
 * window that asks for the right one; the opening's copy of that check is
 * never called.
 */
#include <stddef.h>

#include "lang/texts.h"
#include "valis2/act.h"

/* The two copies. */
const fs_copy v2_fs_val1 = {
    .unit = 0x08CC70,
    .fat_source = 0x08CCA4,
    .fat_table = 0x08CCA8,
    .dir_sector = 0x08C840,
    .fat_sector = 0x08C842,
    .sector = 0x08C70C,
    .index = 0x08C838,
    .cluster = 0x08C83A,
    .size = 0x08C83C,
    .name = 0x08CA38,
    .buffer = 0x08CC78,
    .to_buffer = 0x08CC20,
    .position = 0x08CC72,
    .sector_read = 0x08CC1E,
    .read_count = 0x08CC76,
    .spare_sector = 0x0D2A6C,
    .dir_a = 0x0CCA6C,
    .dir_b = 0x0CE26C,
    .dir_hard = 0x0CFA6C,
    .fat_a = 0x0CFA6D,
    .fat_b = 0x0D126D,
    .fat_hard = 0x0D2A6C,
    .table_a = 0x0D066C,
    .table_b = 0x0D1E6C,
    .drive_a = 0x08C1D6,
    .read_subdirectory = 0x08C6BA,
};

const fs_copy v2_fs_glang = {
    .unit = 0x0437F0,
    .fat_source = 0x043824,
    .fat_table = 0x043828,
    .dir_sector = 0x0433C0,
    .fat_sector = 0x0433C2,
    .sector = 0x04328C,
    .index = 0x0433B8,
    .cluster = 0x0433BA,
    .size = 0x0433BC,
    .name = 0x0435B8,
    .buffer = 0x0437F8,
    .to_buffer = 0x0437A0,
    .position = 0x0437F2,
    .sector_read = 0x04379E,
    .read_count = 0x0437F6,
    .spare_sector = 0x0BB9EE,
    .dir_a = 0x0B59EE,
    .dir_b = 0x0B71EE,
    .dir_hard = 0x0B89EE,
    .fat_a = 0x0B89EF,
    .fat_b = 0x0BA1EF,
    .fat_hard = 0x0BB9EE,
    .table_a = 0x0B95EE,
    .table_b = 0x0BADEE,
    .drive_a = 0x042D56,
    .read_subdirectory = 0x04323A,
};

/* VAL1's check of the disk in a drive. */
enum {
    V_DISK_CHANGED = 0x09EB88, /* word: set once the window asked for a disk */
    V_DISK_WANTED = 0x091184,  /* word: the disk number the drive must hold */
    V_DRIVE_WANTED = 0x091186, /* word: 0 drive A, else B */
    DISK_NUMBER = 0x09EB8A,    /* the file DISKNO.TXT read: its first character */
    DISK_NUMBER_NAME = 0x091276,
    V_WINDOW_KIND = 0x09035C, /* word: the display services' window kind */
    V_WINDOW_LEFT = 0x08FA24, /* words: the window's place and size */
    V_WINDOW_TOP = 0x08FA26,
    V_WINDOW_WIDTH = 0x08FA28,
    V_WINDOW_HEIGHT = 0x08FA2A,
    V_TEXT = 0x08DAC6, /* long: the text written, and how */
    V_TEXT_FRAME = 0x08CFD0,
    V_TEXT_FLAG_A = 0x08DADA,
    V_TEXT_FLAG_B = 0x08DADC,
    V_TEXT_COLOUR = 0x08DAE2,
    V_TEXT_SPEED = 0x08D838,
    V_TEXT_WAIT = 0x08D1A6,
    ASK_TEXT = 0x091322,  /* "DISK n in DRIVE m, please" */
    ASK_DISK = 0x09134C,  /* its full-width digit of the disk */
    ASK_DRIVE = 0x09135C, /* and the letter of the drive */
};

enum {
    UNIT_A = 0x90,
    UNIT_B = 0x91,
    UNIT_HARD = 0x80,
    ENTRY_SIZE = 0x20,
    ENTRIES_MAX = 0x200,
    FILE_END = 0xFFF,
    CLUSTER_TO_SECTOR = 9,
    SECTOR_SIZE = 0x400,
    HARD_SECTOR_STEP = 0x100,
    FAT_GROUPS = 0x15E, /* groups of four entries unpacked */
    B_READ = 0x46,
    B_DRVCHK = 0x4E,
    B_EJECT = 0x4F,
    EJECT_RETURN = 0x091216 /* VAL1: the return address of its eject's TRAP #15 */
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return o_rd16(r, address);
}

static uint32_t rd32(v2r_ctx *r, uint32_t address)
{
    return o_rd32(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    o_wr16(r, address, value);
}

static void wr32(v2r_ctx *r, uint32_t address, uint32_t value)
{
    o_wr32(r, address, value);
}

static uint32_t rol32(uint32_t x, unsigned n)
{
    return (x << n) | (x >> (32u - n));
}

static uint32_t ror32(uint32_t x, unsigned n)
{
    return (x >> n) | (x << (32u - n));
}

/* The low word of a register replaced, as a .w operation does. */
static uint32_t low_word(uint32_t reg, uint32_t value)
{
    return (reg & 0xFFFF0000u) | (value & 0xFFFFu);
}

/* The drive's directory copy. */
static uint32_t directory_of(const fs_copy *c, uint16_t unit)
{
    return unit == UNIT_B ? c->dir_b : unit == UNIT_HARD ? c->dir_hard : c->dir_a;
}

/* _B_READ of the sector of the position into a1, the copy's drive: D0 the result. */
static void read_into(v2r_ctx *r, const fs_copy *c, uint32_t a1)
{
    const uint16_t unit_bits = (uint16_t)(rd16(r, c->unit) << 8);

    v2r_set_d16(r, 4, unit_bits);
    v2r_set_d16(r, 1, (uint16_t)(0x70u | unit_bits));
    v2r_set_d(r, 2, rd32(r, c->position));
    v2r_set_d(r, 3, SECTOR_SIZE);
    v2r_set_a(r, 1, a1);
    v2r_iocs(r, B_READ);
}

static void fs_read_spare(v2r_ctx *r, const fs_copy *c)
{
    read_into(r, c, c->spare_sector);
}

static void fs_read_to_buffer(v2r_ctx *r, const fs_copy *c)
{
    read_into(r, c, rd32(r, c->buffer));
}

/*
 * Reads the sector to read next (into the buffer, or the spare sector), then
 * sets the sector to read next to the one after it in the file.
 */
static void fs_read_sector(v2r_ctx *r, const fs_copy *c)
{
    const uint16_t unit = rd16(r, c->unit);
    const uint16_t sector = rd16(r, c->sector);
    const uint32_t position_low = c->position + 2u;
    uint32_t d1;
    uint32_t next;

    v2r_set_d16(r, 0, unit);
    if (unit == UNIT_HARD) {
        /* 264 sectors a cylinder, 33 a head; records from 0. */
        const uint16_t cylinder = (uint16_t)(sector / 0x108u);
        const uint16_t in_cylinder = (uint16_t)(sector % 0x108u);
        const uint16_t head = (uint16_t)(in_cylinder / 0x21u);
        const uint16_t record = (uint16_t)(in_cylinder % 0x21u);

        wr32(r, c->position, 0x01000000u);
        wr16(r, c->position, (uint16_t)(rd16(r, c->position) | cylinder));
        wr16(r, position_low, (uint16_t)(rd16(r, position_low) | (uint16_t)(head << 8)));
        wr16(r, position_low, (uint16_t)(rd16(r, position_low) | record));
        v2r_set_d(r, 2, 0x10);
        d1 = v2r_d(r, 1);
    } else {
        /* 16 sectors a cylinder, 8 a head; records from 1. */
        const uint16_t cylinder = (uint16_t)(sector / 16u);
        const uint16_t head = (uint16_t)((sector % 16u) / 8u);
        const uint16_t record = (uint16_t)((sector % 16u) % 8u);

        wr32(r, c->fat_table, unit == UNIT_A ? c->table_a : c->table_b);
        wr32(r, c->position, 0x03000000u);
        wr16(r, c->position, (uint16_t)(rd16(r, c->position) | cylinder));
        wr16(r, position_low, (uint16_t)(rd16(r, position_low) | (uint16_t)(head << 8)));
        wr16(r, position_low, (uint16_t)(rd16(r, position_low) | (uint16_t)(record + 1u)));
        d1 = (uint32_t)head << 16 | (uint32_t)(record + 1u);
    }
    v2r_set_d(r, 1, d1);
    if (rd16(r, c->to_buffer) != 0xFFFF) {
        fs_read_spare(r, c);
    } else {
        fs_read_to_buffer(r, c);
    }
    /* The next sector: the FAT entry of the cluster (sector - 9 - 2, as a word, times 2). */
    d1 = (uint32_t)(((uint32_t)sector - CLUSTER_TO_SECTOR - 2u) & 0xFFFFu) * 2u;
    v2r_set_d(r, 1, d1);
    v2r_set_a(r, 0, rd32(r, c->fat_table) + d1);
    next = rd16(r, v2r_a(r, 0));
    if (next != FILE_END) {
        next = (next + CLUSTER_TO_SECTOR) & 0xFFFFu;
    }
    v2r_set_d16(r, 0, (uint16_t)next);
    wr16(r, c->sector, (uint16_t)next);
    wr16(r, c->sector_read, 0xFFFF);
    wr16(r, c->read_count, 0);
}

/* Reads the file whose first sector is the sector to read next to the buffer, to its end. */
void fs_read_file_of(v2r_ctx *r, const fs_copy *c)
{
    wr16(r, c->to_buffer, 0xFFFF);
    do {
        fs_read_sector(r, c);
        wr32(r, c->buffer, rd32(r, c->buffer) + SECTOR_SIZE);
    } while (rd16(r, c->sector) != FILE_END);
}

/*
 * Reads count sectors from first, one after the other, to buffer (step bytes
 * apart); D0 to D7 kept around each read, as the routine saves them.
 */
static void read_sectors(v2r_ctx *r, const fs_copy *c, uint32_t buffer, uint32_t count,
                         uint16_t first, uint32_t step)
{
    uint32_t sector = first;

    wr16(r, c->to_buffer, 0xFFFF);
    wr32(r, c->buffer, buffer);
    v2r_set_d(r, 0, count);
    v2r_set_d(r, 1, sector);
    do {
        uint32_t saved[8];

        wr16(r, c->sector, (uint16_t)sector);
        for (unsigned i = 0; i < 8; ++i) {
            saved[i] = v2r_d(r, i);
        }
        fs_read_sector(r, c);
        for (unsigned i = 0; i < 8; ++i) {
            v2r_set_d(r, i, saved[i]);
        }
        wr32(r, c->buffer, rd32(r, c->buffer) + step);
        ++sector;
        v2r_set_d(r, 1, sector);
        v2r_set_d(r, 0, --count);
    } while (count != 0);
}

/* The root directory read into the drive's copy. */
static void fs_read_directory(v2r_ctx *r, const fs_copy *c)
{
    const uint16_t unit = rd16(r, c->unit);

    v2r_set_d16(r, 0, unit);
    if (unit == UNIT_HARD) {
        read_sectors(r, c, c->dir_hard, 0x40, rd16(r, c->dir_sector), HARD_SECTOR_STEP);
    } else {
        read_sectors(r, c, unit == UNIT_B ? c->dir_b : c->dir_a, 6, rd16(r, c->dir_sector),
                     SECTOR_SIZE);
    }
}

/* The FAT read into the drive's copy (one byte past a word boundary). */
static void fs_read_fat(v2r_ctx *r, const fs_copy *c)
{
    const uint16_t unit = rd16(r, c->unit);

    v2r_set_d16(r, 0, unit);
    if (unit == UNIT_HARD) {
        read_sectors(r, c, c->fat_hard, 0x50, rd16(r, c->fat_sector), HARD_SECTOR_STEP);
    } else {
        read_sectors(r, c, unit == UNIT_B ? c->fat_b : c->fat_a, 2, rd16(r, c->fat_sector),
                     SECTOR_SIZE);
    }
}

/*
 * The FAT's 12-bit entries unpacked into words, from that of cluster 2 (the
 * fourth byte of the FAT): 350 groups of six bytes, four entries each. The
 * entries are computed as the routine computes them (rotations of the bytes
 * read as words and longs), which leaves its registers so.
 */
static void fs_unpack_fat(v2r_ctx *r, const fs_copy *c)
{
    uint32_t from = rd32(r, c->fat_source) + 3u;
    uint32_t to = rd32(r, c->fat_table);
    uint32_t d2 = 0;
    uint32_t d3 = 0;
    /* Rotations and masks of each entry: much work between accesses. */
    const unsigned cost = v2r_access_cost(r, 56);

    for (unsigned group = 0; group < FAT_GROUPS; ++group) {
        /* Entry 0: the first byte, and the low half of the second. */
        d2 = ror32(rd16(r, from), 8);
        d3 = (d2 & 0x0F000000u) >> 16;
        d2 |= d3;
        wr16(r, to, (uint16_t)d2);
        /* Entry 1: the high half of the second byte, and the third. */
        d2 = rol32(rd32(r, from), 12) & 0x0FF0000Fu;
        d3 = ror32(d2, 16);
        d2 |= d3;
        wr16(r, to + 2u, (uint16_t)d2);
        from += 2u;
        /* Entries 2 and 3: the same from the fourth byte on. */
        d2 = ror32((rd32(r, from) >> 8) & 0xFFFFu, 8);
        d3 = (d2 & 0x0F000000u) >> 16;
        d2 |= d3;
        wr16(r, to + 4u, (uint16_t)d2);
        d2 = rol32(rd32(r, from), 20) & 0x0FF0000Fu;
        d3 = ror32(d2, 16);
        d2 |= d3;
        wr16(r, to + 6u, (uint16_t)d2);
        from += 4u;
        to += 8u;
    }
    v2r_set_a(r, 0, from);
    v2r_set_a(r, 1, to);
    v2r_set_d16(r, 0, 0x10);
    v2r_set_d(r, 2, d2);
    v2r_set_d(r, 3, d3);
    v2r_set_d16(r, 4, 0x10);
    v2r_set_d(r, 5, 0);
    v2r_access_cost(r, cost);
}

/* A drive's directory and FAT read and unpacked. */
static void fs_drive(v2r_ctx *r, const fs_copy *c, uint16_t unit, uint32_t fat, uint32_t table)
{
    wr16(r, c->unit, unit);
    wr32(r, c->fat_source, fat);
    wr32(r, c->fat_table, table);
    wr16(r, c->dir_sector, 5);
    fs_read_directory(r, c);
    wr16(r, c->fat_sector, 1);
    fs_read_fat(r, c);
    fs_unpack_fat(r, c);
}

void fs_drive_a_of(v2r_ctx *r, const fs_copy *c)
{
    fs_drive(r, c, UNIT_A, c->fat_a, c->table_a);
}

void fs_drive_b_of(v2r_ctx *r, const fs_copy *c)
{
    fs_drive(r, c, UNIT_B, c->fat_b, c->table_b);
}

/*
 * The entry of the name sought in the drive's directory: its number in index
 * ($FFFF: none before an empty entry or the 512th), the cluster and the size
 * (little-endian on the disk) when found. The registers left as the routine
 * leaves them: A0 the part of the name compared last, A2 the entry, D1 and
 * D3 what was compared...
 */
static void fs_find(v2r_ctx *r, const fs_copy *c)
{
    const uint32_t name = rd32(r, c->name);
    const uint16_t unit = rd16(r, c->unit);
    uint32_t entry = directory_of(c, unit);
    uint32_t d1 = rd32(r, name);
    uint32_t d3 = low_word(v2r_d(r, 3), unit);
    uint32_t a0 = name;
    uint32_t a2 = entry;

    wr32(r, c->index, 0); /* the index, and the cluster */
    for (;;) {
        int16_t index;

        d3 = rd32(r, entry) & 0xFF000000u;
        if (d3 == 0) {
            break;
        }
        if (d3 != 0xE5000000u) { /* not a deleted file */
            unsigned matched;

            for (matched = 0; matched < 3; ++matched) {
                a0 = name + 4u * matched;
                d1 = rd32(r, a0);
                a2 = entry + 4u * matched;
                d3 = rd32(r, a2);
                if (d3 != d1) {
                    break;
                }
            }
            if (matched == 3) {
                const uint16_t cluster = rd16(r, entry + 0x1Au);
                const uint32_t size = rd32(r, entry + 0x1Cu);

                wr16(r, c->cluster, (uint16_t)(cluster << 8 | cluster >> 8));
                wr32(r, c->size,
                     size << 24 | (size & 0xFF00u) << 8 | (size >> 8 & 0xFF00u) | size >> 24);
                v2r_set_a(r, 0, a0);
                v2r_set_a(r, 2, entry + 0x1Cu);
                v2r_set_d(r, 0, 0);
                v2r_set_d(r, 1, rd32(r, c->size));
                v2r_set_d16(r, 2, 0xFFFF);
                v2r_set_d(r, 3, size >> 24);
                v2r_set_d(r, 4, (uint32_t)(cluster & 0xFFu) << 24);
                v2r_set_d(r, 5, (uint32_t)(cluster & 0xFF00u) << 8);
                v2r_set_d(r, 6, (uint32_t)(cluster << 8 | cluster >> 8) & 0xFFFFu);
                return;
            }
        }
        /* The next entry, the name compared from its start again. */
        a0 = name;
        d1 = rd32(r, name);
        entry += ENTRY_SIZE;
        a2 = entry;
        index = (int16_t)(rd16(r, c->index) + 1u);
        wr16(r, c->index, (uint16_t)index);
        if (index >= ENTRIES_MAX) {
            break;
        }
    }
    wr16(r, c->index, 0xFFFF);
    v2r_set_a(r, 0, a0);
    v2r_set_a(r, 2, a2);
    v2r_set_d(r, 1, d1);
    v2r_set_d(r, 3, d3);
}

/* What the routine does when the file is not found: nothing. */
static void fs_not_found(v2r_ctx *r, const fs_copy *c)
{
    (void)r;
    (void)c;
}

/* The file named looked for: the sector to read next its first sector, 0 when it is not there. */
void fs_open_of(v2r_ctx *r, const fs_copy *c)
{
    fs_find(r, c);
    wr16(r, c->sector_read, 0);
    if (rd16(r, c->index) == 0xFFFF) {
        fs_not_found(r, c);
        wr16(r, c->sector, 0);
        return;
    }
    v2r_set_d(r, 0, low_word(v2r_d(r, 0), rd16(r, c->cluster)) + CLUSTER_TO_SECTOR);
    wr16(r, c->sector, (uint16_t)v2r_d(r, 0));
}

/* The subdirectory named read over the drive's copy of the directory. */
static void fs_read_subdirectory(v2r_ctx *r, const fs_copy *c)
{
    uint16_t unit;

    fs_open_of(r, c);
    if (rd16(r, c->index) == 0xFFFF) {
        return;
    }
    unit = rd16(r, c->unit);
    v2r_set_d16(r, 0, unit);
    wr32(r, c->buffer, directory_of(c, unit));
    fs_read_file_of(r, c);
}

/* VAL1's copy, for the other files. */
void fs_drive_a(v2r_ctx *r)
{
    fs_drive_a_of(r, &v2_fs_val1);
}

void fs_drive_b(v2r_ctx *r)
{
    fs_drive_b_of(r, &v2_fs_val1);
}

void fs_open(v2r_ctx *r)
{
    fs_open_of(r, &v2_fs_val1);
}

void fs_read_file(v2r_ctx *r)
{
    fs_read_file_of(r, &v2_fs_val1);
}

/* ---------------------------------------------------------------------------------------------
 * VAL1: the disk in a drive checked
 */

/* The file DISKNO.TXT of the wanted drive read to DISK_NUMBER (its first byte the number). */
static void fs_read_disk_number(v2r_ctx *r)
{
    const fs_copy *c = &v2_fs_val1;

    wr32(r, c->name, DISK_NUMBER_NAME);
    fs_open_of(r, c);
    if (rd16(r, c->index) == 0xFFFF) {
        return;
    }
    wr32(r, c->buffer, DISK_NUMBER);
    fs_read_file_of(r, c);
}

/* D1 for a call on the wanted drive: its unit in the high byte. */
static uint16_t wanted_unit(v2r_ctx *r)
{
    return (uint16_t)((uint16_t)(UNIT_A + rd16(r, V_DRIVE_WANTED)) << 8);
}

/*
 * The wanted drive's disk ejected, and the drive waited for until it says so.
 * The system software knows VAL1's request for a disk by the return address
 * of this _B_EJECT ($091216, in the routine's TRAP #15).
 */
static void fs_eject(v2r_ctx *r)
{
    v2r_set_d16(r, 1, wanted_unit(r));
    v2r_site(r, EJECT_RETURN);
    v2r_iocs(r, B_EJECT);
    do {
        v2r_set_d16(r, 1, wanted_unit(r));
        v2r_set_d16(r, 2, 8);
        v2r_iocs(r, B_DRVCHK);
    } while ((uint8_t)v2r_d(r, 0) != 0xFF);
}

/* The wanted drive waited for until a disk is in it (it loops on its entry: probes only). */
static void wait_for_disk(v2r_ctx *r)
{
    do {
        v2r_set_d16(r, 1, wanted_unit(r));
        v2r_set_d16(r, 2, 0);
        v2r_iocs(r, B_DRVCHK);
    } while ((v2r_d(r, 0) & 2u) == 0);
}

/*
 * The window that asks for disk V_DISK_WANTED in drive V_DRIVE_WANTED (its
 * place and text from the language, see lang/texts.h).
 */
static void fs_ask_disk(v2r_ctx *r)
{
    wr16(r, V_WINDOW_LEFT, v2_layout_value(V2_LAYOUT_DISK_ASK_WINDOW, 0));
    wr16(r, V_WINDOW_TOP, v2_layout_value(V2_LAYOUT_DISK_ASK_WINDOW, 1));
    wr16(r, V_WINDOW_WIDTH, v2_layout_value(V2_LAYOUT_DISK_ASK_WINDOW, 2));
    wr16(r, V_WINDOW_HEIGHT, v2_layout_value(V2_LAYOUT_DISK_ASK_WINDOW, 3));
    wr16(r, V_WINDOW_KIND, 4);
    v2r_call(r, WINDOW_OPEN);
    v2r_call(r, WINDOW_DEFINE);
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_DISK_WANTED) - 1u + 0x8260u)); /* full-width A... */
    wr16(r, v2_text_field_at(V2_TEXT_DISK_ASK, 0), (uint16_t)v2r_d(r, 0)); /* ASK_DISK */
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_DRIVE_WANTED) + 0x824Fu)); /* full-width 0, 1 */
    wr16(r, v2_text_field_at(V2_TEXT_DISK_ASK, 1), (uint16_t)v2r_d(r, 0)); /* ASK_DRIVE */
    wr32(r, V_TEXT, v2_text_at(V2_TEXT_DISK_ASK)); /* ASK_TEXT */
    wr16(r, V_TEXT_FRAME, 0xFF);
    wr16(r, V_TEXT_FLAG_A, 0xFF);
    wr16(r, V_TEXT_FLAG_B, 0xFF);
    wr16(r, V_TEXT_COLOUR, 0xF);
    wr16(r, V_WINDOW_KIND, 4);
    wr16(r, V_TEXT_SPEED, 0);
    wr16(r, V_TEXT_WAIT, 0);
    v2r_set_a(r, 0, WRITE_TEXT);
    v2r_call(r, WRITE_TEXT);
}

/* The right disk found: the window that asked for it (if any) taken away. */
static void fs_disk_found(v2r_ctx *r)
{
    if (rd16(r, V_DISK_CHANGED) == 0) {
        return;
    }
    wr16(r, V_WINDOW_KIND, 4);
    v2r_call(r, FRAME_BACK);
}

/*
 * The wanted drive made to hold the wanted disk: its directory read (six
 * times over), its DISKNO.TXT compared; when it is another disk, ejected, a
 * window asks for the right one (the first time), and the drive is waited
 * for until a disk is put in. A loading scope (native/rewrite.h); with
 * instant loading, no window: the system software puts the disk in at once.
 */
void fs_check_disk(v2r_ctx *r)
{
    const bool asked = !v2r_instant_loading(r);

    v2r_loading_begin(r);
    wr16(r, V_DISK_CHANGED, 0);
    for (;;) {
        uint16_t number;

        v2r_set_d16(r, 0, 5);
        for (int16_t tries = 5; tries >= 0; --tries) {
            const uint32_t d0 = v2r_d(r, 0);

            if (rd16(r, V_DRIVE_WANTED) == 0) {
                fs_drive_a(r);
            } else {
                fs_drive_b(r);
            }
            v2r_set_d(r, 0, low_word(d0, (uint16_t)(tries - 1)));
        }
        fs_read_disk_number(r);
        number = (uint8_t)(o_rd8(r, DISK_NUMBER) - '0');
        v2r_set_d8(r, 0, (uint8_t)number);
        v2r_set_d(r, 1, number);
        if (number == rd16(r, V_DISK_WANTED)) {
            fs_disk_found(r);
            v2r_loading_end(r);
            return;
        }
        fs_eject(r);
        if (asked && rd16(r, V_DISK_CHANGED) == 0) {
            fs_ask_disk(r);
        }
        wait_for_disk(r);
        if (asked) {
            wr16(r, V_DISK_CHANGED, 0xFF);
        }
    }
}

/* ---------------------------------------------------------------------------------------------
 * The routines
 */

/* The routines, as the game calls them, their copy as their data. */
#define AS_ROUTINE(name)                                                                           \
    static void name##_routine(v2r_ctx *r)                                                         \
    {                                                                                              \
        name(r, v2r_data(r));                                                                      \
    }

AS_ROUTINE(fs_drive_a_of)
AS_ROUTINE(fs_drive_b_of)
AS_ROUTINE(fs_open_of)
AS_ROUTINE(fs_not_found)
AS_ROUTINE(fs_read_subdirectory)
AS_ROUTINE(fs_find)
AS_ROUTINE(fs_read_directory)
AS_ROUTINE(fs_read_fat)
AS_ROUTINE(fs_unpack_fat)
AS_ROUTINE(fs_read_file_of)
AS_ROUTINE(fs_read_sector)
AS_ROUTINE(fs_read_spare)
AS_ROUTINE(fs_read_to_buffer)

/* A routine of both copies: its entry in each, its rewrite and name. */
typedef struct fs_routine {
    uint32_t val1, glang;
    void (*run)(v2r_ctx *r);
    const char *name;
} fs_routine;

#define R(val1, glang, fn, name) {val1, glang, fn##_routine, "fs_" #name}

static const fs_routine k_routines[] = {
    R(0x08C1D6, 0x042D56, fs_drive_a_of, drive_a),
    R(0x08C210, 0x042D90, fs_drive_b_of, drive_b),
    R(0x08C4DA, 0x04305A, fs_open_of, open),
    R(0x08C510, 0x043090, fs_not_found, not_found),
    R(0x08C6BA, 0x04323A, fs_read_subdirectory, read_subdirectory),
    R(0x08C70E, 0x04328E, fs_find, find),
    R(0x08C844, 0x0433C4, fs_read_directory, read_directory),
    R(0x08C8F6, 0x043476, fs_read_fat, read_fat),
    R(0x08C9A8, 0x043528, fs_unpack_fat, unpack_fat),
    R(0x08CAA2, 0x043622, fs_read_file_of, read_file),
    R(0x08CAC2, 0x043642, fs_read_sector, read_sector),
    R(0x08CC24, 0x0437A4, fs_read_spare, read_spare),
    R(0x08CC4A, 0x0437CA, fs_read_to_buffer, read_to_buffer),
};

#define S(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

/* VAL1's own: the check of the disk. */
static const v2r_routine k_val1_routines[] = {
    S(0x091188, fs_check_disk),       S(0x0911EE, fs_disk_found), S(0x091206, fs_eject),
    S(0x09124E, fs_read_disk_number), S(0x091284, fs_ask_disk),
};

size_t v2_file_system_routines(v2r_routine *out)
{
    static const struct {
        const char *module;
        const fs_copy *copy;
    } copies[] = {{"VAL1", &v2_fs_val1}, {"GLANG", &v2_fs_glang}};
    const size_t own = sizeof k_val1_routines / sizeof k_val1_routines[0];
    size_t n = 0;

    for (size_t c = 0; c < sizeof copies / sizeof copies[0]; ++c) {
        for (size_t i = 0; i < sizeof k_routines / sizeof k_routines[0]; ++i) {
            if (out != NULL) {
                const v2r_routine routine = {copies[c].module,
                                             c == 0 ? k_routines[i].val1 : k_routines[i].glang,
                                             k_routines[i].run,
                                             k_routines[i].name,
                                             copies[c].copy,
                                             0,
                                             false,
                                             0,
                                             false, false};

                out[n] = routine;
            }
            ++n;
        }
    }
    for (size_t i = 0; i < own; ++i) {
        if (out != NULL) {
            out[n] = k_val1_routines[i];
        }
        ++n;
    }
    return n;
}

/* The wait for a disk loops on its first instruction: compared by probes only. */
const v2r_routine v2_file_system_probes[] = {
    {"VAL1", 0x091232, wait_for_disk, "fs_wait_for_disk", NULL, 0, false, 0, false, false},
};
const size_t v2_file_system_probes_count =
    sizeof v2_file_system_probes / sizeof v2_file_system_probes[0];
