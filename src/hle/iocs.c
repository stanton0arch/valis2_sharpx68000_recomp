/*
 * IOCS calls (TRAP #15).
 *
 * Register conventions and results follow docs/x68000-dev-guide where it
 * describes the call, and the standard IOCS call list otherwise. Display
 * calls set the video registers the same way the game sets them itself; text
 * output is drawn into the text VRAM with the character ROM image (and
 * logged). ADPCM calls program the DMAC, the PPI and the ADPCM voice as the
 * IPL code does (GLANG carries a copy of it); recording is not emulated.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"
#include "base/log.h"
#include "font/cgrom.h"
#include "hle/hle_internal.h"
#include "x68k/x68k_names.h"

#define LOG_TAG "iocs"

static v2_m68k_cpu *cpu_of(v2_hle *h)
{
    return &h->m->cpu;
}

static void set_d0(v2_hle *h, uint32_t value)
{
    cpu_of(h)->d[0] = value;
}

/* ---------------------------------------------------------------------------------------------
 * ADPCM
 */

enum {
    ADPCM_BLOCK_MAX = 0xFF00, /* bytes per DMA block of _ADPCMOUT */
    /* DMAC channel 3 operation (OCR): bytes to an 8-bit device on its request, chained or not. */
    ADPCM_OCR_NORMAL = 0x32,
    ADPCM_OCR_ARRAY = 0x3A,
    ADPCM_OCR_LINK = 0x3E
};

/* Stops the voice and its DMA transfer (no end interrupt), outputs off. */
static void adpcm_stop(v2_hle *h)
{
    v2_machine *m = h->m;

    v2_bus_write8(m, 0xE9A007, 0x01); /* PPI port C bits 0 and 1 set: outputs off */
    v2_bus_write8(m, 0xE9A007, 0x03);
    v2_bus_write8(m, 0xE92001, 0x01);
    v2_bus_write8(m, 0xE840C7, 0x10); /* software abort */
    v2_bus_write8(m, 0xE840C0, 0xFF);
}

/*
 * Rate and outputs of an IOCS mode word: bits 8-15 the rate (0-4: 3.9, 5.2,
 * 7.8, 10.4, 15.6 kHz), bits 0-1 the outputs (1 left, 2 right, 3 both). As in
 * the IPL code: the two lowest rates take the 4 MHz clock (OPM register $1B
 * bit 7), the divider goes to PPI port C bits 2-3, and the outputs to bits 0-1
 * where a set bit switches an output off (0 and 3 inverted, 1 and 2 kept).
 */
static void adpcm_set_mode(v2_hle *h, uint32_t mode)
{
    v2_machine *m = h->m;
    unsigned rate = (mode >> 8) & 0xFFu;
    unsigned outputs = mode & 3u;
    uint8_t ct = m->opm.reg[0x1B];

    if (rate > 4) {
        rate = 4;
    }
    if (rate < 2) {
        ct |= 0x80;
    } else {
        ct &= 0x7F;
        rate -= 2;
    }
    if (outputs == 0 || outputs == 3) {
        outputs ^= 3u;
    }
    v2_bus_write8(m, 0xE90001, 0x1B);
    v2_bus_write8(m, 0xE90003, ct);
    v2_bus_write8(m, 0xE9A005, (uint8_t)((m->ppi_c & 0xF0u) | rate << 2 | outputs));
}

/*
 * Starts a playback on DMAC channel 3: a block (MAR, MTC) or a chain (BAR,
 * BTC), with an interrupt at the end. A playback still running is stopped
 * first (the IPL waits for the end of its own playbacks; the game only starts
 * them over the endless silence its driver leaves running).
 */
static void adpcm_play(v2_hle *h, uint32_t mode, uint8_t ocr, uint32_t mar, uint16_t mtc,
                       uint32_t bar, uint16_t btc)
{
    v2_machine *m = h->m;

    adpcm_stop(h);
    v2_bus_write8(m, 0xE840C5, ocr);
    v2_bus_write32(m, 0xE840CC, mar & 0xFFFFFFu);
    v2_bus_write16(m, 0xE840CA, mtc);
    v2_bus_write32(m, 0xE840DC, bar & 0xFFFFFFu);
    v2_bus_write16(m, 0xE840DA, btc);
    adpcm_set_mode(h, mode);
    v2_bus_write8(m, 0xE840C7, 0x88); /* start, interrupt at the end */
    v2_bus_write8(m, 0xE92001, 0x02); /* play */
}

/* _ADPCMOUT: d2 bytes at a1, cut into blocks of $FF00 bytes chained from the IOCS work area. */
static void adpcm_out(v2_hle *h)
{
    v2_m68k_cpu *cpu = cpu_of(h);
    const uint32_t address = cpu->a[1] & 0xFFFFFFu;
    uint32_t size = cpu->d[2];

    if (size <= ADPCM_BLOCK_MAX) {
        adpcm_play(h, cpu->d[1], ADPCM_OCR_NORMAL, address, (uint16_t)size, 0, 0);
        return;
    }
    if (size > (uint32_t)HLE_ADPCM_CHAIN_ENTRIES * ADPCM_BLOCK_MAX) {
        V2_LOGW(LOG_TAG, "_ADPCMOUT of %u bytes: only the first %u are played", (unsigned)size,
                (unsigned)(HLE_ADPCM_CHAIN_ENTRIES * ADPCM_BLOCK_MAX));
        size = (uint32_t)HLE_ADPCM_CHAIN_ENTRIES * ADPCM_BLOCK_MAX;
    }
    {
        uint16_t entries = 0;

        for (uint32_t offset = 0; offset < size; offset += ADPCM_BLOCK_MAX) {
            const uint32_t entry = HLE_ADPCM_CHAIN + 6u * entries;
            const uint32_t left = size - offset;

            hle_write32(h, entry, address + offset);
            hle_write16(h, entry + 4, (uint16_t)(left < ADPCM_BLOCK_MAX ? left : ADPCM_BLOCK_MAX));
            ++entries;
        }
        adpcm_play(h, cpu->d[1], ADPCM_OCR_ARRAY, 0, 0, HLE_ADPCM_CHAIN, entries);
    }
}

/* _ADPCMSNS: 0 idle, 2 playing. */
static uint32_t adpcm_status(v2_hle *h)
{
    const bool active = (h->m->dmac.reg[0xC0] & 0x08) != 0;

    return (active && h->m->adpcm.playing) ? 2u : 0u;
}

/* _ADPCMMOD: 0 stops, 1 pauses (DMA halted), 2 resumes. */
static void adpcm_control(v2_hle *h, uint32_t command)
{
    v2_machine *m = h->m;
    const uint8_t ccr = m->dmac.reg[0xC7];

    switch (command & 0xFFu) {
    case 0:
        adpcm_stop(h);
        break;
    case 1:
        v2_bus_write8(m, 0xE840C7, (uint8_t)(ccr | 0x20u));
        break;
    case 2:
        v2_bus_write8(m, 0xE840C7, (uint8_t)(ccr & ~0x20u));
        break;
    default:
        break;
    }
}

/* ---------------------------------------------------------------------------------------------
 * Display modes
 */

typedef struct crt_timing {
    uint16_t r[9];      /* R00-R08 */
    uint16_t r20_size;  /* R20 bits 4-0 */
    uint16_t sprite[4]; /* $EB080A-$EB0810 */
} crt_timing;

