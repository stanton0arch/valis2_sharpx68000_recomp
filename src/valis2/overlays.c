/*
 * The overlays (game.h): how VAL1 loads one (ACT3-5, MMODE, ENDING) and runs
 * it, and what every overlay starts with.
 *
 * VAL1 and the overlays each carry a copy of a disk reader of their own (the
 * reading parts of the reader of files.c, whose computing parts are
 * rewritten there): per drive, a copy of the FAT (sectors 1-2) and of the
 * root directory (sectors 5-10) read with IOCS _B_READ, then a file read
 * cluster after cluster (a cluster is a sector of 1024 bytes, sector =
 * cluster + 9). When a read fails, the disk is ejected and the reader waits
 * for one to be put in and taken out again (an error message is chosen but
 * never shown), then reads the tables again. VAL1's copy also lists the
 * clusters it reads at $100000.
 *
 * An overlay begins the same way in ACT3, ACT4, ACT5 and MMODE: the NMI and
 * TRAP #8-#14 vectors kept and pointed at handlers of its own (which do
 * nothing, but for the NMI's reset of its flag, a layer switch on TRAP #10
 * and a flag in D7 on TRAP #14), the frame interrupt taken away, the video
 * controller kept, every palette cleared, the 512x512 mode of 31 kHz set.
 */
#include "valis2/game.h"

/* Where one copy of the reader keeps its things (listing addresses). */
typedef struct overlay_reader {
    uint32_t drive;       /* word: the drive the files are read from */
    uint32_t sector;      /* word: the sector to read next */
    uint32_t size;        /* long: the size of the file being read */
    uint32_t fat;         /* the FAT of each drive, $800 bytes apiece */
    uint32_t directory;   /* the root directory of each drive, $1800 bytes apiece */
    uint32_t buffer;      /* a sector, for the reads of less than 1024 bytes */
    uint32_t clusters;    /* VAL1: where the clusters read are listed (0: not listed) */
    uint32_t messages[4]; /* the messages of the read errors -1, -2, -3 and others */
    /* The routines of the reader rewritten in files.c, called translated. */
    uint32_t find_file, next_cluster, sector_parameters;
} overlay_reader;

static const overlay_reader k_val1 = {
    0x0C9A62, 0x0C9A64, 0x0C9A5E, 0xE78000,
    0xE79000, 0x0C9A6C, 0x100000, {0x09C71E, 0x09C731, 0x09C747, 0x09C75E},
    0x08F514, 0x08F552, 0x08F63C};
static const overlay_reader k_mmode = {
    0x00D322, 0x00D324, 0x00931E, 0x009322,
    0x00A322, 0x00D32C, 0,        {0x009294, 0x0092A7, 0x0092BD, 0x0092D4},
    0x0087AA, 0x0087E8, 0x0088D2};
static const overlay_reader k_act3 = {
    0x01197C, 0x01197E, 0x00D978, 0x00D97C,
    0x00E97C, 0x011986, 0,        {0x00D4B2, 0x00D4C5, 0x00D4DB, 0x00D4F2},
    0x00B0E4, 0x00B122, 0x00B20C};
static const overlay_reader k_act4 = {
    0x0124C0, 0x0124C2, 0x00E4BC, 0x00E4C0,
    0x00F4C0, 0x0124CA, 0,        {0x00DFDE, 0x00DFF1, 0x00E007, 0x00E01E},
    0x00B92C, 0x00B96A, 0x00BA54};
static const overlay_reader k_act5 = {
    0x01BE14, 0x01BE16, 0x017E10, 0x017E14,
    0x018E14, 0x01BE1E, 0,        {0x017906, 0x017919, 0x01792F, 0x017946},
    0x010A36, 0x010A74, 0x010B5E};
static const overlay_reader k_ending = {
    0x018718, 0x01871A, 0x014714, 0x014718,
    0x015718, 0x018722, 0,        {0x0122BC, 0x0122CF, 0x0122E5, 0x0122FC},
    0x009DE0, 0x009E1E, 0x009F08};

enum {
    SECTOR_SIZE = 0x400,
    FAT_COPY = 0x800,
    DIRECTORY_COPY = 0x1800,
    CLUSTER_TO_SECTOR = 9,
    LAST_CLUSTER = 0xFFF,
    STATUS_INSERTED = 4 /* _B_DRVCHK: bit 2 */
};

