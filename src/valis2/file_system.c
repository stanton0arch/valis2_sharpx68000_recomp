/*
 * VAL1's second file reader (act.h): a copy of the root directory and of the
 * FAT of a floppy disk kept in memory, files read sector after sector.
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
 */
#include "valis2/act.h"

enum {
    V_UNIT = 0x08CC70,       /* word: $90 drive A, $91 drive B, $80 hard disk */
    V_FAT_SOURCE = 0x08CCA4, /* long: the FAT as read (12-bit entries) */
    V_FAT_TABLE = 0x08CCA8,  /* long: the FAT unpacked into words */
    V_DIR_SECTOR = 0x08C840, /* word: the directory's first sector */
    V_FAT_SECTOR = 0x08C842, /* word: the FAT's */
    V_SECTOR = 0x08C70C,     /* word: the sector to read next, $FFF: the file is read */
    V_INDEX = 0x08C838,      /* word: the entry found, $FFFF: none */
    V_CLUSTER = 0x08C83A,    /* word: its first cluster */
    V_SIZE = 0x08C83C,       /* long: its size */
    V_NAME = 0x08CA38,       /* long: the name sought (8 + 3 characters, an attribute) */
    V_BUFFER = 0x08CC78,     /* long: where the next sector goes */
    V_TO_BUFFER = 0x08CC20,  /* word: $FFFF: sectors go to V_BUFFER, else to SPARE_SECTOR */
    V_POSITION = 0x08CC72,   /* long: _B_READ's D2 (size code, cylinder, head, record) */
    V_POSITION_LOW = 0x08CC74,
    V_SECTOR_READ = 0x08CC1E, /* word: set by a sector read */
    V_READ_COUNT = 0x08CC76,  /* word: cleared by a sector read */
    SPARE_SECTOR = 0x0D2A6C,
    V_DISK_CHANGED = 0x09EB88, /* word: set once the window asked for a disk */
    V_DISK_WANTED = 0x091184,  /* word: the disk number the drive must hold */
    V_DRIVE_WANTED = 0x091186, /* word: 0 drive A, else B */
    DISK_NUMBER = 0x09EB8A,    /* the file DISKNO.TXT read: its first character */
    DISK_NUMBER_NAME = 0x091276,
    SUBDIRECTORY_NAME = 0x0916B4,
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
    UNIT_A = 0x90,
    UNIT_B = 0x91,
    UNIT_HARD = 0x80,
    DIR_A = 0x0CCA6C, /* the directories */
    DIR_B = 0x0CE26C,
    DIR_HARD = 0x0CFA6C,
    FAT_A = 0x0CFA6D, /* the FATs as read */
    FAT_B = 0x0D126D,
    FAT_HARD = 0x0D2A6C,
    TABLE_A = 0x0D066C, /* and unpacked */
    TABLE_B = 0x0D1E6C,
    ENTRY_SIZE = 0x20,
    ENTRIES_MAX = 0x200,
    FILE_END = 0xFFF,
    CLUSTER_TO_SECTOR = 9,
    SECTOR_SIZE = 0x400,
    HARD_SECTOR_STEP = 0x100,
    FAT_GROUPS = 0x15E, /* groups of four entries unpacked */
    B_READ = 0x46,
    B_DRVCHK = 0x4E,
    B_EJECT = 0x4F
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

/* _B_READ of the sector of V_POSITION into a1, drive V_UNIT: D0 the result. */
static void read_into(v2r_ctx *r, uint32_t a1)
{
    const uint16_t unit_bits = (uint16_t)(rd16(r, V_UNIT) << 8);

    v2r_set_d16(r, 4, unit_bits);
    v2r_set_d16(r, 1, (uint16_t)(0x70u | unit_bits));
    v2r_set_d(r, 2, rd32(r, V_POSITION));
    v2r_set_d(r, 3, SECTOR_SIZE);
    v2r_set_a(r, 1, a1);
    v2r_iocs(r, B_READ);
}

static void fs_read_spare(v2r_ctx *r)
{
    read_into(r, SPARE_SECTOR);
}

static void fs_read_to_buffer(v2r_ctx *r)
{
    read_into(r, rd32(r, V_BUFFER));
}

/*
 * Reads the sector V_SECTOR (into V_BUFFER, or the spare sector), then sets
 * V_SECTOR to the sector after it in the file.
 */
static void fs_read_sector(v2r_ctx *r)
{
    const uint16_t unit = rd16(r, V_UNIT);
    const uint16_t sector = rd16(r, V_SECTOR);
    uint32_t d1;
    uint32_t next;

    v2r_set_d16(r, 0, unit);
    if (unit == UNIT_HARD) {
        /* 264 sectors a cylinder, 33 a head; records from 0. */
        const uint16_t cylinder = (uint16_t)(sector / 0x108u);
        const uint16_t in_cylinder = (uint16_t)(sector % 0x108u);
        const uint16_t head = (uint16_t)(in_cylinder / 0x21u);
        const uint16_t record = (uint16_t)(in_cylinder % 0x21u);

        wr32(r, V_POSITION, 0x01000000u);
        wr16(r, V_POSITION, (uint16_t)(rd16(r, V_POSITION) | cylinder));
        wr16(r, V_POSITION_LOW, (uint16_t)(rd16(r, V_POSITION_LOW) | (uint16_t)(head << 8)));
        wr16(r, V_POSITION_LOW, (uint16_t)(rd16(r, V_POSITION_LOW) | record));
        v2r_set_d(r, 2, 0x10);
        d1 = v2r_d(r, 1);
    } else {
        /* 16 sectors a cylinder, 8 a head; records from 1. */
        const uint16_t cylinder = (uint16_t)(sector / 16u);
        const uint16_t head = (uint16_t)((sector % 16u) / 8u);
        const uint16_t record = (uint16_t)((sector % 16u) % 8u);

        wr32(r, V_FAT_TABLE, unit == UNIT_A ? TABLE_A : TABLE_B);
        wr32(r, V_POSITION, 0x03000000u);
        wr16(r, V_POSITION, (uint16_t)(rd16(r, V_POSITION) | cylinder));
        wr16(r, V_POSITION_LOW, (uint16_t)(rd16(r, V_POSITION_LOW) | (uint16_t)(head << 8)));
        wr16(r, V_POSITION_LOW, (uint16_t)(rd16(r, V_POSITION_LOW) | (uint16_t)(record + 1u)));
        d1 = (uint32_t)head << 16 | (uint32_t)(record + 1u);
    }
    v2r_set_d(r, 1, d1);
    if (rd16(r, V_TO_BUFFER) != 0xFFFF) {
        fs_read_spare(r);
    } else {
        fs_read_to_buffer(r);
    }
    /* The next sector: the FAT entry of the cluster (sector - 9 - 2, as a word, times 2). */
    d1 = (uint32_t)(((uint32_t)sector - CLUSTER_TO_SECTOR - 2u) & 0xFFFFu) * 2u;
    v2r_set_d(r, 1, d1);
    v2r_set_a(r, 0, rd32(r, V_FAT_TABLE) + d1);
    next = rd16(r, v2r_a(r, 0));
    if (next != FILE_END) {
        next = (next + CLUSTER_TO_SECTOR) & 0xFFFFu;
    }
    v2r_set_d16(r, 0, (uint16_t)next);
    wr16(r, V_SECTOR, (uint16_t)next);
    wr16(r, V_SECTOR_READ, 0xFFFF);
    wr16(r, V_READ_COUNT, 0);
}

/* Reads the file whose first sector is V_SECTOR to V_BUFFER, to its end. */
void fs_read_file(v2r_ctx *r)
{
    wr16(r, V_TO_BUFFER, 0xFFFF);
    do {
        fs_read_sector(r);
        wr32(r, V_BUFFER, rd32(r, V_BUFFER) + SECTOR_SIZE);
    } while (rd16(r, V_SECTOR) != FILE_END);
}

/*
 * Reads count sectors from first, one after the other, to buffer (step bytes
 * apart); D0 to D7 kept around each read, as the routine saves them.
 */
static void read_sectors(v2r_ctx *r, uint32_t buffer, uint32_t count, uint16_t first, uint32_t step)
{
    uint32_t sector = first;

    wr16(r, V_TO_BUFFER, 0xFFFF);
    wr32(r, V_BUFFER, buffer);
    v2r_set_d(r, 0, count);
    v2r_set_d(r, 1, sector);
    do {
        uint32_t saved[8];

        wr16(r, V_SECTOR, (uint16_t)sector);
        for (unsigned i = 0; i < 8; ++i) {
            saved[i] = v2r_d(r, i);
        }
        fs_read_sector(r);
        for (unsigned i = 0; i < 8; ++i) {
            v2r_set_d(r, i, saved[i]);
        }
        wr32(r, V_BUFFER, rd32(r, V_BUFFER) + step);
        ++sector;
        v2r_set_d(r, 1, sector);
        v2r_set_d(r, 0, --count);
    } while (count != 0);
}

/* The root directory read into the drive's copy. */
static void fs_read_directory(v2r_ctx *r)
{
    const uint16_t unit = rd16(r, V_UNIT);

    v2r_set_d16(r, 0, unit);
    if (unit == UNIT_HARD) {
        read_sectors(r, DIR_HARD, 0x40, rd16(r, V_DIR_SECTOR), HARD_SECTOR_STEP);
    } else {
        read_sectors(r, unit == UNIT_B ? DIR_B : DIR_A, 6, rd16(r, V_DIR_SECTOR), SECTOR_SIZE);
    }
}

/* The FAT read into the drive's copy (one byte past a word boundary). */
static void fs_read_fat(v2r_ctx *r)
{
    const uint16_t unit = rd16(r, V_UNIT);

    v2r_set_d16(r, 0, unit);
    if (unit == UNIT_HARD) {
        read_sectors(r, FAT_HARD, 0x50, rd16(r, V_FAT_SECTOR), HARD_SECTOR_STEP);
    } else {
        read_sectors(r, unit == UNIT_B ? FAT_B : FAT_A, 2, rd16(r, V_FAT_SECTOR), SECTOR_SIZE);
    }
}

/*
 * The FAT's 12-bit entries unpacked into words, from that of cluster 2 (the
 * fourth byte of the FAT): 350 groups of six bytes, four entries each. The
 * entries are computed as the routine computes them (rotations of the bytes
 * read as words and longs), which leaves its registers so.
 */
static void fs_unpack_fat(v2r_ctx *r)
{
    uint32_t from = rd32(r, V_FAT_SOURCE) + 3u;
    uint32_t to = rd32(r, V_FAT_TABLE);
    uint32_t d2 = 0;
    uint32_t d3 = 0;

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
}

/* A drive's directory and FAT read and unpacked. */
static void fs_drive(v2r_ctx *r, uint16_t unit, uint32_t fat, uint32_t table)
{
    wr16(r, V_UNIT, unit);
    wr32(r, V_FAT_SOURCE, fat);
    wr32(r, V_FAT_TABLE, table);
    wr16(r, V_DIR_SECTOR, 5);
    fs_read_directory(r);
    wr16(r, V_FAT_SECTOR, 1);
    fs_read_fat(r);
    fs_unpack_fat(r);
}

void fs_drive_a(v2r_ctx *r)
{
    fs_drive(r, UNIT_A, FAT_A, TABLE_A);
}

void fs_drive_b(v2r_ctx *r)
{
    fs_drive(r, UNIT_B, FAT_B, TABLE_B);
}

/*
 * The entry of the name V_NAME in the drive's directory: V_INDEX its number
 * ($FFFF: none before an empty entry or the 512th), V_CLUSTER and V_SIZE
 * (little-endian on the disk) when found. The registers left as the routine
 * leaves them: A0 the part of the name compared last, A2 the entry, D1 and
 * D3 what was compared...
 */
static void fs_find(v2r_ctx *r)
{
    const uint32_t name = rd32(r, V_NAME);
    const uint16_t unit = rd16(r, V_UNIT);
    uint32_t entry = unit == UNIT_B ? DIR_B : unit == UNIT_HARD ? DIR_HARD : DIR_A;
    uint32_t d1 = rd32(r, name);
    uint32_t d3 = low_word(v2r_d(r, 3), unit);
    uint32_t a0 = name;
    uint32_t a2 = entry;

    wr32(r, V_INDEX, 0); /* the index, and the cluster */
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

                wr16(r, V_CLUSTER, (uint16_t)(cluster << 8 | cluster >> 8));
                wr32(r, V_SIZE,
                     size << 24 | (size & 0xFF00u) << 8 | (size >> 8 & 0xFF00u) | size >> 24);
                v2r_set_a(r, 0, a0);
                v2r_set_a(r, 2, entry + 0x1Cu);
                v2r_set_d(r, 0, 0);
                v2r_set_d(r, 1, rd32(r, V_SIZE));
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
        index = (int16_t)(rd16(r, V_INDEX) + 1u);
        wr16(r, V_INDEX, (uint16_t)index);
        if (index >= ENTRIES_MAX) {
            break;
        }
    }
    wr16(r, V_INDEX, 0xFFFF);
    v2r_set_a(r, 0, a0);
    v2r_set_a(r, 2, a2);
    v2r_set_d(r, 1, d1);
    v2r_set_d(r, 3, d3);
}