/* Timings of the 31 kHz and 15 kHz, 512 and 256 dot modes. */
static const crt_timing k_timing_512_31k = {
    {0x5B, 0x09, 0x11, 0x51, 0x237, 0x05, 0x28, 0x228, 0x1B}, 0x15, {0xFF, 0x15, 0x28, 0x11}};
static const crt_timing k_timing_256_31k = {
    {0x2D, 0x04, 0x06, 0x26, 0x237, 0x05, 0x28, 0x228, 0x1B}, 0x10, {0x25, 0x0A, 0x28, 0x10}};
static const crt_timing k_timing_512_15k = {
    {0x4B, 0x03, 0x05, 0x45, 0x103, 0x02, 0x10, 0x100, 0x44}, 0x05, {0xFF, 0x09, 0x10, 0x15}};
static const crt_timing k_timing_256_15k = {
    {0x25, 0x01, 0x00, 0x20, 0x103, 0x02, 0x10, 0x100, 0x24}, 0x00, {0x25, 0x04, 0x10, 0x00}};
static const crt_timing k_timing_768_31k = {
    {0x89, 0x0E, 0x1C, 0x7C, 0x237, 0x05, 0x28, 0x228, 0x1B}, 0x16, {0, 0, 0, 0}};

/*
 * Modes 0-15: colours by groups of four (0-3 16 colours on a 1024-dot
 * graphic screen, 4-7 16 colours, 8-11 256 colours, 12-15 65536 colours),
 * then 512 or 256 dots, 31 or 15 kHz. Mode 16: 768x512, 16 colours.
 */
static void set_crt_mode(v2_hle *h, unsigned mode)
{
    v2_machine *m = h->m;
    const crt_timing *t;
    unsigned colours;
    bool size1024 = false;

    if (mode >= 16) {
        t = &k_timing_768_31k;
        colours = 0;
        size1024 = true;
    } else {
        const bool dots256 = (mode & 2u) != 0;
        const bool khz15 = (mode & 1u) != 0;

        t = dots256 ? (khz15 ? &k_timing_256_15k : &k_timing_256_31k)
                    : (khz15 ? &k_timing_512_15k : &k_timing_512_31k);
        switch (mode >> 2) {
        case 0:
            colours = 0;
            size1024 = true;
            break;
        case 1:
            colours = 0;
            break;
        case 2:
            colours = 1;
            break;
        default:
            colours = 3;
            break;
        }
    }
    for (unsigned i = 0; i < 9; ++i) {
        v2_bus_write16(m, 0xE80000u + 2u * i, t->r[i]);
    }
    v2_bus_write16(m, 0xE80028, (uint16_t)(colours << 8 | (size1024 ? 0x400u : 0u) | t->r20_size));
    v2_bus_write16(m, 0xE82400, (uint16_t)(colours | (size1024 ? 4u : 0u)));
    if (mode < 16) {
        for (unsigned i = 0; i < 4; ++i) {
            v2_bus_write16(m, 0xEB080Au + 2u * i, t->sprite[i]);
        }
    }
    /* Graphics off, text on, default priorities. */
    v2_bus_write16(m, 0xE82500, 0x06E4);
    v2_bus_write16(m, 0xE82600, 0x0020);
    h->crt_mode = (int)mode;
    h->apage = 0;
}

/* ---------------------------------------------------------------------------------------------
 * Text output: the console in text VRAM planes 0 and 1, 8x16 cells
 */

enum { CONSOLE_COLUMNS = 128, CONSOLE_ROWS = 64 };

static void log_text(v2_hle *h, const char *what, const char *text)
{
    char printable[512];

    hle_printable(text, printable, sizeof printable);
    V2_LOGI(LOG_TAG, "%s at (%u,%u) colour %u, frame %llu: \"%s\"", what, h->console.x,
            h->console.y, h->console.color, (unsigned long long)h->m->raster.frame, printable);
}

static bool sjis_lead_byte(unsigned c)
{
    return (c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xEF);
}

/*
 * Where console output goes: the console's state, and text VRAM, written
 * directly, or through the bus of a CPU (cpu set: in a run alone, where the
 * writes are noted and undone).
 */
typedef struct console_out {
    v2_hle *h;
    hle_console *c;
    v2_m68k_cpu *cpu;
} console_out;

static void console_newline(hle_console *c)
{
    c->x = 0;
    if (c->y + 1 < CONSOLE_ROWS) {
        ++c->y;
    }
}

static void console_write8(const console_out *out, uint32_t offset, uint8_t value)
{
    if (out->cpu != NULL) {
        v2_m68k_write8(out->cpu, 0xE00000u + offset, value);
    } else {
        out->h->m->tvram[offset] = value;
    }
}

/*
 * Draws a character at the cursor and moves the cursor. The attribute set by
 * _B_COLOR gives the colour (bits 0-1: the planes that receive the glyph),
 * bold (bit 2) and reverse (bit 3).
 */
static void console_draw(const console_out *out, unsigned code)
{
    hle_console *c = out->c;
    const v2_font_location where = v2_cgrom_locate16(code);
    const uint8_t *glyph = out->h->m->cgrom + where.offset;
    const unsigned attribute = c->color;
    const unsigned width = where.bytes_per_row;

    if (c->x + width > CONSOLE_COLUMNS) {
        console_newline(c);
    }
    for (unsigned row = 0; row < 16; ++row) {
        unsigned bits = width == 2 ? v2_read_be16(glyph + row * 2u) : glyph[row];
        const uint32_t offset = ((c->y * 16u + row) * 128u + c->x) & 0x1FFFFu;

        if (attribute & 4u) {
            bits |= bits >> 1;
        }
        if (attribute & 8u) {
            bits = ~bits;
        }
        for (unsigned plane = 0; plane < 2; ++plane) {
            const uint32_t at = plane * 0x20000u + offset;
            const unsigned value = (attribute & (1u << plane)) ? bits : 0u;

            if (width == 2) {
                console_write8(out, at, (uint8_t)(value >> 8));
                console_write8(out, at + 1u, (uint8_t)value);
            } else {
                console_write8(out, at, (uint8_t)value);
            }
        }
    }
    c->x += width;
}

/* Handles one byte of console output (Shift-JIS characters come in two bytes). */
static void console_byte(const console_out *out, unsigned byte)
{
    hle_console *c = out->c;

    if (c->lead != 0) {
        const unsigned code = c->lead << 8 | byte;

        c->lead = 0;
        console_draw(out, code);
        return;
    }
    if (sjis_lead_byte(byte)) {
        c->lead = byte;
        return;
    }
    switch (byte) {
    case 0x0D:
        c->x = 0;
        break;
    case 0x0A:
        console_newline(c);
        break;
    case 0x08:
        if (c->x > 0) {
            --c->x;
        }
        break;
    default:
        if (byte >= 0x20) {
            console_draw(out, byte);
        }
        break;
    }
}

/* _B_PUTC (D1.W: one byte, or a whole Shift-JIS code); D0 the cursor after it. */
static uint32_t console_putc(const console_out *out, unsigned code)
{
    if (code > 0xFF) {
        out->c->lead = 0;
        console_draw(out, code);
    } else {
        console_byte(out, code);
    }
    return (uint32_t)out->c->x << 16 | out->c->y;
}

/* _B_PRINT of the length bytes of text; D0 the cursor after it. */
static uint32_t console_print(const console_out *out, const char *text, size_t length)
{
    for (size_t i = 0; i < length; ++i) {
        console_byte(out, (unsigned char)text[i]);
    }
    return (uint32_t)out->c->x << 16 | out->c->y;
}