static const overlay_reader *reader(const v2r_ctx *r)
{
    return v2r_data(r);
}

static uint16_t drive_of(v2r_ctx *r, const overlay_reader *f)
{
    return v2r_rd16(r, f->drive);
}

/* The unit of _B_READ, _B_DRVCHK, _B_EJECT for the reader's drive: $9000 + drive << 8. */
static uint16_t unit_of(v2r_ctx *r, const overlay_reader *f)
{
    return (uint16_t)((uint16_t)(drive_of(r, f) << 8) + 0x9000u);
}

/* ---------------------------------------------------------------------------------------------
 * Sectors
 */

/*
 * D3 bytes of the reader's sector read to A1 (a whole sector straight there,
 * less through the buffer); D0 what _B_READ returns (unchanged when D3 is 0).
 * The other registers are kept.
 */
static void read_sector(v2r_ctx *r, const overlay_reader *f)
{
    const game_registers kept = game_keep(r);
    const uint16_t bytes = (uint16_t)v2r_d(r, 3);
    const uint32_t to = v2r_a(r, 1);

    if (bytes == SECTOR_SIZE) {
        v2r_call(r, f->sector_parameters);
        v2r_iocs(r, 0x46); /* _B_READ */
    } else if ((int16_t)(uint16_t)(bytes - 1u) >= 0) {
        v2r_set_d16(r, 3, (uint16_t)(bytes - 1u)); /* what _B_READ is given */
        v2r_set_a(r, 1, f->buffer);
        v2r_call(r, f->sector_parameters);
        v2r_iocs(r, 0x46);
        for (uint32_t i = 0; i < bytes; ++i) {
            v2r_wr8(r, to + i, v2r_rd8(r, f->buffer + i));
        }
    }
    game_restore(r, &kept, 0x0E, 0x03);
}

static void read_sector_routine(v2r_ctx *r)
{
    read_sector(r, reader(r));
}

/*
 * The next sector of the D5 bytes left read to A1: D0 = 0 and A1, D5 and the
 * sector moved on a sector, or D0 = -2 when the read failed. D3 is left with
 * the bytes read.
 */
static void advance(v2r_ctx *r, const overlay_reader *f)
{
    uint32_t bytes = SECTOR_SIZE;

    if (!((int32_t)v2r_d(r, 5) > (int32_t)bytes)) {
        bytes = v2r_d(r, 5);
    }
    v2r_set_d(r, 3, bytes);
    read_sector(r, f);
    if ((v2r_d(r, 0) & 0xF0000000u) != 0) {
        v2r_set_d(r, 0, 0xFFFFFFFEu);
        return;
    }
    v2r_wr16(r, f->sector, (uint16_t)(v2r_rd16(r, f->sector) + 1u));
    v2r_set_a(r, 1, v2r_a(r, 1) + SECTOR_SIZE);
    v2r_set_d(r, 5, v2r_d(r, 5) - SECTOR_SIZE);
    v2r_set_d(r, 0, 0);
}

static void advance_routine(v2r_ctx *r)
{
    advance(r, reader(r));
}

/* ---------------------------------------------------------------------------------------------
 * The tables of a drive, a file
 */

/* The FAT and the directory of the reader's drive read; D0 = 0, or < 0 when a read failed. */
static void read_tables(v2r_ctx *r, const overlay_reader *f)
{
    const game_registers kept = game_keep(r);
    const uint16_t drive = drive_of(r, f);
    uint32_t offset;

    offset = (uint32_t)drive * FAT_COPY;
    v2r_set_d(r, 0, offset);
    v2r_set_a(r, 1, game_indexed(f->fat, offset));
    v2r_set_d(r, 5, FAT_COPY);
    v2r_wr16(r, f->sector, 1);
    for (unsigned n = 0; n < 2; ++n) {
        advance(r, f);
        if ((int32_t)v2r_d(r, 0) < 0) {
            game_restore(r, &kept, 0xFE, 0x7F);
            return;
        }
    }
    offset = (uint32_t)drive_of(r, f) * DIRECTORY_COPY;
    v2r_set_d(r, 0, offset);
    v2r_set_a(r, 1, game_indexed(f->directory, offset));
    v2r_set_d(r, 5, DIRECTORY_COPY);
    v2r_wr16(r, f->sector, 5);
    for (unsigned n = 0; n < 6; ++n) {
        advance(r, f);
        if ((int32_t)v2r_d(r, 0) < 0) {
            game_restore(r, &kept, 0xFE, 0x7F);
            return;
        }
    }
    v2r_set_d(r, 0, 0);
    game_restore(r, &kept, 0xFE, 0x7F);
}