/* What the routine does when the file is not found: nothing. */
static void fs_not_found(v2r_ctx *r)
{
    (void)r;
}

/* The file V_NAME looked for: V_SECTOR its first sector, 0 when it is not there. */
void fs_open(v2r_ctx *r)
{
    fs_find(r);
    wr16(r, V_SECTOR_READ, 0);
    if (rd16(r, V_INDEX) == 0xFFFF) {
        fs_not_found(r);
        wr16(r, V_SECTOR, 0);
        return;
    }
    v2r_set_d(r, 0, low_word(v2r_d(r, 0), rd16(r, V_CLUSTER)) + CLUSTER_TO_SECTOR);
    wr16(r, V_SECTOR, (uint16_t)v2r_d(r, 0));
}

/* The subdirectory V_NAME read over the drive's copy of the directory. */
static void fs_read_subdirectory(v2r_ctx *r)
{
    uint16_t unit;

    fs_open(r);
    if (rd16(r, V_INDEX) == 0xFFFF) {
        return;
    }
    unit = rd16(r, V_UNIT);
    v2r_set_d16(r, 0, unit);
    wr32(r, V_BUFFER, unit == UNIT_B ? DIR_B : unit == UNIT_HARD ? DIR_HARD : DIR_A);
    fs_read_file(r);
}