/* _B_COLOR: D1 the attribute (negative: unchanged); D0 the attribute before. */
static uint32_t console_color(hle_console *c, uint32_t d1)
{
    const unsigned previous = c->color;

    if ((int32_t)d1 >= 0) {
        c->color = d1 & 0xFFu;
    }
    return previous;
}

/* _B_LOCATE: D1, D2 the column and row (D1 = -1: unchanged); D0 the cursor before. */
static uint32_t console_locate(hle_console *c, uint32_t d1, uint32_t d2)
{
    const uint32_t previous = (uint32_t)c->x << 16 | c->y;

    if (d1 != 0xFFFFFFFFu) {
        c->x = d1 & 0xFFu;
        c->y = d2 & 0xFFu;
    }
    return previous;
}

/* ---------------------------------------------------------------------------------------------
 * Texts drawn by the program from _FNTADR glyphs: logged with the time they appear
 */

enum { GLYPH_PAUSE_CYCLES = 5000000 }; /* 0.5 s without a glyph ends a text */

void iocs_flush_glyph_text(v2_hle *h)
{
    char printable[768];

    if (h->glyph_length == 0) {
        return;
    }
    h->glyph_text[h->glyph_length] = '\0';
    hle_printable(h->glyph_text, printable, sizeof printable);
    V2_LOGI(LOG_TAG, "text drawn from frame %llu (%.2f s): \"%s\"",
            (unsigned long long)h->glyph_first_frame,
            (double)h->glyph_first_frame / v2_machine_frame_rate(h->m), printable);
    h->glyph_length = 0;
}

static void add_glyph_text(v2_hle *h, unsigned code)
{
    const uint64_t now = cpu_of(h)->cycles;

    if (h->glyph_length > 0 && now - h->glyph_last_cycle > GLYPH_PAUSE_CYCLES) {
        iocs_flush_glyph_text(h);
    }
    if (h->glyph_length == 0) {
        h->glyph_first_frame = h->m->raster.frame;
    }
    if (h->glyph_length + 3 < sizeof h->glyph_text) {
        if (code > 0xFF) {
            h->glyph_text[h->glyph_length++] = (char)(code >> 8);
        }
        h->glyph_text[h->glyph_length++] = (char)(code != 0 ? code : ' ');
    }
    h->glyph_last_cycle = now;
}

/* ---------------------------------------------------------------------------------------------
 * Disks
 */

static bool floppy_drive(uint32_t d1, unsigned *drive)
{
    const unsigned pda = (d1 >> 8) & 0xFFu;

    if ((pda & 0xF0u) != 0x90u || (pda & 0x0Fu) >= V2_FDD_DRIVES) {
        return false;
    }
    *drive = pda & 0x0Fu;
    return true;
}

/* Sector address of the 2HD floppy format: size code, cylinder, head, sector (1-8). */
static bool sector_address(uint32_t d2, unsigned *lba)
{
    const unsigned n = d2 >> 24;
    const unsigned c = (d2 >> 16) & 0xFFu;
    const unsigned head = (d2 >> 8) & 0xFFu;
    const unsigned r = d2 & 0xFFu;

    if (n != 3 || c > 76 || head > 1 || r < 1 || r > 8) {
        return false;
    }
    *lba = (c * 2u + head) * 8u + (r - 1u);
    return true;
}

static void disk_transfer(v2_hle *h, bool write)
{
    v2_m68k_cpu *cpu = cpu_of(h);
    const uint32_t bytes = cpu->d[3];
    const uint32_t buffer = cpu->a[1];
    unsigned drive;
    unsigned lba;
    unsigned count;
    uint8_t *data;

    if (!floppy_drive(cpu->d[1], &drive) || !sector_address(cpu->d[2], &lba) || bytes == 0 ||
        bytes > V2_FDD_SECTORS * V2_FDD_SECTOR_SIZE) {
        V2_LOGW(LOG_TAG, "%s: unsupported parameters d1=$%08X d2=$%08X d3=$%08X",
                write ? "_B_WRITE" : "_B_READ", cpu->d[1], cpu->d[2], bytes);
        set_d0(h, 0xFFFFFFFFu);
        return;
    }
    count = (bytes + V2_FDD_SECTOR_SIZE - 1) / V2_FDD_SECTOR_SIZE;
    data = malloc((size_t)count * V2_FDD_SECTOR_SIZE);
    if (data == NULL) {
        set_d0(h, 0xFFFFFFFFu);
        return;
    }
    if (write) {
        memset(data, 0, (size_t)count * V2_FDD_SECTOR_SIZE);
        if (bytes % V2_FDD_SECTOR_SIZE != 0) {
            v2_fdd_read(&h->fdd, drive, lba, count, data); /* keep the end of the last sector */
        }
        hle_copy_out(h, buffer, data, bytes);
        if (!v2_fdd_write(&h->fdd, drive, lba, count, data)) {
            set_d0(h, 0x48000000u); /* abnormal termination, not ready */
        } else {
            set_d0(h, 0);
        }
    } else if (!v2_fdd_read(&h->fdd, drive, lba, count, data)) {
        V2_LOGD(LOG_TAG, "_B_READ: drive %u empty or sector %u out of range", drive, lba);
        set_d0(h, 0x48000000u);
    } else {
        /*
         * The controller reads whole sectors, and so much reaches memory even
         * when D3 asks for less. The game relies on it: its file reader asks
         * for one byte less than the end of a file holds in its last sector,
         * then copies the whole end (the script of the ending would lose the
         * end mark of its last scene and never finish).
         */
        hle_copy_in(h, buffer, data, (size_t)count * V2_FDD_SECTOR_SIZE);
        V2_LOGT(LOG_TAG, "_B_READ drive %u (disk %u) sector %u, %u bytes to $%06X", drive,
                v2_fdd_disk(&h->fdd, drive), lba, bytes, buffer);
        set_d0(h, 0);
    }
    free(data);
}

/*
 * Delays _B_READ or _B_WRITE by the time the drive takes to reach and
 * transfer the sectors. Returns true when the transfer completes now.
 */
static bool transfer_time(v2_hle *h, unsigned number)
{
    v2_m68k_cpu *cpu = cpu_of(h);
    unsigned drive;
    unsigned lba;
    unsigned count;
    uint64_t until;

    switch (hle_call_timing(h, HLE_CALL_IOCS + number)) {
    case HLE_TIMING_WAIT:
        return false;
    case HLE_TIMING_DONE:
        return true;
    default:
        break;
    }
    if (!floppy_drive(cpu->d[1], &drive) || !sector_address(cpu->d[2], &lba) || cpu->d[3] == 0 ||
        v2_fdd_disk(&h->fdd, drive) == 0) {
        return true; /* refused at once */
    }
    count = (cpu->d[3] + V2_FDD_SECTOR_SIZE - 1) / V2_FDD_SECTOR_SIZE;
    if (count > V2_FDD_SECTORS - lba) {
        count = V2_FDD_SECTORS - lba;
    }
    until = v2_fdd_access(&h->fdd, drive, count, cpu->cycles);
    V2_LOGT(LOG_TAG, "frame %llu: %s drive %u sector %u x%u: %.1f ms",
            (unsigned long long)h->m->raster.frame, v2_iocs_name(number), drive, lba, count,
            (double)(until - cpu->cycles) / 10000.0);
    return hle_call_delay(h, HLE_CALL_IOCS + number, until);
}