static void read_tables_routine(v2r_ctx *r)
{
    read_tables(r, reader(r));
}

/*
 * The file named at A0 read to A1: D0 its size, -1 when it is not in the
 * directory, -2 when a read failed. The other registers are kept.
 */
static void read_file(v2r_ctx *r, const overlay_reader *f)
{
    const game_registers kept = game_keep(r);
    uint32_t entry;
    uint32_t size;
    uint32_t listed = f->clusters;
    uint16_t cluster;

    v2r_call(r, f->find_file);
    if ((int32_t)v2r_d(r, 0) < 0) {
        game_restore(r, &kept, 0xFE, 0x7F);
        return;
    }
    entry = v2r_a(r, 2);
    cluster = (uint16_t)(v2r_rd8(r, entry + 0x1Bu) << 8 | v2r_rd8(r, entry + 0x1Au));
    v2r_set_d16(r, 6, cluster);
    size = (uint32_t)v2r_rd8(r, entry + 0x1Fu) << 24 | (uint32_t)v2r_rd8(r, entry + 0x1Eu) << 16 |
           (uint32_t)v2r_rd8(r, entry + 0x1Du) << 8 | v2r_rd8(r, entry + 0x1Cu);
    v2r_set_d(r, 5, size);
    v2r_wr32(r, f->size, size);
    do {
        if (listed != 0) {
            v2r_wr16(r, listed, cluster);
            listed += 2;
        }
        v2r_set_d16(r, 0, (uint16_t)(cluster + CLUSTER_TO_SECTOR));
        v2r_wr16(r, f->sector, (uint16_t)(cluster + CLUSTER_TO_SECTOR));
        advance(r, f);
        if ((int32_t)v2r_d(r, 0) < 0) {
            game_restore(r, &kept, 0xFE, 0x7F);
            return;
        }
        v2r_call(r, f->next_cluster);
        cluster = (uint16_t)v2r_d(r, 6);
    } while (cluster != LAST_CLUSTER);
    v2r_set_d(r, 0, v2r_rd32(r, f->size));
    game_restore(r, &kept, 0xFE, 0x7F);
}

static void read_file_routine(v2r_ctx *r)
{
    read_file(r, reader(r));
}

/* ---------------------------------------------------------------------------------------------
 * The disk asked for again
 */

/* IOCS _B_DRVCHK of the reader's drive, D0 its mode (then its status); the rest kept. */
static void drive_check(v2r_ctx *r, const overlay_reader *f)
{
    const game_registers kept = game_keep(r);

    v2r_set_d(r, 2, v2r_d(r, 0));
    v2r_set_d16(r, 1, unit_of(r, f));
    v2r_iocs(r, 0x4E);
    game_restore(r, &kept, 0xFE, 0x7F);
}

static void drive_check_routine(v2r_ctx *r)
{
    drive_check(r, reader(r));
}

/* The disk ejected, then a disk put in and taken out (bit 2 of the status set, then clear). */
static void eject(v2r_ctx *r, const overlay_reader *f)
{
    const game_registers kept = game_keep(r);

    v2r_set_d16(r, 1, unit_of(r, f));
    v2r_iocs(r, 0x4F); /* _B_EJECT */
    do {
        v2r_set_d(r, 0, 0);
        drive_check(r, f);
        v2r_set_d16(r, 0, (uint16_t)(v2r_d(r, 0) & STATUS_INSERTED));
    } while ((uint16_t)v2r_d(r, 0) == 0);
    do {
        v2r_set_d(r, 0, 0);
        drive_check(r, f);
        v2r_set_d16(r, 0, (uint16_t)(v2r_d(r, 0) & STATUS_INSERTED));
    } while ((uint16_t)v2r_d(r, 0) != 0);
    game_restore(r, &kept, 0xFE, 0x7F);
}

static void eject_routine(v2r_ctx *r)
{
    eject(r, reader(r));
}

static void eject_wait(v2r_ctx *r, const overlay_reader *f);