/* The file DISKNO.TXT of the wanted drive read to DISK_NUMBER (its first byte the number). */
static void fs_read_disk_number(v2r_ctx *r)
{
    wr32(r, V_NAME, DISK_NUMBER_NAME);
    fs_open(r);
    if (rd16(r, V_INDEX) == 0xFFFF) {
        return;
    }
    wr32(r, V_BUFFER, DISK_NUMBER);
    fs_read_file(r);
}

/* D1 for a call on the wanted drive: its unit in the high byte. */
static uint16_t wanted_unit(v2r_ctx *r)
{
    return (uint16_t)((uint16_t)(UNIT_A + rd16(r, V_DRIVE_WANTED)) << 8);
}

/* The wanted drive's disk ejected, and the drive waited for until it says so. */
static void fs_eject(v2r_ctx *r)
{
    v2r_set_d16(r, 1, wanted_unit(r));
    v2r_iocs(r, B_EJECT);
    do {
        v2r_set_d16(r, 1, wanted_unit(r));
        v2r_set_d16(r, 2, 8);
        v2r_iocs(r, B_DRVCHK);
    } while ((uint8_t)v2r_d(r, 0) != 0xFF);
}

/* The wanted drive waited for until a disk is in it (not attached: it loops on its entry). */
static void wait_for_disk(v2r_ctx *r)
{
    do {
        v2r_set_d16(r, 1, wanted_unit(r));
        v2r_set_d16(r, 2, 0);
        v2r_iocs(r, B_DRVCHK);
    } while ((v2r_d(r, 0) & 2u) == 0);
}