static void drive_check(v2_hle *h)
{
    v2_m68k_cpu *cpu = cpu_of(h);
    const unsigned mode = cpu->d[2] & 0xFFFFu;
    unsigned drive;

    if (!floppy_drive(cpu->d[1], &drive)) {
        set_d0(h, 0xFFFFFFFFu);
        return;
    }
    switch (mode) {
    case 0:
        set_d0(h, v2_fdd_status(&h->fdd, drive));
        return;
    case 1:
    case 2:
        h->fdd.drive[drive].eject_inhibit = true;
        break;
    case 3:
        h->fdd.drive[drive].eject_inhibit = false;
        break;
    case 4:
    case 5:
    case 6:
    case 7:
        break; /* LED control */
    default:
        V2_LOGD(LOG_TAG, "_B_DRVCHK mode %u on drive %u: not a known mode, -1 returned", mode,
                drive);
        set_d0(h, 0xFFFFFFFFu);
        return;
    }
    set_d0(h,
           (v2_fdd_disk(&h->fdd, drive) != 0 ? V2_FDD_STATUS_INSERTED : V2_FDD_STATUS_NOT_READY) |
               (h->fdd.drive[drive].eject_inhibit ? V2_FDD_STATUS_EJECT_INHIBIT : 0u));
}

/* ---------------------------------------------------------------------------------------------
 * Interrupt handlers
 */

static void mfp_write(v2_hle *h, unsigned reg, uint8_t value)
{
    v2_bus_write8(h->m, 0xE88001u + 2u * reg, value);
}

static uint8_t mfp_read(v2_hle *h, unsigned reg)
{
    return v2_bus_read8(h->m, 0xE88001u + 2u * reg);
}

static uint8_t mfp_peek(const v2_hle *h, unsigned reg)
{
    return (uint8_t)v2_machine_peek_register(h->m, 0xE88001u + 2u * reg, 1);
}

uint32_t v2_hle_frame_handler(const v2_hle *h)
{
    uint32_t handler;

    if ((mfp_peek(h, V2_MFP_IERA) & mfp_peek(h, V2_MFP_IMRA) & 0x20u) == 0 ||
        mfp_peek(h, V2_MFP_TACR) == 0) {
        return 0;
    }
    handler = v2_bus_read32(h->m, 0x4Du * 4u);
    return handler != HLE_VECTOR_ENTRY(0x4D) ? handler : 0;
}

/*
 * Installs (handler != 0) or removes an MFP interrupt handler. ier and imr
 * are the IERA/IMRA (high) or IERB/IMRB (low) register pair, bit the channel bit.
 */
static void mfp_handler(v2_hle *h, unsigned vector, uint32_t handler, bool group_a, uint8_t bit)
{
    const unsigned ier = group_a ? V2_MFP_IERA : V2_MFP_IERB;
    const unsigned imr = group_a ? V2_MFP_IMRA : V2_MFP_IMRB;

    if (handler != 0) {
        hle_write32(h, vector * 4u, handler);
        mfp_write(h, ier, (uint8_t)(mfp_read(h, ier) | bit));
        mfp_write(h, imr, (uint8_t)(mfp_read(h, imr) | bit));
    } else {
        mfp_write(h, ier, (uint8_t)(mfp_read(h, ier) & ~bit));
        mfp_write(h, imr, (uint8_t)(mfp_read(h, imr) & ~bit));
        hle_write32(h, vector * 4u, HLE_VECTOR_ENTRY(vector));
    }
}

static void install_interrupt(v2_hle *h, unsigned number)
{
    v2_m68k_cpu *cpu = cpu_of(h);
    const uint32_t handler = cpu->a[1];

    switch (number) {
    case 0x6A: /* _OPMINTST: OPM interrupt on GPIP3 */
        if (handler != 0) {
            mfp_write(h, V2_MFP_AER, (uint8_t)(mfp_read(h, V2_MFP_AER) & ~0x08u));
        }
        mfp_handler(h, 0x43, handler, false, 0x08);
        break;
    case 0x6B: /* _TIMERDST: timer D, D1 = prescaler << 8 | count */
        if (handler != 0) {
            mfp_write(h, V2_MFP_TCDCR,
                      (uint8_t)((mfp_read(h, V2_MFP_TCDCR) & 0x70u) | ((cpu->d[1] >> 8) & 7u)));
            mfp_write(h, V2_MFP_TDDR, (uint8_t)cpu->d[1]);
        } else {
            mfp_write(h, V2_MFP_TCDCR, (uint8_t)(mfp_read(h, V2_MFP_TCDCR) & 0x70u));
        }
        mfp_handler(h, 0x44, handler, false, 0x10);
        break;
    case 0x6C: /* _VDISPST: timer A counting V-DISP, one interrupt every D1.B frames */
        if (handler != 0) {
            mfp_write(h, V2_MFP_TACR, 0x00);
            mfp_write(h, V2_MFP_TADR, (uint8_t)cpu->d[1]);
            mfp_write(h, V2_MFP_AER, (uint8_t)(mfp_read(h, V2_MFP_AER) & ~0x10u));
            mfp_write(h, V2_MFP_TACR, 0x08);
        } else {
            mfp_write(h, V2_MFP_TACR, 0x00);
        }
        mfp_handler(h, 0x4D, handler, true, 0x20);
        break;
    case 0x6D: /* _CRTCRAS: raster interrupt at line D1 */
        if (handler != 0) {
            v2_bus_write16(h->m, 0xE80012, (uint16_t)cpu->d[1]);
        }
        mfp_handler(h, 0x4E, handler, true, 0x40);
        break;
    default: /* _HSYNCST */
        mfp_handler(h, 0x4F, handler, true, 0x80);
        break;
    }
    V2_LOGD(LOG_TAG, "%s: handler $%06X (%s), d1=$%X", v2_iocs_name(number), handler,
            handler != 0 ? hle_module_at(h, handler) : "removed", cpu->d[1]);
    set_d0(h, 0);
}

/* ---------------------------------------------------------------------------------------------
 * Graphics
 */

/*
 * The 4-bit graphic planes (bit n = plane n) that make up the pages of `pages`
 * (bit n = page n) in the current colour mode. The planes have their own layer
 * enable bits and scroll registers; a page of the 256-colour mode is two planes,
 * the single 65536-colour page all four.
 */
static unsigned page_planes(const v2_machine *m, uint32_t pages)
{
    switch (m->vc[0] & 3u) {
    case 0: /* 16 colours: four pages, one plane each */
        return pages & 0x0Fu;
    case 3: /* 65536 colours: one page of four planes */
        return (pages & 1u) ? 0x0Fu : 0u;
    default: /* 256 colours: two pages of two planes */
        return ((pages & 1u) ? 0x03u : 0u) | ((pages & 2u) ? 0x0Cu : 0u);
    }
}

static uint32_t gvram_address(v2_hle *h, int x, int y)
{
    return 0xC00000u + h->apage * 0x80000u + (uint32_t)y * 1024u + (uint32_t)x * 2u;
}

static void fill_rect(v2_hle *h, int x1, int y1, int x2, int y2, uint16_t colour)
{
    if (x1 > x2) {
        const int t = x1;
        x1 = x2;
        x2 = t;
    }
    if (y1 > y2) {
        const int t = y1;
        y1 = y2;
        y2 = t;
    }
    x1 = x1 < 0 ? 0 : x1;
    y1 = y1 < 0 ? 0 : y1;
    x2 = x2 > 511 ? 511 : x2;
    y2 = y2 > 511 ? 511 : y2;
    for (int y = y1; y <= y2; ++y) {
        for (int x = x1; x <= x2; ++x) {
            v2_bus_write16(h->m, gvram_address(h, x, y), colour);
        }
    }
}