/* The tables read, the disk asked for again until they are. */
static void tables_until_read(v2r_ctx *r, const overlay_reader *f)
{
    for (;;) {
        read_tables(r, f);
        if ((int32_t)v2r_d(r, 0) >= 0) {
            return;
        }
        eject_wait(r, f);
    }
}

/* The file read, likewise. */
static void file_until_read(v2r_ctx *r, const overlay_reader *f)
{
    for (;;) {
        read_file(r, f);
        if ((int32_t)v2r_d(r, 0) >= 0) {
            return;
        }
        eject_wait(r, f);
    }
}

/*
 * After a read error D0 (-1, -2, -3, other): its message chosen (A1, never
 * shown), the disk asked for again, the tables read again. The registers are
 * kept.
 */
static void eject_wait(v2r_ctx *r, const overlay_reader *f)
{
    const game_registers kept = game_keep(r);
    const uint16_t error = (uint16_t)v2r_d(r, 0);
    unsigned message = 3;

    if (error == 0xFFFF) {
        message = 0;
    } else if (error == 0xFFFE) {
        message = 1;
    } else if (error == 0xFFFD) {
        message = 2;
    }
    v2r_set_a(r, 1, f->messages[message]);
    eject(r, f);
    tables_until_read(r, f);
    game_restore(r, &kept, GAME_ALL_D, GAME_ALL_A);
}

static void eject_wait_routine(v2r_ctx *r)
{
    eject_wait(r, reader(r));
}

/* A routine of a reader tried until it works, and the routine that asks for the disk again. */
typedef struct reader_tries {
    uint32_t routine;
    uint32_t eject_wait;
} reader_tries;

/*
 * The reader's routine called until D0 says it worked (>= 0), the disk asked
 * for again between two tries; both called as the loop calls them.
 */
static void tries(v2r_ctx *r)
{
    const reader_tries *t = v2r_data(r);

    for (;;) {
        v2r_call(r, t->routine);
        if ((int32_t)v2r_d(r, 0) >= 0) {
            return;
        }
        v2r_call(r, t->eject_wait);
    }
}

static const reader_tries k_tries_val1_tables = {0x08F372, 0x08F32C};
static const reader_tries k_tries_val1_file = {0x08F4A8, 0x08F32C};
static const reader_tries k_tries_mmode_tables = {0x008610, 0x0085CA};
static const reader_tries k_tries_mmode_entry = {0x0086E8, 0x0085CA};
static const reader_tries k_tries_mmode_file = {0x008746, 0x0085CA};
static const reader_tries k_tries_act3_tables = {0x00AF4A, 0x00AF04};
static const reader_tries k_tries_act3_entry = {0x00B022, 0x00AF04};
static const reader_tries k_tries_act3_file = {0x00B080, 0x00AF04};
static const reader_tries k_tries_act4_tables = {0x00B792, 0x00B74C};
static const reader_tries k_tries_act4_file = {0x00B8C8, 0x00B74C};
static const reader_tries k_tries_act5_tables = {0x01089C, 0x010856};
static const reader_tries k_tries_act5_entry = {0x010974, 0x010856};
static const reader_tries k_tries_act5_file = {0x0109D2, 0x010856};

/* ---------------------------------------------------------------------------------------------
 * VAL1: an overlay loaded and run
 */

enum {
    OVERLAY_FILES = 0x09C6C8,  /* longs: per overlay, its flag, its drive, then its name */
    OVERLAY_HEADER = 0x007FE4, /* the overlay unpacked from here (its .Z header), run at $8000 */
    OVERLAY_START = 0x008000,
    OVERLAY_PACKED = 0xE60000, /* read to text VRAM plane 3 */
    UNPACK = 0x08F0BE          /* VAL1's LZSS decoder (A1 packed, A2 out), lzss.c */
};

/*
 * Overlay D0 (0-4): the music stopped first when its flag says so, the
 * tables of its drive read, its file read to text VRAM, unpacked to $7FE4
 * (a loading scope, see native/rewrite.h), run (A0 a buffer of VAL1); D0 = 0
 * after it, -1 for no such overlay.
 */