/* The window that asks for disk V_DISK_WANTED in drive V_DRIVE_WANTED. */
static void fs_ask_disk(v2r_ctx *r)
{
    wr16(r, V_WINDOW_LEFT, 8);
    wr16(r, V_WINDOW_TOP, 0xD);
    wr16(r, V_WINDOW_WIDTH, 0x17);
    wr16(r, V_WINDOW_HEIGHT, 0x10);
    wr16(r, V_WINDOW_KIND, 4);
    v2r_call(r, WINDOW_OPEN);
    v2r_call(r, WINDOW_DEFINE);
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_DISK_WANTED) - 1u + 0x8260u)); /* full-width A... */
    wr16(r, ASK_DISK, (uint16_t)v2r_d(r, 0));
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_DRIVE_WANTED) + 0x824Fu)); /* full-width 0, 1 */
    wr16(r, ASK_DRIVE, (uint16_t)v2r_d(r, 0));
    wr32(r, V_TEXT, ASK_TEXT);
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
 * for until a disk is put in.
 */
void fs_check_disk(v2r_ctx *r)
{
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
            return;
        }
        fs_eject(r);
        if (rd16(r, V_DISK_CHANGED) == 0) {
            fs_ask_disk(r);
        }
        wait_for_disk(r);
        wr16(r, V_DISK_CHANGED, 0xFF);
    }
}

#define S(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false}

const v2r_routine v2_file_system_table[] = {
    S(0x08C1D6, fs_drive_a),        S(0x08C210, fs_drive_b),           S(0x08C4DA, fs_open),
    S(0x08C510, fs_not_found),      S(0x08C6BA, fs_read_subdirectory), S(0x08C70E, fs_find),
    S(0x08C844, fs_read_directory), S(0x08C8F6, fs_read_fat),          S(0x08C9A8, fs_unpack_fat),
    S(0x08CAA2, fs_read_file),      S(0x08CAC2, fs_read_sector),       S(0x08CC24, fs_read_spare),
    S(0x08CC4A, fs_read_to_buffer), S(0x091188, fs_check_disk),        S(0x0911EE, fs_disk_found),
    S(0x091206, fs_eject),          S(0x09124E, fs_read_disk_number),  S(0x091284, fs_ask_disk),
};

const size_t v2_file_system_table_count =
    sizeof v2_file_system_table / sizeof v2_file_system_table[0];