static void clear_gvram(v2_hle *h)
{
    memset(h->m->gvram, 0, V2_GVRAM_WORDS * sizeof *h->m->gvram);
}

/* ---------------------------------------------------------------------------------------------
 * Sprites and BG
 */

static void bg_control(v2_hle *h)
{
    v2_m68k_cpu *cpu = cpu_of(h);
    const unsigned bg = cpu->d[1] & 1u;
    const int32_t page = (int32_t)cpu->d[2];
    const int32_t on = (int32_t)cpu->d[3];
    uint16_t control = v2_bus_read16(h->m, 0xEB0808);
    const unsigned shift = bg * 3u;

    if (page >= 0) {
        control = (uint16_t)((control & ~(6u << shift)) | ((unsigned)(page & 1) << (shift + 1)));
    }
    if (on >= 0) {
        control = (uint16_t)((control & ~(1u << shift)) | ((on != 0 ? 1u : 0u) << shift));
    }
    v2_bus_write16(h->m, 0xEB0808, control);
    set_d0(h, 0);
}

/* ---------------------------------------------------------------------------------------------
 * Dispatch
 */

static void log_first_call(v2_hle *h, unsigned number, bool implemented)
{
    v2_m68k_cpu *cpu = cpu_of(h);
    const char *name = v2_iocs_name(number);

    if (h->iocs_logged[number]) {
        return;
    }
    h->iocs_logged[number] = 1;
    V2_LOG_AT(implemented ? V2_LOG_DEBUG : V2_LOG_WARN, LOG_TAG,
              "%s IOCS $%02X %s from %s: d1=$%08X d2=$%08X d3=$%08X a1=$%06X",
              implemented ? "first call of" : "not implemented:", number,
              name != NULL ? name : "(unknown)", hle_module_at(h, cpu->last_pc), cpu->d[1],
              cpu->d[2], cpu->d[3], cpu->a[1]);
}

/* Return address of the TRAP #15 being served (the caller's next instruction). */
static uint32_t caller_pc(v2_hle *h)
{
    return hle_return_site(h, hle_read32(h, cpu_of(h)->a[7] + 2u));
}