void overlay_load(v2r_ctx *r)
{
    const uint16_t number = (uint16_t)v2r_d(r, 0);
    uint32_t entry;
    uint32_t name;

    if (number > 4) {
        v2r_set_d(r, 0, 0xFFFFFFFFu);
        return;
    }
    v2r_set_d16(r, 0, (uint16_t)(number << 2));
    entry = v2r_rd32(r, game_indexed(OVERLAY_FILES, (uint16_t)(number << 2)));
    v2r_set_a(r, 6, entry + 1u);
    if ((int8_t)v2r_rd8(r, entry) < 0) {
        v2r_set_d(r, 0, 0xFFFFFFF7u);
        v2r_trap(r, 0); /* the music stopped */
    }
    v2r_set_d(r, 0, v2r_rd8(r, v2r_a(r, 6)));
    v2r_wr16(r, k_val1.drive, (uint16_t)v2r_d(r, 0));
    name = v2r_a(r, 6) + 1u;
    v2r_set_a(r, 6, name);
    v2r_loading_begin(r);
    tables_until_read(r, &k_val1);
    v2r_set_a(r, 0, name);
    v2r_set_a(r, 1, OVERLAY_PACKED);
    file_until_read(r, &k_val1);
    v2r_set_a(r, 2, OVERLAY_HEADER);
    v2r_call(r, UNPACK);
    v2r_loading_end(r);
    v2r_set_a(r, 0, READ_AREA);
    v2r_call(r, OVERLAY_START);
    v2r_set_d(r, 0, 0);
}

/* ---------------------------------------------------------------------------------------------
 * The start of an overlay
 */

/* Where one overlay keeps what its start keeps (listing addresses). */
typedef struct overlay_start {
    uint32_t vectors_saved; /* longs: the NMI and TRAP #8-#14 vectors of VAL1 */
    uint32_t cleared;       /* word cleared */
    uint32_t video_saved;   /* words: VC R0, R1, R2 */
    uint32_t text_palette;  /* the text palette set (16 words) */
    uint32_t handlers[8];   /* its own handlers of those vectors */
} overlay_start;

static const overlay_start k_start_act3 = {
    0x00D512,
    0x00D50A,
    0x00D50C,
    0x00C608,
    {0x008300, 0x00830A, 0x00830C, 0x00830E, 0x008318, 0x00831A, 0x00831C, 0x00831E}};
static const overlay_start k_start_act4 = {
    0x00E03E,
    0x00E036,
    0x00E038,
    0x00CE50,
    {0x008300, 0x00830A, 0x00830C, 0x00830E, 0x008318, 0x00831A, 0x00831C, 0x00831E}};
static const overlay_start k_start_act5 = {
    0x017966,
    0x01795E,
    0x017960,
    0x0166FA,
    {0x008300, 0x00830A, 0x00830C, 0x00830E, 0x008318, 0x00831A, 0x00831C, 0x00831E}};
static const overlay_start k_start_mmode = {
    0x0092F4,
    0x0092EC,
    0x0092EE,
    0x00925C,
    {0x0084BA, 0x0084C4, 0x0084C6, 0x0084C8, 0x0084D2, 0x0084D4, 0x0084D6, 0x0084D8}};

/* The vectors taken from VAL1: NMI, TRAP #8 to #14. */
static const uint32_t k_vectors[8] = {0x7C, 0xA0, 0xA4, 0xA8, 0xAC, 0xB0, 0xB4, 0xB8};

/* The start of the next vertical blank: the display (MFP input port, bit 4 set), then the blank. */
static void wait_frame(v2r_ctx *r)
{
    while ((v2r_rd8(r, 0xE88001) & 0x10u) == 0) {
    }
    while ((v2r_rd8(r, 0xE88001) & 0x10u) != 0) {
    }
}