bool iocs_call(v2_hle *h, unsigned number)
{
    v2_machine *m = h->m;
    v2_m68k_cpu *cpu = &m->cpu;
    bool implemented = true;

    switch (number) {
    case 0x00: /* _B_KEYINP: no key buffer; returns nothing pressed */
    case 0x01: /* _B_KEYSNS */
        set_d0(h, 0);
        break;
    case 0x02: { /* _B_SFTSNS */
        const uint8_t group14 = hle_key_group(h, 14);
        uint32_t state = 0;

        if (group14 & 0x01) {
            state |= 0x01; /* SHIFT */
        }
        if (group14 & 0x02) {
            state |= 0x02; /* CTRL */
        }
        if (group14 & 0x04) {
            state |= 0x04; /* OPT.1 */
        }
        if (group14 & 0x08) {
            state |= 0x08; /* OPT.2 */
        }
        set_d0(h, state);
        break;
    }
    case 0x03: /* _KEY_INIT */
        set_d0(h, 0);
        break;
    case 0x04: /* _BITSNS */
        set_d0(h, hle_key_group(h, cpu->d[1]));
        break;
    case 0x10: { /* _CRTMOD */
        const int32_t mode = (int16_t)(uint16_t)cpu->d[1];
        const int previous = h->crt_mode;

        if (mode >= 0) {
            set_crt_mode(h, (unsigned)mode & 0xFFu);
            V2_LOGD(LOG_TAG, "_CRTMOD %d", mode & 0xFF);
        }
        set_d0(h, (uint32_t)previous);
        break;
    }
    case 0x13: { /* _TPALET: 0-3 one by one, 4 sets 4-7, 8 sets 8-15 */
        const unsigned index = cpu->d[1] & 0xFFu;
        const uint32_t colour = cpu->d[2];
        const uint32_t address = 0xE82200u + 2u * (index & 15u);

        set_d0(h, v2_bus_read16(m, address));
        if (colour != 0xFFFFFFFFu && index < 16) {
            const unsigned last = index == 4 ? 7u : (index == 8 ? 15u : index);

            for (unsigned i = index; i <= last; ++i) {
                v2_bus_write16(m, 0xE82200u + 2u * i, (uint16_t)colour);
            }
        }
        break;
    }
    case 0x16: { /* _FNTADR: D1 code, D2 size (6, 8 or 12 dots); 16-dot font only */
        const unsigned size = cpu->d[2] & 0xFFu;
        const v2_font_location where = v2_cgrom_locate16(cpu->d[1]);

        if (size != 8 && !h->font_size_warned) {
            h->font_size_warned = true;
            V2_LOGW(LOG_TAG, "_FNTADR: font size %u not available, 16-dot font returned", size);
        }
        V2_LOGT(LOG_TAG, "_FNTADR code $%04X size %u -> $%06X", cpu->d[1] & 0xFFFFu, size,
                V2_CGROM_BASE + where.offset);
        add_glyph_text(h, cpu->d[1] & 0xFFFFu);
        cpu->d[1] = where.bytes_per_row - 1u;
        cpu->d[2] = where.rows - 1u;
        set_d0(h, V2_CGROM_BASE + where.offset);
        break;
    }
    case 0x1D: { /* _SCROLL: D1 = 0-3 graphic page, 8 text */
        const unsigned plane = cpu->d[1] & 0xFFu;
        const uint32_t reg = plane == 8 ? 0xE80014u : 0xE80018u + 4u * (plane & 3u);

        v2_bus_write16(m, reg, (uint16_t)cpu->d[2]);
        v2_bus_write16(m, reg + 2, (uint16_t)cpu->d[3]);
        set_d0(h, 0);
        break;
    }
    case 0x1E: /* _B_CURON */
        h->cursor_on = true;
        set_d0(h, 0);
        break;
    case 0x1F: /* _B_CUROFF */
        h->cursor_on = false;
        set_d0(h, 0);
        break;
    case 0x20: { /* _B_PUTC: D1.W character (one byte, or a whole Shift-JIS code) */
        const unsigned code = cpu->d[1] & 0xFFFFu;
        const console_out out = {h, &h->console, NULL};
        char text[3] = {0, 0, 0};

        if (code > 0xFF) {
            text[0] = (char)(code >> 8);
            text[1] = (char)code;
        } else {
            text[0] = (char)code;
        }
        log_text(h, "_B_PUTC", text);
        set_d0(h, console_putc(&out, code));
        break;
    }
    case 0x21: { /* _B_PRINT */
        const console_out out = {h, &h->console, NULL};
        char text[256];
        const size_t length = hle_read_string(h, cpu->a[1], text, sizeof text);

        log_text(h, "_B_PRINT", text);
        set_d0(h, console_print(&out, text, length));
        cpu->a[1] += (uint32_t)length + 1u;
        break;
    }
    case 0x22: /* _B_COLOR */
        set_d0(h, console_color(&h->console, cpu->d[1]));
        break;
    case 0x23: /* _B_LOCATE */
        set_d0(h, console_locate(&h->console, cpu->d[1], cpu->d[2]));
        break;
    case 0x3B: /* _JOYGET */
        set_d0(h, m->joystick[cpu->d[1] & 1u]);
        break;
    case 0x40: /* _B_SEEK */
    case 0x43: /* _B_DSKINI */
    case 0x47: /* _B_RECALI */
        set_d0(h, 0);
        break;
    case 0x44: { /* _B_DRVSNS */
        unsigned drive;

        set_d0(h, floppy_drive(cpu->d[1], &drive) ? v2_fdd_status(&h->fdd, drive) : 0xFFFFFFFFu);
        break;
    }
    case 0x45: /* _B_WRITE */
    case 0x46: /* _B_READ */
        if (!transfer_time(h, number)) {
            return false;
        }
        disk_transfer(h, number == 0x45);
        break;
    case 0x4E: /* _B_DRVCHK */
        drive_check(h);
        break;
    case 0x4F: { /* _B_EJECT */
        unsigned drive;

        if (floppy_drive(cpu->d[1], &drive)) {
            v2_fdd_eject(&h->fdd, drive, hle_wanted_disk(h, drive, caller_pc(h)));
            set_d0(h, 0);
        } else {
            set_d0(h, 0xFFFFFFFFu);
        }
        break;
    }
    case 0x60: /* _ADPCMOUT: d1 mode, d2 bytes, a1 data */
        adpcm_out(h);
        set_d0(h, 0);
        break;
    case 0x62: /* _ADPCMAOT: d1 mode, d2 entries, a1 array chain */
        adpcm_play(h, cpu->d[1], ADPCM_OCR_ARRAY, 0, 0, cpu->a[1], (uint16_t)cpu->d[2]);
        set_d0(h, 0);
        break;
    case 0x64: /* _ADPCMLOT: d1 mode, a1 link chain */
        adpcm_play(h, cpu->d[1], ADPCM_OCR_LINK, 0, 0, cpu->a[1], 0);
        set_d0(h, 0);
        break;
    case 0x61: /* _ADPCMINP */
    case 0x63: /* _ADPCMAIN */
    case 0x65: /* _ADPCMLIN */
        if (!h->iocs_logged[number]) {
            V2_LOGW(LOG_TAG, "%s: ADPCM recording is not emulated (d1=$%X d2=$%X a1=$%06X)",
                    v2_iocs_name(number), cpu->d[1], cpu->d[2], cpu->a[1]);
        }
        set_d0(h, 0);
        break;
    case 0x66: /* _ADPCMSNS */
        set_d0(h, adpcm_status(h));
        break;
    case 0x67: /* _ADPCMMOD: d1 0 stop, 1 pause, 2 resume */
        adpcm_control(h, cpu->d[1]);
        set_d0(h, 0);
        break;
    case 0x68: /* _OPMSET */
        v2_bus_write8(m, 0xE90001, (uint8_t)cpu->d[1]);
        v2_bus_write8(m, 0xE90003, (uint8_t)cpu->d[2]);
        set_d0(h, 0);
        break;
    case 0x69: /* _OPMSNS */
        set_d0(h, v2_bus_read8(m, 0xE90003));
        break;
    case 0x6A: /* _OPMINTST */
    case 0x6B: /* _TIMERDST */
    case 0x6C: /* _VDISPST */
    case 0x6D: /* _CRTCRAS */
    case 0x6E: /* _HSYNCST */
        install_interrupt(h, number);
        break;
    case 0x70: /* mouse calls: no mouse movement, no button */
    case 0x71:
    case 0x72:
    case 0x73:
    case 0x74:
    case 0x75:
    case 0x76:
    case 0x77:
    case 0x78:
    case 0x79:
    case 0x7A:
    case 0x7B:
    case 0x7C:
    case 0x7D: /* _SKEY_MOD */
        set_d0(h, 0);
        break;
    case 0x80: { /* _B_INTVCS */
        const unsigned vector = cpu->d[1] & 0x1FFu;
        const uint32_t slot =
            vector < 0x100 ? vector * 4u : HLE_IOCS_TABLE + (vector - 0x100u) * 4u;

        set_d0(h, hle_read32(h, slot));
        hle_write32(h, slot, cpu->a[1]);
        V2_LOGD(LOG_TAG, "_B_INTVCS $%03X -> $%06X", vector, cpu->a[1]);
        break;
    }
    case 0x8E: /* _BOOTINF: booted from floppy drive 0 */
        set_d0(h, 0x90);
        break;
    case 0x8F: /* _ROMVER */
        set_d0(h, 0x10870101u);
        break;
    case 0x90: /* _G_CLR_ON */
        clear_gvram(h);
        v2_bus_write16(m, 0xE82600, (uint16_t)((v2_bus_read16(m, 0xE82600) & ~0x1Fu) | 0x0Fu));
        h->apage = 0;
        set_d0(h, 0);
        break;
    case 0x94: { /* _GPALET */
        const uint32_t address = 0xE82000u + 2u * (cpu->d[1] & 0xFFu);

        set_d0(h, v2_bus_read16(m, address));
        if (cpu->d[2] != 0xFFFFFFFFu) {
            v2_bus_write16(m, address, (uint16_t)cpu->d[2]);
        }
        break;
    }
    case 0xB1: { /* _APAGE */
        const unsigned previous = h->apage;

        if ((int8_t)(uint8_t)cpu->d[1] >= 0) {
            h->apage = cpu->d[1] & 3u;
        }
        set_d0(h, previous);
        break;
    }
    case 0xB2: { /* _VPAGE: D1 bit n shows page n of the current colour mode */
        const unsigned enables = page_planes(m, cpu->d[1]);

        V2_LOGD(LOG_TAG, "_VPAGE pages $%X (planes $%X) at frame %llu, from $%06X",
                (unsigned)(cpu->d[1] & 0xFFu), enables, (unsigned long long)m->raster.frame,
                caller_pc(h));
        v2_bus_write16(m, 0xE82600, (uint16_t)((v2_bus_read16(m, 0xE82600) & ~0x0Fu) | enables));
        set_d0(h, 0);
        break;
    }
    case 0xB3: { /* _HOME: D1 bit n moves page n of the current colour mode to (D2, D3) */
        const unsigned planes = page_planes(m, cpu->d[1]);

        V2_LOGD(LOG_TAG, "_HOME pages $%X (planes $%X) to %d,%d at frame %llu, from $%06X",
                (unsigned)(cpu->d[1] & 0xFFu), planes, (int16_t)cpu->d[2], (int16_t)cpu->d[3],
                (unsigned long long)m->raster.frame, caller_pc(h));
        /* One pair of scroll registers per plane, R12-R13 for plane 0 to R18-R19 for plane 3. */
        for (unsigned plane = 0; plane < 4; ++plane) {
            if (planes & (1u << plane)) {
                v2_bus_write16(m, 0xE80018u + 4u * plane, (uint16_t)cpu->d[2]);
                v2_bus_write16(m, 0xE8001Au + 4u * plane, (uint16_t)cpu->d[3]);
            }
        }
        set_d0(h, 0);
        break;
    }
    case 0xB5: /* _WIPE */
        fill_rect(h, 0, 0, 511, 511, 0);
        set_d0(h, 0);
        break;
    case 0xB6: /* _PSET */
        fill_rect(h, (int16_t)hle_read16(h, cpu->a[1]), (int16_t)hle_read16(h, cpu->a[1] + 2),
                  (int16_t)hle_read16(h, cpu->a[1]), (int16_t)hle_read16(h, cpu->a[1] + 2),
                  hle_read16(h, cpu->a[1] + 4));
        set_d0(h, 0);
        break;
    case 0xBA: /* _FILL */
        fill_rect(h, (int16_t)hle_read16(h, cpu->a[1]), (int16_t)hle_read16(h, cpu->a[1] + 2),
                  (int16_t)hle_read16(h, cpu->a[1] + 4), (int16_t)hle_read16(h, cpu->a[1] + 6),
                  hle_read16(h, cpu->a[1] + 8));
        set_d0(h, 0);
        break;
    case 0xC0: /* _SP_INIT */
        for (uint32_t a = 0xEB0000; a < 0xEB0400; a += 2) {
            v2_bus_write16(m, a, 0);
        }
        set_d0(h, 0);
        break;
    case 0xC1: /* _SP_ON */
        v2_bus_write16(m, 0xEB0808, (uint16_t)(v2_bus_read16(m, 0xEB0808) | 0x200u));
        v2_bus_write16(m, 0xE82600, (uint16_t)(v2_bus_read16(m, 0xE82600) | 0x40u));
        set_d0(h, 0);
        break;
    case 0xC2: /* _SP_OFF */
        v2_bus_write16(m, 0xEB0808, (uint16_t)(v2_bus_read16(m, 0xEB0808) & ~0x200u));
        v2_bus_write16(m, 0xE82600, (uint16_t)(v2_bus_read16(m, 0xE82600) & ~0x40u));
        set_d0(h, 0);
        break;
    case 0xC4: { /* _SP_DEFCG: D1 pattern, D2 size (0 8x8, 1 16x16), A1 data */
        const uint32_t bytes = (cpu->d[2] & 0xFFu) ? 128u : 32u;
        const uint32_t base = 0xEB8000u + (cpu->d[1] & 0xFFu) * bytes;

        for (uint32_t i = 0; i < bytes; i += 2) {
            v2_bus_write16(m, base + i, hle_read16(h, cpu->a[1] + i));
        }
        set_d0(h, 0);
        break;
    }
    case 0xC6: { /* _SP_REGST: D1 sprite, D2 x, D3 y, D4 code, D5 priority */
        const uint32_t base = 0xEB0000u + (cpu->d[1] & 0x7Fu) * 8u;

        if ((int32_t)cpu->d[2] >= 0) {
            v2_bus_write16(m, base, (uint16_t)cpu->d[2]);
        }
        if ((int32_t)cpu->d[3] >= 0) {
            v2_bus_write16(m, base + 2, (uint16_t)cpu->d[3]);
        }
        if ((int32_t)cpu->d[4] >= 0) {
            v2_bus_write16(m, base + 4, (uint16_t)cpu->d[4]);
        }
        if ((int32_t)cpu->d[5] >= 0) {
            v2_bus_write16(m, base + 6, (uint16_t)cpu->d[5]);
        }
        set_d0(h, 0);
        break;
    }
    case 0xC8: { /* _BGSCRLST: D1 BG, D2 x, D3 y */
        const uint32_t base = 0xEB0800u + (cpu->d[1] & 1u) * 4u;

        if ((int32_t)cpu->d[2] >= 0) {
            v2_bus_write16(m, base, (uint16_t)cpu->d[2]);
        }
        if ((int32_t)cpu->d[3] >= 0) {
            v2_bus_write16(m, base + 2, (uint16_t)cpu->d[3]);
        }
        set_d0(h, 0);
        break;
    }
    case 0xCA: /* _BGCTRLST */
        bg_control(h);
        break;
    case 0xCC: { /* _BGTEXTCL: D1 page, D2 code */
        const uint32_t base = (cpu->d[1] & 1u) ? 0xEBE000u : 0xEBC000u;

        for (uint32_t i = 0; i < 0x2000; i += 2) {
            v2_bus_write16(m, base + i, (uint16_t)cpu->d[2]);
        }
        set_d0(h, 0);
        break;
    }
    case 0xCD: { /* _BGTEXTST: D1 page, D2 x, D3 y, D4 code */
        const uint32_t base = (cpu->d[1] & 1u) ? 0xEBE000u : 0xEBC000u;

        v2_bus_write16(m, base + ((cpu->d[3] & 63u) * 64u + (cpu->d[2] & 63u)) * 2u,
                       (uint16_t)cpu->d[4]);
        set_d0(h, 0);
        break;
    }
    case 0xCF: { /* _SPALET: D1 colour code, D2 palette block, D3 colour */
        const uint32_t address = 0xE82200u + ((cpu->d[2] & 15u) * 16u + (cpu->d[1] & 15u)) * 2u;

        set_d0(h, v2_bus_read16(m, address));
        if ((int32_t)cpu->d[3] >= 0) {
            v2_bus_write16(m, address, (uint16_t)cpu->d[3]);
        }
        break;
    }
    default:
        implemented = false;
        set_d0(h, 0xFFFFFFFFu);
        break;
    }
    log_first_call(h, number, implemented);
    return true;
}