static void overlay_begins(v2r_ctx *r)
{
    static const uint16_t crtc[12] = {0x5B, 9, 0x11, 0x51, 0x237, 5, 0x28, 0x228, 0x1B, 0x88};
    const overlay_start *o = v2r_data(r);

    for (unsigned i = 0; i < 8; ++i) {
        v2r_wr32(r, o->vectors_saved + 4u * i, v2r_rd32(r, k_vectors[i]));
    }
    for (unsigned i = 0; i < 8; ++i) {
        v2r_wr32(r, k_vectors[i], v2r_address(r, o->handlers[i]));
    }
    v2r_iocs(r, 0x1F); /* _B_CUROFF */
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, 0x6C); /* _VDISPST: no frame interrupt */
    v2r_wr16(r, o->cleared, 0);
    wait_frame(r);
    v2r_wr16(r, o->video_saved, v2r_rd16(r, 0xE82400));
    v2r_wr16(r, o->video_saved + 2u, v2r_rd16(r, 0xE82500));
    v2r_wr16(r, o->video_saved + 4u, v2r_rd16(r, 0xE82600));
    for (uint32_t i = 0; i < 0x200u; ++i) {
        v2r_wr16(r, 0xE82000u + 2u * i, 0);
    }
    for (uint32_t i = 0; i < 0x10u; ++i) {
        v2r_wr16(r, 0xE82200u + 2u * i, v2r_rd16(r, o->text_palette + 2u * i));
    }
    v2r_set_a(r, 1, o->text_palette + 0x20u);
    v2r_wr16(r, 0xE82400, 1);
    v2r_wr16(r, 0xE82500, 0x9E4);
    v2r_wr16(r, 0xE82600, (uint16_t)(v2r_rd16(r, 0xE82600) | 0x4Fu));
    v2r_wr16(r, 0xE82600, (uint16_t)(v2r_rd16(r, 0xE82600) & 0xFFDFu));
    v2r_wr16(r, 0xE80028, 0x111);
    for (unsigned i = 1; i <= 7; ++i) {
        v2r_wr16(r, 0xE80000u + 2u * i, crtc[i]);
    }
    v2r_wr16(r, 0xE80000, crtc[0]);
    v2r_wr16(r, 0xE80010, crtc[8]);
    v2r_wr16(r, 0xE80012, crtc[9]);
    for (unsigned i = 0; i < 10; ++i) {
        v2r_wr16(r, 0xE80014u + 2u * i, 0);
    }
    v2r_wr16(r, 0xEB0800, 0);
    v2r_wr16(r, 0xEB0802, 0);
    v2r_wr16(r, 0xEB0804, 0);
    v2r_wr16(r, 0xEB0806, 0);
    v2r_wr16(r, 0xEB0808, 0x12);
    v2r_wr16(r, 0xEB080A, 0xFF);
    v2r_wr16(r, 0xEB080C, 0x15);
    v2r_wr16(r, 0xEB080E, 0x28);
    v2r_wr16(r, 0xEB0810, 0x11);
    for (uint32_t i = 0; i < 0x200u; ++i) {
        v2r_wr16(r, 0xEB0000u + 2u * i, 0);
    }
    for (uint32_t i = 0; i < 0x40u; ++i) {
        v2r_wr16(r, 0xEB8000u + 2u * i, 0);
    }
    for (uint32_t i = 0; i < 0x40u; ++i) {
        v2r_wr16(r, 0xEB8080u + 2u * i, 0xFFFF);
    }
    v2r_set_d(r, 0, 0xFFFF);
    v2r_set_d(r, 7, 0xFFFF);
    v2r_set_a(r, 0, 0xE82220);
    v2r_wr16(r, 0xE82220, 0);
    v2r_wr16(r, 0xE8223E, 1);
}

/* ---------------------------------------------------------------------------------------------
 * The exception handlers of the overlays and the boot program
 */

/* NMI: its flag cleared (system port, bit 2). */
void overlay_nmi(v2r_ctx *r)
{
    v2r_wr8(r, 0xE8E007, (uint8_t)(v2r_rd8(r, 0xE8E007) | 4u));
}

/* TRAP #8, #9, #11-#13: nothing. */
void overlay_return(v2r_ctx *r)
{
    (void)r;
}

/* TRAP #10: the graphic layers hidden. */
static void overlay_layers_off(v2r_ctx *r)
{
    v2r_wr16(r, 0xE82600, (uint16_t)(v2r_rd16(r, 0xE82600) & 0xFFF0u));
}

/* TRAP #14 (error): D7 = 1. */
void overlay_error(v2r_ctx *r)
{
    v2r_set_d(r, 7, 1);
}