/*
 * _B_READ in a run alone (iocs_shadow_call): the sectors read from the disk
 * at once and written through the CPU's bus, which notes what they replace
 * so that it is undone; the drive's timing and the statistics untouched.
 * Returns D0 as disk_transfer leaves it.
 */
static uint32_t shadow_disk_read(v2_hle *h, v2_m68k_cpu *cpu)
{
    const uint32_t bytes = cpu->d[3];
    const uint64_t sectors_read = h->fdd.sectors_read;
    unsigned drive;
    unsigned lba;
    unsigned count;
    uint8_t *data;
    uint32_t result = 0;

    if (!floppy_drive(cpu->d[1], &drive) || !sector_address(cpu->d[2], &lba) || bytes == 0 ||
        bytes > V2_FDD_SECTORS * V2_FDD_SECTOR_SIZE) {
        return 0xFFFFFFFFu;
    }
    count = (bytes + V2_FDD_SECTOR_SIZE - 1) / V2_FDD_SECTOR_SIZE;
    data = malloc((size_t)count * V2_FDD_SECTOR_SIZE);
    if (data == NULL) {
        return 0xFFFFFFFFu;
    }
    if (!v2_fdd_read(&h->fdd, drive, lba, count, data)) {
        result = 0x48000000u;
    } else {
        for (size_t i = 0; i < (size_t)count * V2_FDD_SECTOR_SIZE; ++i) {
            v2_m68k_write8(cpu, cpu->a[1] + (uint32_t)i, data[i]);
        }
    }
    h->fdd.sectors_read = sectors_read;
    free(data);
    return result;
}

/* Input registers of iocs_shadow_call (bit n for Dn, 8 + n for An). */
enum {
    IN_D1 = 1u << 1,
    IN_D2 = 1u << 2,
    IN_D3 = 1u << 3,
    IN_D4 = 1u << 4,
    IN_D5 = 1u << 5,
    IN_A1 = 1u << 9
};

/*
 * _B_WRITE in a run alone: nothing written (the run that counts writes
 * it); D0 as disk_transfer would leave it.
 */
static uint32_t shadow_disk_write(v2_hle *h, const v2_m68k_cpu *cpu)
{
    const uint32_t bytes = cpu->d[3];
    unsigned drive;
    unsigned lba;

    if (!floppy_drive(cpu->d[1], &drive) || !sector_address(cpu->d[2], &lba) || bytes == 0 ||
        bytes > V2_FDD_SECTORS * V2_FDD_SECTOR_SIZE) {
        return 0xFFFFFFFFu;
    }
    return v2_fdd_disk(&h->fdd, drive) != 0 ? 0 : 0x48000000u;
}