#define R(module, entry, run, copy)                                                                \
    {module, entry, run, "overlay_" #run, &copy, 0, false, 0, false, false}
#define READER(module, copy, wait, tables, check, ej, file, adv, sector)                           \
    R(module, wait, eject_wait_routine, copy), R(module, tables, read_tables_routine, copy),       \
        R(module, check, drive_check_routine, copy), R(module, ej, eject_routine, copy),           \
        R(module, file, read_file_routine, copy), R(module, adv, advance_routine, copy),           \
        R(module, sector, read_sector_routine, copy)
#define H(module, entry, run) {module, entry, run, "overlay_" #run, NULL, 0, false, 0, true, false}
#define HANDLERS(module, nmi, t8, t9, t10, t11, t12, t13, t14)                                     \
    H(module, nmi, overlay_nmi), H(module, t8, overlay_return), H(module, t9, overlay_return),     \
        H(module, t10, overlay_layers_off), H(module, t11, overlay_return),                        \
        H(module, t12, overlay_return), H(module, t13, overlay_return),                            \
        H(module, t14, overlay_error)
#define ACT_HANDLERS(module)                                                                       \
    HANDLERS(module, 0x008300, 0x00830A, 0x00830C, 0x00830E, 0x008318, 0x00831A, 0x00831C, 0x00831E)
#define START(module, copy)                                                                        \
    {module, 0x00801E, overlay_begins, "overlay_begins", &copy, 0, false, 0, false, false}

/*
 * The reads tried again until they succeed loop back to their first
 * instruction: attached only while the rewrites run, compared in their
 * callers otherwise (ENDING's, $009BAC, $009BBC, $009BF0, are in ending.c;
 * ACT4's entry loop, $00B708, is never reached).
 */
#define TRIES(module, entry, copy)                                                                 \
    {module, entry, tries, "overlay_tries", &copy, 0, false, 0, false, true}

const v2r_routine v2_overlays_table[] = {
    TRIES("VAL1", 0x08F2D8, k_tries_val1_tables),
    TRIES("VAL1", 0x08F31C, k_tries_val1_file),
    TRIES("MMODE", 0x008576, k_tries_mmode_tables),
    TRIES("MMODE", 0x008586, k_tries_mmode_entry),
    TRIES("MMODE", 0x0085BA, k_tries_mmode_file),
    TRIES("ACT3", 0x00AEB0, k_tries_act3_tables),
    TRIES("ACT3", 0x00AEC0, k_tries_act3_entry),
    TRIES("ACT3", 0x00AEF4, k_tries_act3_file),
    TRIES("ACT4", 0x00B6F8, k_tries_act4_tables),
    TRIES("ACT4", 0x00B73C, k_tries_act4_file),
    TRIES("ACT5", 0x010802, k_tries_act5_tables),
    TRIES("ACT5", 0x010812, k_tries_act5_entry),
    TRIES("ACT5", 0x010846, k_tries_act5_file),
    {"VAL1", 0x08F02A, overlay_load, "overlay_load", NULL, 0, false, 300000000u, false, false},
    READER("VAL1", k_val1, 0x08F32C, 0x08F372, 0x08F45E, 0x08F47A, 0x08F4A8, 0x08F590, 0x08F5F0),
    READER("MMODE", k_mmode, 0x0085CA, 0x008610, 0x0086FC, 0x008718, 0x008746, 0x008826, 0x008886),
    READER("ACT3", k_act3, 0x00AF04, 0x00AF4A, 0x00B036, 0x00B052, 0x00B080, 0x00B160, 0x00B1C0),
    READER("ACT4", k_act4, 0x00B74C, 0x00B792, 0x00B87E, 0x00B89A, 0x00B8C8, 0x00B9A8, 0x00BA08),
    READER("ACT5", k_act5, 0x010856, 0x01089C, 0x010988, 0x0109A4, 0x0109D2, 0x010AB2, 0x010B12),
    READER("ENDING", k_ending, 0x009C00, 0x009C46, 0x009D32, 0x009D4E, 0x009D7C, 0x009E5C,
           0x009EBC),
    START("ACT3", k_start_act3),
    START("ACT4", k_start_act4),
    START("ACT5", k_start_act5),
    {"MMODE", 0x008256, overlay_begins, "overlay_begins", &k_start_mmode, 0, false, 0, false,
     false},
    ACT_HANDLERS("ACT3"),
    ACT_HANDLERS("ACT4"),
    ACT_HANDLERS("ACT5"),
    HANDLERS("MMODE", 0x0084BA, 0x0084C4, 0x0084C6, 0x0084C8, 0x0084D2, 0x0084D4, 0x0084D6,
             0x0084D8),
    HANDLERS("ENDING", 0x009AB4, 0x009ABE, 0x009AC0, 0x009AC2, 0x009ACC, 0x009ACE, 0x009AD0,
             0x009AD2),
};

const size_t v2_overlays_table_count = sizeof v2_overlays_table / sizeof v2_overlays_table[0];