bool iocs_shadow_call(v2_hle *h, v2_m68k_cpu *cpu, unsigned number, uint16_t *inputs)
{
    const v2_machine *m = h->m;

    switch (number) {
    case 0x03: /* _KEY_INIT */
    case 0x90: /* _G_CLR_ON: the graphics not cleared (the run that counts clears them) */
    case 0xC0: /* _SP_INIT: likewise the sprites */
        cpu->d[0] = 0;
        *inputs = 0;
        return true;
    case 0x10: /* _CRTMOD: the mode it returns, none set */
        cpu->d[0] = (uint32_t)h->crt_mode;
        *inputs = IN_D1;
        return true;
    case 0x45: /* _B_WRITE */
        cpu->d[0] = shadow_disk_write(h, cpu);
        *inputs = IN_D1 | IN_D2 | IN_D3 | IN_A1;
        return true;
    case 0x4E: { /* _B_DRVCHK: the status (all modes but 1-3, which inhibit the eject or not) */
        const unsigned mode = cpu->d[2] & 0xFFFFu;
        unsigned drive;

        if (mode >= 1 && mode <= 3) {
            return false;
        }
        if (!floppy_drive(cpu->d[1], &drive) || mode > 7) {
            cpu->d[0] = 0xFFFFFFFFu; /* as drive_check: an unknown mode returns -1 */
        } else if (mode == 0) {
            /* As v2_fdd_status, without counting the check (no disk comes in a run alone). */
            const v2_fdd_drive *d = &h->fdd.drive[drive];

            cpu->d[0] = d->disk == 0 ? (d->empty_checks > 0 && d->eject_inhibit
                                            ? V2_FDD_STATUS_NOT_READY | V2_FDD_STATUS_EJECT_INHIBIT
                                            : V2_FDD_STATUS_NOT_READY)
                                     : (V2_FDD_STATUS_INSERTED |
                                        (d->eject_inhibit ? V2_FDD_STATUS_EJECT_INHIBIT : 0u));
        } else {
            cpu->d[0] =
                (v2_fdd_disk(&h->fdd, drive) != 0 ? V2_FDD_STATUS_INSERTED
                                                  : V2_FDD_STATUS_NOT_READY) |
                (h->fdd.drive[drive].eject_inhibit ? V2_FDD_STATUS_EJECT_INHIBIT : 0u);
        }
        *inputs = IN_D1 | IN_D2;
        return true;
    }
    case 0x4F: { /* _B_EJECT: the disk left in its drive */
        unsigned drive;

        cpu->d[0] = floppy_drive(cpu->d[1], &drive) ? 0 : 0xFFFFFFFFu;
        *inputs = IN_D1;
        return true;
    }
    case 0x64: /* _ADPCMLOT: nothing played */
        cpu->d[0] = 0;
        *inputs = IN_D1 | IN_A1;
        return true;
    case 0xBA: /* _FILL: nothing drawn (the rectangle is in memory at A1) */
        cpu->d[0] = 0;
        *inputs = IN_A1;
        return true;
    case 0xC4: /* _SP_DEFCG: the pattern not defined */
        cpu->d[0] = 0;
        *inputs = IN_D1 | IN_D2 | IN_A1;
        return true;
    case 0xCA: /* _BGCTRLST: the BG left as it is */
        cpu->d[0] = 0;
        *inputs = IN_D1 | IN_D2 | IN_D3;
        return true;
    case 0x04: /* _BITSNS */
        cpu->d[0] = hle_key_group(h, cpu->d[1]);
        *inputs = IN_D1;
        return true;
    case 0x16: { /* _FNTADR, as iocs_call (the glyph not logged) */
        const v2_font_location where = v2_cgrom_locate16(cpu->d[1]);

        cpu->d[1] = where.bytes_per_row - 1u;
        cpu->d[2] = where.rows - 1u;
        cpu->d[0] = V2_CGROM_BASE + where.offset;
        *inputs = IN_D1 | IN_D2;
        return true;
    }
    case 0x1D: /* _SCROLL: the scroll registers, not written */
        cpu->d[0] = 0;
        *inputs = IN_D1 | IN_D2 | IN_D3;
        return true;
    case 0x1E: /* _B_CURON */
    case 0x1F: /* _B_CUROFF */
    case 0xC1: /* _SP_ON */
    case 0xC2: /* _SP_OFF */
        cpu->d[0] = 0;
        *inputs = 0;
        return true;
    case 0x20: { /* _B_PUTC: drawn through the CPU's bus, on the console of the run */
        const console_out out = {h, &h->shadow_console, cpu};

        cpu->d[0] = console_putc(&out, cpu->d[1] & 0xFFFFu);
        *inputs = IN_D1;
        return true;
    }
    case 0x21: { /* _B_PRINT: likewise */
        const console_out out = {h, &h->shadow_console, cpu};
        char text[256];
        const size_t length = hle_read_string(h, cpu->a[1], text, sizeof text);

        cpu->d[0] = console_print(&out, text, length);
        *inputs = IN_A1;
        cpu->a[1] += (uint32_t)length + 1u;
        return true;
    }
    case 0x22: /* _B_COLOR, on the console of the run */
        cpu->d[0] = console_color(&h->shadow_console, cpu->d[1]);
        *inputs = IN_D1;
        return true;
    case 0x23: /* _B_LOCATE, likewise */
        cpu->d[0] = console_locate(&h->shadow_console, cpu->d[1], cpu->d[2]);
        *inputs = IN_D1 | IN_D2;
        return true;
    case 0x3B: /* _JOYGET */
        cpu->d[0] = m->joystick[cpu->d[1] & 1u];
        *inputs = IN_D1;
        return true;
    case 0x46: /* _B_READ: the sectors written to memory through the CPU's bus */
        cpu->d[0] = shadow_disk_read(h, cpu);
        *inputs = IN_D1 | IN_D2 | IN_D3 | IN_A1;
        return true;
    case 0x68: /* _OPMSET */
        cpu->d[0] = 0;
        *inputs = IN_D1 | IN_D2;
        return true;
    case 0x6A: /* _OPMINTST: the handler (A1) neither installed nor removed */
        cpu->d[0] = 0;
        *inputs = IN_A1;
        return true;
    case 0x6B: /* _TIMERDST: likewise, and the timer (D1) not set */
    case 0x6C: /* _VDISPST: likewise, and timer A (D1: its count of frames) not set */
        cpu->d[0] = 0;
        *inputs = IN_D1 | IN_A1;
        return true;
    case 0xB1: /* _APAGE */
        cpu->d[0] = h->apage;
        *inputs = IN_D1;
        return true;
    case 0xB2: /* _VPAGE */
        cpu->d[0] = 0;
        *inputs = IN_D1;
        return true;
    case 0xB3: /* _HOME */
    case 0xC8: /* _BGSCRLST */
        cpu->d[0] = 0;
        *inputs = IN_D1 | IN_D2 | IN_D3;
        return true;
    case 0xC6: /* _SP_REGST */
        cpu->d[0] = 0;
        *inputs = IN_D1 | IN_D2 | IN_D3 | IN_D4 | IN_D5;
        return true;
    case 0xCD: /* _BGTEXTST */
        cpu->d[0] = 0;
        *inputs = IN_D1 | IN_D2 | IN_D3 | IN_D4;
        return true;
    default:
        return false;
    }
}

void iocs_init(v2_hle *h)
{
    h->console.x = 0;
    h->console.y = 0;
    h->console.color = 3;
    h->console.lead = 0;
    h->shadow_console = h->console;
    h->cursor_on = true;
    h->apage = 0;
    memset(h->keys, 0, sizeof h->keys);
    set_crt_mode(h, 16);
}
