/*
 * X68000 machine: bus, memories, I/O registers and raster timing.
 */
#include "machine/machine.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"
#include "base/log.h"
#include "x68k/x68k_names.h"

#define LOG_TAG "machine"

/* ---------------------------------------------------------------------------------------------
 * I/O access log
 */

typedef enum io_kind {
    IO_MODELLED, /* the register has its effect */
    IO_STORED,   /* the value is kept; its effect comes with a later stage */
    IO_UNHANDLED /* nothing is modelled behind this address */
} io_kind;

enum { IO_LOG_SLOTS = 8192 };

typedef struct io_entry {
    uint32_t address;
    uint8_t used;
    uint8_t kind;
    uint8_t read_sizes;
    uint8_t write_sizes;
    uint32_t reads;
    uint32_t writes;
    uint32_t first_pc;
    uint32_t last_value;
} io_entry;

struct v2_io_log {
    io_entry entry[IO_LOG_SLOTS];
    size_t used;
    bool full;
    uint32_t opm_writes[256];
};

static const char *kind_name(unsigned kind)
{
    switch (kind) {
    case IO_MODELLED:
        return "modelled";
    case IO_STORED:
        return "stored";
    default:
        return "unhandled";
    }
}

static void io_note(v2_machine *m, uint32_t address, bool write, unsigned size, uint32_t value,
                    io_kind kind)
{
    v2_io_log *log = m->io_log;
    uint32_t slot = (address * 2654435761u) >> 19;
    io_entry *e = NULL;

    if (m->peeking) {
        return; /* v2_machine_peek_register: not an access of the program */
    }
    for (unsigned probe = 0; probe < IO_LOG_SLOTS; ++probe) {
        io_entry *candidate = &log->entry[(slot + probe) & (IO_LOG_SLOTS - 1)];

        if (!candidate->used) {
            if (log->used >= IO_LOG_SLOTS - 1) {
                if (!log->full) {
                    log->full = true;
                    V2_LOGW(LOG_TAG, "I/O access log full: further addresses are not recorded");
                }
                return;
            }
            candidate->used = 1;
            candidate->address = address;
            candidate->kind = (uint8_t)kind;
            candidate->first_pc = m->cpu.last_pc;
            ++log->used;
            e = candidate;
            if (kind != IO_MODELLED) {
                char description[96];

                v2_io_describe(address, description, sizeof description);
                V2_LOG_AT(kind == IO_UNHANDLED ? V2_LOG_WARN : V2_LOG_DEBUG, "io",
                          "first %s %s of $%06X%s%s%s (%s) at PC $%06X, value $%0*X",
                          kind_name(kind), write ? "write" : "read", address,
                          description[0] ? " [" : "", description, description[0] ? "]" : "",
                          size == 1 ? "byte" : (size == 2 ? "word" : "long"), m->cpu.last_pc,
                          (int)size * 2, value);
            }
            break;
        }
        if (candidate->address == address) {
            e = candidate;
            break;
        }
    }
    if (e == NULL) {
        return;
    }
    if (write) {
        ++e->writes;
        e->write_sizes |= (uint8_t)size;
    } else {
        ++e->reads;
        e->read_sizes |= (uint8_t)size;
    }
    e->last_value = value;
}

static int compare_entries(const void *a, const void *b)
{
    const io_entry *x = a;
    const io_entry *y = b;

    return x->address < y->address ? -1 : (x->address > y->address ? 1 : 0);
}

void v2_machine_log_io_summary(const v2_machine *m)
{
    const v2_io_log *log = m->io_log;
    io_entry *list = malloc(sizeof *list * (log->used > 0 ? log->used : 1));
    size_t count = 0;
    size_t kinds[3] = {0, 0, 0};
    char text[160];

    if (list == NULL) {
        return;
    }
    for (size_t i = 0; i < IO_LOG_SLOTS; ++i) {
        if (log->entry[i].used) {
            list[count++] = log->entry[i];
            ++kinds[log->entry[i].kind];
        }
    }
    qsort(list, count, sizeof *list, compare_entries);
    V2_LOGI("io", "I/O addresses accessed: %zu (%zu modelled, %zu stored only, %zu unhandled)",
            count, kinds[IO_MODELLED], kinds[IO_STORED], kinds[IO_UNHANDLED]);
    for (size_t i = 0; i < count; ++i) {
        const io_entry *e = &list[i];
        char description[96];

        v2_io_describe(e->address, description, sizeof description);
        snprintf(text, sizeof text, "%-9s $%06X %-40s R%-8u W%-8u first PC $%06X last $%X",
                 kind_name(e->kind), e->address, description[0] ? description : "-",
                 (unsigned)e->reads, (unsigned)e->writes, e->first_pc, e->last_value);
        V2_LOGI("io", "  %s", text);
    }
    free(list);

    {
        char line[512];
        size_t length = 0;
        unsigned registers = 0;

        line[0] = '\0';
        for (unsigned r = 0; r < 256; ++r) {
            if (log->opm_writes[r] != 0) {
                ++registers;
                if (length + 16 < sizeof line) {
                    length += (size_t)snprintf(line + length, sizeof line - length, " %02X:%u", r,
                                               (unsigned)log->opm_writes[r]);
                }
            }
        }
        if (registers > 0) {
            V2_LOGI("io", "OPM registers written (register:count), %u registers:%s", registers,
                    line);
        }
    }
}

/* ---------------------------------------------------------------------------------------------
 * Raster timing
 */

static uint32_t raster_irq_line(const v2_machine *m)
{
    return m->crtc[9];
}

/*
 * Line length: R00 + 1 characters of 8 dots, at the dot clock of the mode. The
 * 31 kHz modes divide a 69.55199 MHz crystal by 6, 3 or 2 (256, 512 or 768
 * dots wide), the 15 kHz modes a 38.86363 MHz crystal by 8 or 4 (256 or 512
 * dots; 3 is assumed for the wider settings, which the game does not use).
 * The standard timings give 31.50 kHz and 15.98 kHz.
 */
static double line_cycles(const v2_machine *m)
{
    static const unsigned divisors31[4] = {6, 3, 2, 2};
    static const unsigned divisors15[4] = {8, 4, 3, 3};
    const bool khz31 = (m->crtc[20] & 0x10) != 0;
    const unsigned hd = m->crtc[20] & 3u;
    const double clock = khz31 ? V2_CRTC_CLOCK_31K_HZ : V2_CRTC_CLOCK_15K_HZ;
    const unsigned divisor = khz31 ? divisors31[hd] : divisors15[hd];
    const double dots = (double)((m->crtc[0] & 0xFFu) + 1u) * 8.0;
    const double cycles = dots * divisor * V2_CPU_CLOCK_HZ / clock;

    return cycles < 64.0 ? 64.0 : cycles; /* R00 not programmed yet */
}

static void raster_configure(v2_machine *m)
{
    v2_raster *r = &m->raster;

    r->line_cycles_x256 = (uint32_t)(256.0 * line_cycles(m) + 0.5);
    r->total_lines = (uint32_t)(m->crtc[4] & 0x3FF) + 1;
    if (r->total_lines < 16) {
        r->total_lines = 16;
    }
}

double v2_machine_frame_rate(const v2_machine *m)
{
    const double line = m->raster.line_cycles_x256 / 256.0;

    return (double)V2_CPU_CLOCK_HZ / (line * m->raster.total_lines);
}

static bool opm_irq(const v2_machine *m)
{
    return (m->opm.status & 3u) != 0;
}

static uint8_t gpip_inputs(const v2_machine *m, bool hsync_display)
{
    uint8_t v = V2_GPIP_ALARM | V2_GPIP_EXPON | V2_GPIP_UNUSED;

    if (!opm_irq(m)) {
        v |= V2_GPIP_FMIRQ;
    }
    if (m->raster.vdisp) {
        v |= V2_GPIP_VDISP;
    }
    if (m->raster.line != raster_irq_line(m)) {
        v |= V2_GPIP_CIRQ;
    }
    if (hsync_display) {
        v |= V2_GPIP_HSYNC;
    }
    return v;
}

/* H-SYNC display level for the current position in the line (retrace in the first 1/8). */
static bool hsync_display_now(const v2_machine *m)
{
    const uint64_t position = m->cpu.cycles - m->raster.line_start;
    const uint64_t line = m->raster.line_cycles_x256 >> 8;

    return position >= line / 8;
}

static void refresh_gpip(v2_machine *m)
{
    v2_mfp_set_gpip(&m->mfp, gpip_inputs(m, hsync_display_now(m)));
}

/* ---------------------------------------------------------------------------------------------
 * Devices with timing: OPM timers, ADPCM voice, DMAC transfers
 */

enum {
    DMAC_EMPTY_BLOCKS_MAX = 16, /* empty chained blocks in a row before a count error */
    DMAC_ERROR_COUNT = 0x0D,    /* error codes (CER) */
    DMAC_ERROR_SOFTWARE_ABORT = 0x11
};

static void adpcm_advance(v2_machine *m, uint64_t now);
static void adpcm_sync(v2_machine *m);
static void adpcm_configure(v2_machine *m);

static uint32_t opm_period_a(const v2_opm *o)
{
    const uint32_t ta = (uint32_t)o->reg[0x10] << 2 | (o->reg[0x11] & 3u);

    return 64u * (1024u - ta);
}

static uint32_t opm_period_b(const v2_opm *o)
{
    return 1024u * (256u - o->reg[0x12]);
}

static void opm_advance(v2_machine *m, uint32_t ticks)
{
    v2_opm *o = &m->opm;
    const uint8_t control = o->reg[0x14];

    if (control & 0x01) {
        uint32_t left = ticks;

        while (left >= o->timer_a_left) {
            left -= o->timer_a_left;
            o->timer_a_left = opm_period_a(o);
            if (control & 0x04) {
                o->status |= 0x01;
            }
        }
        o->timer_a_left -= left;
    }
    if (control & 0x02) {
        uint32_t left = ticks;

        while (left >= o->timer_b_left) {
            left -= o->timer_b_left;
            o->timer_b_left = opm_period_b(o);
            if (control & 0x08) {
                o->status |= 0x02;
            }
        }
        o->timer_b_left -= left;
    }
}

static void opm_write(v2_machine *m, uint8_t value)
{
    v2_opm *o = &m->opm;
    const uint8_t reg = o->address;
    const uint8_t previous = o->reg[reg];

    if (reg == 0x1B) {
        adpcm_sync(m); /* the samples due until now keep the previous ADPCM clock */
    }
    o->reg[reg] = value;
    ++o->writes;
    ++m->io_log->opm_writes[reg];
    if (m->sound.opm_write != NULL) {
        m->sound.opm_write(m->sound.context, m->cpu.cycles, reg, value);
    }
    if (reg == 0x1B) {
        adpcm_configure(m);
    }
    if (reg == 0x14) {
        if ((value & 0x80) && !o->csm_warned) {
            o->csm_warned = true;
            V2_LOGW(LOG_TAG, "OPM CSM mode (key-on by timer A) requested at PC $%06X: not emulated",
                    m->cpu.last_pc);
        }
        if (value & 0x10) {
            o->status &= (uint8_t)~0x01u;
        }
        if (value & 0x20) {
            o->status &= (uint8_t)~0x02u;
        }
        if ((value & 0x01) && !(previous & 0x01)) {
            o->timer_a_left = opm_period_a(o);
        }
        if ((value & 0x02) && !(previous & 0x02)) {
            o->timer_b_left = opm_period_b(o);
        }
        refresh_gpip(m);
        v2_machine_update_irq(m);
    }
}

/*
 * CPU cycles per ADPCM sample: 8 or 4 MHz (OPM register $1B bit 7, the CT2
 * output, set for 4 MHz: the game's drivers and the IPL code GLANG carries set
 * it for the 3.9 and 5.2 kHz rates) divided by 1024, 768 or 512 (PPI port C
 * bits 2-3). 640 cycles at 15.6 kHz.
 */
static uint32_t adpcm_period(const v2_machine *m)
{
    static const uint32_t dividers[4] = {1024, 768, 512, 512};
    const uint32_t clock = (m->opm.reg[0x1B] & 0x80) ? 4000000u : 8000000u;
    const uint32_t divider = dividers[(m->ppi_c >> 2) & 3u];

    return (uint32_t)((uint64_t)V2_CPU_CLOCK_HZ * divider / clock);
}

/*
 * Outputs switched on by PPI port C: a set bit 0 cuts the right output, a set
 * bit 1 the left one. The IPL code (copied in GLANG) turns the IOCS output
 * mode 1 (left) into bit 0 and mode 2 (right) into bit 1.
 */
static unsigned adpcm_outputs(const v2_machine *m)
{
    return ((m->ppi_c & 0x02) ? 0u : V2_ADPCM_LEFT) | ((m->ppi_c & 0x01) ? 0u : V2_ADPCM_RIGHT);
}

static void adpcm_emit(v2_machine *m, uint64_t cycle)
{
    const v2_adpcm *a = &m->adpcm;

    if (m->sound.adpcm_output != NULL) {
        m->sound.adpcm_output(m->sound.context, cycle, a->playing ? a->decoder.signal : 0,
                              a->outputs);
    }
}

/* Takes the clock and outputs set by OPM register $1B and PPI port C. */
static void adpcm_configure(v2_machine *m)
{
    v2_adpcm *a = &m->adpcm;
    const unsigned outputs = adpcm_outputs(m);

    a->period = adpcm_period(m);
    if (outputs != a->outputs) {
        a->outputs = outputs;
        adpcm_emit(m, m->cpu.cycles);
    }
}

/* A data byte (from the DMAC): its low nibble is decoded at the next sample. */
static void adpcm_receive(v2_machine *m, uint8_t value)
{
    m->adpcm.data = value;
    m->adpcm.high_nibble = false;
}

/*
 * Command register: bit 0 stops, bit 1 plays (the decoder starts again from
 * its reset state), bit 2 records.
 */
static void adpcm_command(v2_machine *m, uint8_t value, uint64_t cycle)
{
    v2_adpcm *a = &m->adpcm;
    const bool was_playing = a->playing;

    a->command = value;
    a->playing = (value & 0x01) == 0 && (value & 0x02) != 0;
    if (a->playing && !was_playing) {
        a->high_nibble = false;
        v2_msm6258_reset(&a->decoder);
        ++a->starts;
        V2_LOGT(LOG_TAG, "ADPCM playback starts at frame %llu (%u cycles per sample)",
                (unsigned long long)m->raster.frame, (unsigned)a->period);
    } else if (was_playing && !a->playing) {
        adpcm_emit(m, cycle);
    }
    if ((value & 0x05) == 0x04 && !a->record_warned) {
        a->record_warned = true;
        V2_LOGW(LOG_TAG, "ADPCM recording requested at PC $%06X: not emulated", m->cpu.last_pc);
    }
}

static uint8_t *dmac_channel(v2_machine *m, unsigned ch)
{
    return &m->dmac.reg[ch * 0x40u];
}

/* Bytes per transfer (OCR bits 4-5): byte, word, long word, or byte on an 8-bit port. */
static uint32_t dmac_unit(const uint8_t *r)
{
    switch ((r[0x05] >> 4) & 3u) {
    case 1:
        return 2;
    case 2:
        return 4;
    default:
        return 1;
    }
}

/* Bytes of the transfer described by a channel's registers (normal, array chain, link array). */
static uint32_t dmac_transfer_bytes(v2_machine *m, unsigned ch)
{
    const uint8_t *r = dmac_channel(m, ch);
    const unsigned chain = (r[0x05] >> 2) & 3u;
    const uint32_t unit = dmac_unit(r);
    uint32_t bytes = 0;

    if (chain == 2 || chain == 3) {
        uint32_t entry = v2_read_be32(&r[0x1C]) & 0xFFFFFFu;
        unsigned count = v2_read_be16(&r[0x1A]);

        for (unsigned i = 0; i < 1024; ++i) {
            const uint8_t *e = v2_machine_ram(m, entry, chain == 3 ? 10u : 6u);

            if (e == NULL) {
                break;
            }
            bytes += v2_read_be16(e + 4) * unit;
            if (chain == 3) {
                entry = v2_read_be32(e + 6) & 0xFFFFFFu;
                if (entry == 0) {
                    break;
                }
            } else {
                entry += 6;
                if (--count == 0) {
                    break;
                }
            }
        }
    } else {
        bytes = v2_read_be16(&r[0x0A]) * unit;
    }
    return bytes;
}

static uint32_t dmac_reg24(const uint8_t *r, unsigned offset)
{
    return v2_read_be32(&r[offset]) & 0xFFFFFFu;
}

/*
 * Loads the next block of a chained transfer into MAR and MTC: from the array
 * at BAR (6-byte entries, BTC of them left) or from the link entry at BAR
 * (10 bytes, the last 4 the address of the next entry, 0 at the end of the
 * chain). False when the chain is over.
 */
static bool dmac_load_block(v2_machine *m, uint8_t *r, bool first)
{
    const unsigned chain = (r[0x05] >> 2) & 3u;
    const uint32_t entry = dmac_reg24(r, 0x1C);

    if (chain == 2) {
        const uint16_t left = v2_read_be16(&r[0x1A]);

        if (left == 0) {
            return false;
        }
        v2_write_be16(&r[0x1A], (uint16_t)(left - 1u));
        v2_write_be32(&r[0x1C], entry + 6u);
    } else if (chain == 3) {
        if (!first && entry == 0) {
            return false;
        }
        v2_write_be32(&r[0x1C], v2_bus_read32(m, entry + 6u));
    } else {
        return false;
    }
    v2_write_be32(&r[0x0C], v2_bus_read32(m, entry));
    v2_write_be16(&r[0x0A], v2_bus_read16(m, entry + 4u));
    return true;
}

/* Ends the operation of channel 3 at a CPU cycle: complete, or stopped by an error (CER code). */
static void dmac_adpcm_end(v2_machine *m, uint8_t *r, uint8_t error, uint64_t cycle)
{
    r[0x00] = (uint8_t)((r[0x00] & ~0x08u) | 0x80u | (error != 0 ? 0x10u : 0u));
    if (error != 0) {
        r[0x01] = error;
    }
    m->dmac.running[3] = false;
    V2_LOGD("dmac", "channel 3 %s at frame %llu (%.2f s)",
            error != 0 ? "stopped by an error" : "complete", (unsigned long long)m->raster.frame,
            (double)cycle / V2_CPU_CLOCK_HZ);
    v2_machine_update_irq(m);
}

/* Channel 3 finished its block: goes on with the next one; false once the operation is over. */
static bool dmac_adpcm_next_block(v2_machine *m, uint8_t *r, uint64_t cycle)
{
    const unsigned chain = (r[0x05] >> 2) & 3u;

    if (chain == 2 || chain == 3) {
        if (dmac_load_block(m, r, false)) {
            return true;
        }
    } else if (r[0x07] & 0x40) {
        /* Continue mode: the next block comes from BAR and BTC. */
        memcpy(&r[0x0C], &r[0x1C], 4);
        memcpy(&r[0x0A], &r[0x1A], 2);
        r[0x07] &= (uint8_t)~0x40u;
        r[0x00] |= 0x40; /* block transfer complete */
        v2_machine_update_irq(m);
        return true;
    }
    dmac_adpcm_end(m, r, 0, cycle);
    return false;
}

static uint8_t dmac_read_byte(v2_machine *m, uint32_t address)
{
    return address < m->ram_size ? m->ram[address] : v2_bus_read8(m, address);
}

static void dmac_write_byte(v2_machine *m, uint32_t address, uint8_t value, uint64_t cycle)
{
    if (address >= 0xE92000 && address < 0xE94000) {
        /* The ADPCM voice, without the CPU access bookkeeping. */
        if ((address & 3u) == 3) {
            adpcm_receive(m, value);
        } else if ((address & 3u) == 1) {
            adpcm_command(m, value, cycle);
        }
    } else if (address < m->ram_size) {
        m->ram[address] = value;
    } else {
        v2_bus_write8(m, address, value);
    }
}

static uint32_t dmac_count(uint32_t address, unsigned mode)
{
    /* SCR fields: 1 counts up, 2 counts down, otherwise the address stays. */
    return mode == 1 ? address + 1u : (mode == 2 ? address - 1u : address);
}

/* The ADPCM voice asks channel 3 for a byte (cycle: time of the request). */
static void dmac_adpcm_request(v2_machine *m, uint64_t cycle)
{
    uint8_t *r = dmac_channel(m, 3);
    unsigned empty = 0;
    uint32_t mar;
    uint32_t dar;
    uint8_t value;

    if (!m->dmac.running[3] || (r[0x07] & 0x20) != 0) {
        return; /* idle, or halted (CCR bit 5) */
    }
    while (v2_read_be16(&r[0x0A]) == 0) {
        if (++empty > DMAC_EMPTY_BLOCKS_MAX) {
            V2_LOGW("dmac", "channel 3: %u empty blocks in a row, stopped (count error)",
                    (unsigned)DMAC_EMPTY_BLOCKS_MAX);
            dmac_adpcm_end(m, r, DMAC_ERROR_COUNT, cycle);
            return;
        }
        if (!dmac_adpcm_next_block(m, r, cycle)) {
            return;
        }
    }
    if (dmac_unit(r) != 1 && !m->dmac.size_warned) {
        m->dmac.size_warned = true;
        V2_LOGW("dmac", "channel 3 set for %u-byte operands (OCR $%02X): transferred as bytes",
                (unsigned)dmac_unit(r), r[0x05]);
    }
    mar = dmac_reg24(r, 0x0C);
    dar = dmac_reg24(r, 0x14);
    if (r[0x05] & 0x80) {
        /* Device to memory. */
        value = dmac_read_byte(m, dar);
        dmac_write_byte(m, mar, value, cycle);
    } else {
        value = dmac_read_byte(m, mar);
        dmac_write_byte(m, dar, value, cycle);
    }
    v2_write_be32(&r[0x0C], dmac_count(mar, (r[0x06] >> 2) & 3u) & 0xFFFFFFu);
    v2_write_be32(&r[0x14], dmac_count(dar, r[0x06] & 3u) & 0xFFFFFFu);
    v2_write_be16(&r[0x0A], (uint16_t)(v2_read_be16(&r[0x0A]) - 1u));
    ++m->dmac.bytes[3];
    if (v2_read_be16(&r[0x0A]) == 0) {
        dmac_adpcm_next_block(m, r, cycle);
    }
}

static void dmac_start(v2_machine *m, unsigned ch)
{
    uint8_t *r = dmac_channel(m, ch);

    r[0x00] = (uint8_t)((r[0x00] & 0x0F) | 0x08); /* active */
    m->dmac.running[ch] = true;
    if (ch == 3) {
        /* Paced by the ADPCM voice: one byte every second sample. */
        const unsigned chain = (r[0x05] >> 2) & 3u;

        if ((chain == 2 || chain == 3) && !dmac_load_block(m, r, true)) {
            dmac_adpcm_end(m, r, 0, m->cpu.cycles);
            return;
        }
        V2_LOGD("dmac", "channel 3 starts at frame %llu (%.2f s): %u bytes from $%06X%s",
                (unsigned long long)m->raster.frame, (double)m->cpu.cycles / V2_CPU_CLOCK_HZ,
                (unsigned)v2_read_be16(&r[0x0A]), (unsigned)dmac_reg24(r, 0x0C),
                chain == 3 ? " (link chain)" : (chain == 2 ? " (array chain)" : ""));
        return;
    }
    {
        const uint32_t bytes = dmac_transfer_bytes(m, ch);

        m->dmac.busy_until[ch] = m->cpu.cycles + (uint64_t)bytes * 2u;
        V2_LOGT("dmac", "channel %u start: %u bytes, CCR $%02X OCR $%02X", ch, (unsigned)bytes,
                r[0x07], r[0x05]);
    }
}

/* Channels 0-2: the transfer time has elapsed. */
static void dmac_complete(v2_machine *m, unsigned ch)
{
    uint8_t *r = dmac_channel(m, ch);

    if (r[0x07] & 0x40) {
        /* Continue mode: the next block comes from BAR and BTC. */
        memcpy(&r[0x0C], &r[0x1C], 4);
        memcpy(&r[0x0A], &r[0x1A], 2);
        r[0x07] &= (uint8_t)~0x40u;
        r[0x00] |= 0x40; /* block transfer complete */
        dmac_start(m, ch);
    } else {
        r[0x00] = (uint8_t)((r[0x00] & ~0x08u) | 0x80u); /* operation complete, not active */
        m->dmac.running[ch] = false;
    }
    v2_machine_update_irq(m);
}

static bool dmac_irq_channel(const v2_machine *m, unsigned *channel)
{
    for (unsigned ch = 0; ch < 4; ++ch) {
        const uint8_t *r = &m->dmac.reg[ch * 0x40u];

        if ((r[0x00] & 0xF0) != 0 && (r[0x07] & 0x08) != 0) {
            *channel = ch;
            return true;
        }
    }
    return false;
}

static void dmac_write(v2_machine *m, uint32_t offset, uint8_t value)
{
    const unsigned ch = (offset >> 6) & 3u;
    const unsigned reg = offset & 0x3Fu;
    uint8_t *r = dmac_channel(m, ch);

    if (offset == 0xFF) {
        m->dmac.reg[0xFF] = value;
        return;
    }
    if (ch == 3) {
        adpcm_sync(m); /* the bytes due until now go with the previous settings */
    }
    switch (reg) {
    case 0x00: /* CSR: writing 1 clears the status bits */
        r[0x00] &= (uint8_t)~(value & 0xF6u);
        v2_machine_update_irq(m);
        break;
    case 0x01: /* CER: read only */
        break;
    case 0x07: /* CCR */
        r[0x07] = (uint8_t)(value & ~0x80u);
        if (value & 0x10) {
            /* Software abort. */
            if (m->dmac.running[ch]) {
                m->dmac.running[ch] = false;
                r[0x00] = (uint8_t)((r[0x00] & ~0x08u) | 0x90u);
                r[0x01] = DMAC_ERROR_SOFTWARE_ABORT;
            }
        } else if (value & 0x80) {
            dmac_start(m, ch);
        }
        v2_machine_update_irq(m);
        break;
    default:
        r[reg] = value;
        break;
    }
}

static void advance_devices(v2_machine *m, uint64_t now)
{
    uint64_t elapsed;
    uint64_t scaled;
    uint32_t ticks;

    if (now <= m->devices_time) {
        return;
    }
    elapsed = now - m->devices_time;
    m->devices_time = now;
    /* 4 MHz device clock from the 10 MHz CPU clock: 2 ticks every 5 cycles. */
    scaled = elapsed * 2u + m->mfp_residue;
    ticks = (uint32_t)(scaled / 5u);
    m->mfp_residue = (uint32_t)(scaled % 5u);
    if (ticks > 0) {
        const uint8_t before = m->opm.status;

        v2_mfp_advance(&m->mfp, ticks);
        opm_advance(m, ticks);
        if (m->opm.status != before) {
            refresh_gpip(m);
        }
    }
    adpcm_advance(m, now);
    for (unsigned ch = 0; ch < 3; ++ch) {
        if (m->dmac.running[ch] && now >= m->dmac.busy_until[ch]) {
            dmac_complete(m, ch);
        }
    }
    v2_machine_update_irq(m);
}

/* Runs the ADPCM sample clock up to a CPU cycle: DMA requests, then decoding while playing. */
static void adpcm_advance(v2_machine *m, uint64_t now)
{
    v2_adpcm *a = &m->adpcm;

    while (a->next_tick <= now) {
        const uint64_t tick = a->next_tick;

        a->next_tick += a->period;
        if (a->request_phase) {
            dmac_adpcm_request(m, tick);
        }
        a->request_phase = !a->request_phase;
        if (a->playing) {
            const unsigned nibble = a->high_nibble ? (unsigned)(a->data >> 4) : (a->data & 15u);

            a->high_nibble = !a->high_nibble;
            v2_msm6258_decode(&a->decoder, nibble);
            ++a->samples;
            adpcm_emit(m, tick);
        }
    }
}

/* Brings the ADPCM voice up to the current CPU cycle, before a register change affecting it. */
static void adpcm_sync(v2_machine *m)
{
    adpcm_advance(m, m->cpu.cycles);
}

/* ---------------------------------------------------------------------------------------------
 * Interrupts
 */

void v2_machine_update_irq(v2_machine *m)
{
    unsigned channel;
    unsigned level = 0;

    if (v2_mfp_irq(&m->mfp)) {
        level = 6;
    } else if (dmac_irq_channel(m, &channel)) {
        level = 3;
    }
    v2_m68k_set_irq(&m->cpu, level);
}

static int bus_acknowledge(void *context, unsigned level)
{
    v2_machine *m = context;
    int vector = V2_M68K_AUTOVECTOR;

    if (level == 6) {
        vector = v2_mfp_acknowledge(&m->mfp);
        if (vector < 0) {
            vector = V2_VEC_SPURIOUS;
        }
    } else if (level == 3) {
        unsigned ch;

        if (dmac_irq_channel(m, &ch)) {
            const uint8_t *r = dmac_channel(m, ch);

            vector = (r[0x00] & 0x10) ? r[0x27] : r[0x25];
        } else {
            vector = V2_VEC_SPURIOUS;
        }
    }
    v2_machine_update_irq(m);
    return vector;
}

static void bus_reset(void *context)
{
    v2_machine *m = context;

    V2_LOGI(LOG_TAG, "RESET instruction at PC $%06X", m->cpu.last_pc);
}

/* ---------------------------------------------------------------------------------------------
 * Video memories
 */

static unsigned gvram_mode(const v2_machine *m)
{
    return (m->crtc[20] >> 8) & 3u; /* 0 16 colours, 1 256 colours, 3 65536 colours */
}

static uint16_t gvram_read(v2_machine *m, uint32_t address)
{
    const uint32_t offset = address - 0xC00000u;
    const unsigned page = offset >> 19;
    const uint16_t w = m->gvram[(offset & 0x7FFFFu) >> 1];

    switch (gvram_mode(m)) {
    case 3:
        if (page == 0) {
            return w;
        }
        break;
    case 1:
    case 2:
        if (page == 0) {
            return w & 0xFFu;
        }
        if (page == 1) {
            return w >> 8;
        }
        break;
    default:
        return (uint16_t)((w >> (page * 4)) & 0xFu);
    }
    io_note(m, address & 0xFFF000u, false, 2, 0, IO_UNHANDLED);
    return 0;
}

static void gvram_write(v2_machine *m, uint32_t address, uint16_t value)
{
    const uint32_t offset = address - 0xC00000u;
    const unsigned page = offset >> 19;
    uint16_t *w = &m->gvram[(offset & 0x7FFFFu) >> 1];

    switch (gvram_mode(m)) {
    case 3:
        if (page == 0) {
            *w = value;
            return;
        }
        break;
    case 1:
    case 2:
        if (page == 0) {
            *w = (uint16_t)((*w & 0xFF00u) | (value & 0xFFu));
            return;
        }
        if (page == 1) {
            *w = (uint16_t)((*w & 0x00FFu) | (value & 0xFFu) << 8);
            return;
        }
        break;
    default: {
        const unsigned shift = page * 4;

        *w = (uint16_t)((*w & ~(0xFu << shift)) | (value & 0xFu) << shift);
        return;
    }
    }
    io_note(m, address & 0xFFF000u, true, 2, value, IO_UNHANDLED);
}

unsigned v2_machine_text_targets(uint32_t offset, uint16_t r21, uint16_t r23, uint16_t lanes,
                                 uint32_t planes[4], uint16_t *bits)
{
    const uint32_t in_plane = offset & 0x1FFFEu;
    unsigned count = 0;

    *bits = (r21 & 0x0200) ? (uint16_t)(lanes & ~r23) : lanes;
    if (r21 & 0x0100) {
        for (unsigned p = 0; p < 4; ++p) {
            if (r21 & (0x10u << p)) {
                planes[count++] = p * 0x20000u + in_plane;
            }
        }
    } else {
        planes[count++] = offset & 0x7FFFEu;
    }
    return count;
}

/* Text VRAM write through CRTC R21: simultaneous-plane writes (bit 8) and bit mask R23 (bit 9). */
static void tvram_write(v2_machine *m, uint32_t address, uint16_t value, uint16_t lanes)
{
    uint32_t planes[4];
    uint16_t bits;
    const unsigned count =
        v2_machine_text_targets(address - 0xE00000u, m->crtc[21], m->crtc[23], lanes, planes, &bits);

    for (unsigned i = 0; i < count; ++i) {
        uint8_t *p = m->tvram + planes[i];

        v2_write_be16(p, (uint16_t)((v2_read_be16(p) & ~bits) | (value & bits)));
    }
}

/* ---------------------------------------------------------------------------------------------
 * Byte-wide I/O devices (registers on odd addresses)
 */

static uint8_t io_read_byte(v2_machine *m, uint32_t a)
{
    if (a >= 0xE84000 && a < 0xE86000) {
        const uint32_t offset = a & 0xFFu;

        io_note(m, a & ~0x1F00u, false, 1, m->dmac.reg[offset],
                ((offset >> 6) & 3u) == 3 ? IO_MODELLED : IO_STORED);
        return m->dmac.reg[offset];
    }
    if (a >= 0xE88000 && a < 0xE8A000) {
        const uint32_t offset = (a - 0xE88000u) & 0x3Fu;
        uint8_t v = 0xFF;

        if ((offset & 1u) && offset / 2 < V2_MFP_REGISTER_COUNT) {
            const unsigned reg = offset / 2;

            if (reg == V2_MFP_GPIP && m->peeking) {
                /* The inputs as a read would see them, the MFP left as it is. */
                const uint8_t inputs = gpip_inputs(m, hsync_display_now(m));

                return (uint8_t)((inputs & ~m->mfp.ddr) | (m->mfp.gpip_out & m->mfp.ddr));
            }
            if (reg == V2_MFP_GPIP) {
                refresh_gpip(m);
            }
            v = v2_mfp_read(&m->mfp, reg);
            io_note(m, 0xE88000u + offset, false, 1, v,
                    reg >= V2_MFP_SCR ? IO_STORED : IO_MODELLED);
        } else {
            io_note(m, a, false, 1, v, IO_UNHANDLED);
        }
        return v;
    }
    if (a >= 0xE8E000 && a < 0xE90000) {
        const uint32_t offset = (a - 0xE8E000u) & 0x0Fu;
        uint8_t v = 0xFF;

        if (offset & 1u) {
            v = m->sysport[offset / 2];
            if (offset == 0x0B) {
                v = 0xFF; /* MPU type: 68000 */
            }
        }
        io_note(m, 0xE8E000u + offset, false, 1, v, IO_STORED);
        return v;
    }
    if (a >= 0xE90000 && a < 0xE92000) {
        const uint32_t offset = (a - 0xE90000u) & 3u;

        if (offset == 3) {
            io_note(m, 0xE90003, false, 1, m->opm.status, IO_MODELLED);
            return m->opm.status; /* never busy */
        }
        io_note(m, 0xE90000u + offset, false, 1, 0xFF, IO_UNHANDLED);
        return 0xFF;
    }
    if (a >= 0xE92000 && a < 0xE94000) {
        const uint32_t offset = (a - 0xE92000u) & 3u;
        const uint8_t v = (offset == 1) ? (uint8_t)(m->adpcm.playing ? 0x40 : 0xC0) : 0xFF;

        io_note(m, 0xE92000u + offset, false, 1, v, IO_MODELLED);
        return v;
    }
    if (a >= 0xE9A000 && a < 0xE9C000) {
        const uint32_t offset = (a - 0xE9A000u) & 7u;
        uint8_t v = 0xFF;

        switch (offset) {
        case 1:
            v = m->joystick[0];
            break;
        case 3:
            v = m->joystick[1];
            break;
        case 5:
            v = m->ppi_c;
            break;
        default:
            break;
        }
        io_note(m, 0xE9A000u + offset, false, 1, v, offset <= 5 ? IO_MODELLED : IO_STORED);
        return v;
    }
    if (a >= 0xE9C000 && a < 0xE9E000) {
        const uint32_t offset = (a - 0xE9C000u) & 3u;

        io_note(m, 0xE9C000u + offset, false, 1, m->ioc[offset], IO_STORED);
        return m->ioc[offset];
    }
    io_note(m, a, false, 1, 0xFF, IO_UNHANDLED);
    return 0xFF;
}

static void io_write_byte(v2_machine *m, uint32_t a, uint8_t value)
{
    if (a >= 0xE84000 && a < 0xE86000) {
        const uint32_t offset = a & 0xFFu;

        io_note(m, a & ~0x1F00u, true, 1, value,
                ((offset >> 6) & 3u) == 3 ? IO_MODELLED : IO_STORED);
        dmac_write(m, offset, value);
        return;
    }
    if (a >= 0xE88000 && a < 0xE8A000) {
        const uint32_t offset = (a - 0xE88000u) & 0x3Fu;

        if ((offset & 1u) && offset / 2 < V2_MFP_REGISTER_COUNT) {
            const unsigned reg = offset / 2;

            io_note(m, 0xE88000u + offset, true, 1, value,
                    reg >= V2_MFP_SCR ? IO_STORED : IO_MODELLED);
            v2_mfp_write(&m->mfp, reg, value);
            v2_machine_update_irq(m);
        } else {
            io_note(m, a, true, 1, value, IO_UNHANDLED);
        }
        return;
    }
    if (a >= 0xE8E000 && a < 0xE90000) {
        const uint32_t offset = (a - 0xE8E000u) & 0x0Fu;

        if (offset & 1u) {
            m->sysport[offset / 2] = value;
        }
        io_note(m, 0xE8E000u + offset, true, 1, value, IO_STORED);
        return;
    }
    if (a >= 0xE90000 && a < 0xE92000) {
        const uint32_t offset = (a - 0xE90000u) & 3u;

        if (offset == 1) {
            m->opm.address = value;
            io_note(m, 0xE90001, true, 1, value, IO_MODELLED);
        } else if (offset == 3) {
            /* Timers here, sound through the sound hooks. */
            io_note(m, 0xE90003, true, 1, value, IO_MODELLED);
            opm_write(m, value);
        } else {
            io_note(m, 0xE90000u + offset, true, 1, value, IO_UNHANDLED);
        }
        return;
    }
    if (a >= 0xE92000 && a < 0xE94000) {
        const uint32_t offset = (a - 0xE92000u) & 3u;

        adpcm_sync(m);
        if (offset == 1) {
            adpcm_command(m, value, m->cpu.cycles);
        } else if (offset == 3) {
            adpcm_receive(m, value);
        }
        io_note(m, 0xE92000u + offset, true, 1, value, IO_MODELLED);
        return;
    }
    if (a >= 0xE9A000 && a < 0xE9C000) {
        const uint32_t offset = (a - 0xE9A000u) & 7u;
        const uint8_t before = m->ppi_c;

        adpcm_sync(m);
        if (offset == 5) {
            m->ppi_c = value;
        } else if (offset == 7) {
            m->ppi_control = value;
            if ((value & 0x80) == 0) {
                /* Bit set/reset of port C. */
                const unsigned bit = (value >> 1) & 7u;

                if (value & 1) {
                    m->ppi_c |= (uint8_t)(1u << bit);
                } else {
                    m->ppi_c &= (uint8_t)~(1u << bit);
                }
            }
        }
        if (((m->ppi_c ^ before) & 0x0Fu) != 0) {
            adpcm_configure(m); /* ADPCM rate (bits 2-3) and outputs (bits 0-1) */
        }
        io_note(m, 0xE9A000u + offset, true, 1, value,
                (offset == 5 || offset == 7) ? IO_MODELLED : IO_STORED);
        return;
    }
    if (a >= 0xE9C000 && a < 0xE9E000) {
        const uint32_t offset = (a - 0xE9C000u) & 3u;

        m->ioc[offset] = value;
        io_note(m, 0xE9C000u + offset, true, 1, value, IO_STORED);
        return;
    }
    io_note(m, a, true, 1, value, IO_UNHANDLED);
}

/* ---------------------------------------------------------------------------------------------
 * Word-wide areas
 */

static bool crtc_register(uint32_t a, unsigned *index)
{
    if (a >= 0xE80000 && a < 0xE80030) {
        *index = (a - 0xE80000u) / 2;
        return true;
    }
    return false;
}

/* R05 (vertical sync end), R08 (external sync adjust) and R22 (raster copy) have no effect yet. */
static io_kind crtc_kind(unsigned index)
{
    switch (index) {
    case 5:
    case 8:
    case 22:
        return IO_STORED;
    default:
        return IO_MODELLED;
    }
}

static void crtc_write(v2_machine *m, unsigned index, uint16_t value, uint16_t lanes)
{
    m->crtc[index] = (uint16_t)((m->crtc[index] & ~lanes) | (value & lanes));
    if (index == 0 || index == 4 || index == 20) {
        raster_configure(m);
    }
}

/* Word read of an address at or above the end of RAM (even address). */
static uint16_t io_read16(v2_machine *m, uint32_t a)
{
    unsigned index;

    if (a < 0xC00000) {
        io_note(m, a & 0xFF0000u, false, 2, 0xFFFF, IO_UNHANDLED);
        return 0xFFFF;
    }
    if (a < 0xE00000) {
        return gvram_read(m, a);
    }
    if (a < 0xE80000) {
        return v2_read_be16(m->tvram + (a - 0xE00000u));
    }
    if (crtc_register(a, &index)) {
        io_note(m, a, false, 2, m->crtc[index], crtc_kind(index));
        return m->crtc[index];
    }
    if (a >= 0xE80000 && a < 0xE82000) {
        if ((a & ~1u) == 0xE80480) {
            io_note(m, 0xE80481, false, 2, m->crtc_operation, IO_STORED);
            return m->crtc_operation;
        }
        io_note(m, a, false, 2, 0xFFFF, IO_UNHANDLED);
        return 0xFFFF;
    }
    if (a >= 0xE82000 && a < 0xE84000) {
        if (a < 0xE82400) {
            return v2_read_be16(m->palette + (a - 0xE82000u));
        }
        if (a < 0xE82700) {
            const unsigned r = (a - 0xE82400u) >> 8;

            io_note(m, 0xE82400u + r * 0x100u, false, 2, m->vc[r], IO_MODELLED);
            return m->vc[r];
        }
        io_note(m, a, false, 2, 0xFFFF, IO_UNHANDLED);
        return 0xFFFF;
    }
    if (a >= V2_SPRITE_BASE && a < V2_SPRITE_BASE + V2_SPRITE_SIZE) {
        const uint32_t offset = a - V2_SPRITE_BASE;

        if (offset >= 0x400 && offset < 0x8000) {
            io_note(m, a, false, 2, v2_read_be16(m->sprite + offset),
                    (offset >= 0x800 && offset < 0x812) ? IO_MODELLED : IO_UNHANDLED);
        }
        return v2_read_be16(m->sprite + offset);
    }
    if (a >= V2_SRAM_BASE && a < V2_SRAM_BASE + V2_SRAM_SIZE) {
        const uint16_t v = v2_read_be16(m->sram + (a - V2_SRAM_BASE));

        io_note(m, a, false, 2, v, IO_STORED);
        return v;
    }
    if (a >= V2_CGROM_BASE && a < V2_CGROM_BASE + V2_CGROM_SIZE) {
        const uint16_t v = v2_read_be16(m->cgrom + (a - V2_CGROM_BASE));

        io_note(m, a & 0xFFF000u, false, 2, v, m->cgrom_loaded ? IO_MODELLED : IO_UNHANDLED);
        return v;
    }
    if (a >= V2_ROM_BASE) {
        return v2_read_be16(m->rom + (a - V2_ROM_BASE));
    }
    if (a >= 0xE84000 && a < 0xE86000) {
        /* The DMAC is a 16-bit device. */
        return (uint16_t)((unsigned)io_read_byte(m, a) << 8 | io_read_byte(m, a + 1));
    }
    /* 8-bit devices answer on the low byte. */
    return (uint16_t)(0xFF00u | io_read_byte(m, a + 1));
}

static void io_write16(v2_machine *m, uint32_t a, uint16_t value)
{
    unsigned index;

    if (a < 0xC00000) {
        io_note(m, a & 0xFF0000u, true, 2, value, IO_UNHANDLED);
        return;
    }
    if (a < 0xE00000) {
        gvram_write(m, a, value);
        return;
    }
    if (a < 0xE80000) {
        tvram_write(m, a, value, 0xFFFF);
        return;
    }
    if (crtc_register(a, &index)) {
        io_note(m, a, true, 2, value, crtc_kind(index));
        crtc_write(m, index, value, 0xFFFF);
        return;
    }
    if (a >= 0xE80000 && a < 0xE82000) {
        if ((a & ~1u) == 0xE80480) {
            m->crtc_operation = (uint8_t)value;
            io_note(m, 0xE80481, true, 2, value, IO_STORED);
            return;
        }
        io_note(m, a, true, 2, value, IO_UNHANDLED);
        return;
    }
    if (a >= 0xE82000 && a < 0xE84000) {
        if (a < 0xE82400) {
            v2_write_be16(m->palette + (a - 0xE82000u), value);
            return;
        }
        if (a < 0xE82700) {
            const unsigned r = (a - 0xE82400u) >> 8;

            m->vc[r] = value;
            io_note(m, 0xE82400u + r * 0x100u, true, 2, value, IO_MODELLED);
            return;
        }
        io_note(m, a, true, 2, value, IO_UNHANDLED);
        return;
    }
    if (a >= V2_SPRITE_BASE && a < V2_SPRITE_BASE + V2_SPRITE_SIZE) {
        const uint32_t offset = a - V2_SPRITE_BASE;

        if (offset >= 0x400 && offset < 0x8000) {
            const bool control = offset >= 0x800 && offset < 0x812;

            io_note(m, a, true, 2, value, control ? IO_MODELLED : IO_UNHANDLED);
            if (!control) {
                return;
            }
        }
        v2_write_be16(m->sprite + offset, value);
        return;
    }
    if (a >= V2_SRAM_BASE && a < V2_SRAM_BASE + V2_SRAM_SIZE) {
        io_note(m, a, true, 2, value, IO_STORED);
        if (m->sysport[6] == 0x31) {
            v2_write_be16(m->sram + (a - V2_SRAM_BASE), value);
        }
        return;
    }
    if (a >= 0xF00000) {
        io_note(m, a & 0xFFF000u, true, 2, value, IO_UNHANDLED);
        return;
    }
    if (a >= 0xE84000 && a < 0xE86000) {
        io_write_byte(m, a, (uint8_t)(value >> 8));
        io_write_byte(m, a + 1, (uint8_t)value);
        return;
    }
    io_write_byte(m, a + 1, (uint8_t)value);
}

static uint8_t io_read8(v2_machine *m, uint32_t a)
{
    if ((a >= 0xC00000 && a < 0xE88000 && !(a >= 0xE84000 && a < 0xE86000)) ||
        (a >= V2_SPRITE_BASE && a < 0xEE0000) || a >= 0xF00000 || a < 0xC00000) {
        const uint16_t w = io_read16(m, a & ~1u);

        return (uint8_t)((a & 1u) ? w : w >> 8);
    }
    return io_read_byte(m, a);
}

static void io_write8(v2_machine *m, uint32_t a, uint8_t value)
{
    unsigned index;

    if (a >= 0xC00000 && a < 0xE00000) {
        if (gvram_mode(m) == 3) {
            const uint16_t w = gvram_read(m, a & ~1u);

            gvram_write(m, a & ~1u,
                        (a & 1u) ? (uint16_t)((w & 0xFF00u) | value)
                                 : (uint16_t)((w & 0x00FFu) | (unsigned)value << 8));
        } else if (a & 1u) {
            gvram_write(m, a & ~1u, value);
        }
        return;
    }
    if (a >= 0xE00000 && a < 0xE80000) {
        tvram_write(m, a, (a & 1u) ? value : (uint16_t)((unsigned)value << 8),
                    (a & 1u) ? 0x00FF : 0xFF00);
        return;
    }
    if (crtc_register(a, &index)) {
        io_note(m, a & ~1u, true, 1, value, crtc_kind(index));
        crtc_write(m, index, (a & 1u) ? value : (uint16_t)((unsigned)value << 8),
                   (a & 1u) ? 0x00FF : 0xFF00);
        return;
    }
    if (a >= 0xE80000 && a < 0xE82000) {
        if (a == 0xE80481) {
            m->crtc_operation = value;
            io_note(m, 0xE80481, true, 1, value, IO_STORED);
            return;
        }
        io_note(m, a, true, 1, value, IO_UNHANDLED);
        return;
    }
    if (a >= 0xE82000 && a < 0xE84000) {
        if (a < 0xE82400) {
            m->palette[a - 0xE82000u] = value;
            return;
        }
        if (a < 0xE82700) {
            const unsigned r = (a - 0xE82400u) >> 8;

            m->vc[r] = (a & 1u) ? (uint16_t)((m->vc[r] & 0xFF00u) | value)
                                : (uint16_t)((m->vc[r] & 0x00FFu) | (unsigned)value << 8);
            io_note(m, 0xE82400u + r * 0x100u, true, 1, value, IO_MODELLED);
            return;
        }
        io_note(m, a, true, 1, value, IO_UNHANDLED);
        return;
    }
    if (a >= V2_SPRITE_BASE && a < V2_SPRITE_BASE + V2_SPRITE_SIZE) {
        const uint32_t offset = a - V2_SPRITE_BASE;

        if (offset >= 0x400 && offset < 0x8000) {
            const bool control = offset >= 0x800 && offset < 0x812;

            io_note(m, a & ~1u, true, 1, value, control ? IO_MODELLED : IO_UNHANDLED);
            if (!control) {
                return;
            }
        }
        m->sprite[offset] = value;
        return;
    }
    if (a >= V2_SRAM_BASE && a < V2_SRAM_BASE + V2_SRAM_SIZE) {
        io_note(m, a, true, 1, value, IO_STORED);
        if (m->sysport[6] == 0x31) {
            m->sram[a - V2_SRAM_BASE] = value;
        }
        return;
    }
    if (a < 0xC00000 || a >= 0xF00000 || (a >= 0xEC0000 && a < V2_SRAM_BASE) ||
        (a >= V2_SRAM_BASE + V2_SRAM_SIZE)) {
        io_note(m, a < 0xC00000 ? (a & 0xFF0000u) : a, true, 1, value, IO_UNHANDLED);
        return;
    }
    io_write_byte(m, a, value);
}

/* ---------------------------------------------------------------------------------------------
 * CPU bus
 */

static uint8_t bus_read8(void *context, uint32_t a)
{
    v2_machine *m = context;

    if (a < m->ram_size) {
        return m->ram[a];
    }
    return io_read8(m, a);
}

static uint16_t bus_read16(void *context, uint32_t a)
{
    v2_machine *m = context;

    if (a < m->ram_size) {
        return v2_read_be16(m->ram + a);
    }
    return io_read16(m, a);
}

static void bus_write8(void *context, uint32_t a, uint8_t value)
{
    v2_machine *m = context;

    if (a < m->ram_size) {
        m->ram[a] = value;
        return;
    }
    io_write8(m, a, value);
}

static void bus_write16(void *context, uint32_t a, uint16_t value)
{
    v2_machine *m = context;

    if (a < m->ram_size) {
        v2_write_be16(m->ram + a, value);
        return;
    }
    io_write16(m, a, value);
}

static size_t bus_fetch(void *context, uint32_t a, uint8_t *out, size_t capacity)
{
    v2_machine *m = context;

    if (a + capacity <= m->ram_size) {
        memcpy(out, m->ram + a, capacity);
        return capacity;
    }
    if (a >= V2_ROM_BASE && a + capacity <= V2_ROM_BASE + V2_ROM_SIZE) {
        memcpy(out, m->rom + (a - V2_ROM_BASE), capacity);
        return capacity;
    }
    for (size_t i = 0; i + 1 < capacity; i += 2) {
        const uint32_t address = (a + (uint32_t)i) & V2_M68K_ADDRESS_MASK;
        const uint16_t w =
            address < m->ram_size ? v2_read_be16(m->ram + address) : io_read16(m, address & ~1u);

        out[i] = (uint8_t)(w >> 8);
        out[i + 1] = (uint8_t)w;
    }
    return capacity;
}

uint8_t v2_bus_read8(v2_machine *m, uint32_t address)
{
    return bus_read8(m, address & V2_M68K_ADDRESS_MASK);
}

uint16_t v2_bus_read16(v2_machine *m, uint32_t address)
{
    return bus_read16(m, address & V2_M68K_ADDRESS_MASK & ~1u);
}

uint32_t v2_bus_read32(v2_machine *m, uint32_t address)
{
    return (uint32_t)v2_bus_read16(m, address) << 16 | v2_bus_read16(m, address + 2);
}

void v2_bus_write8(v2_machine *m, uint32_t address, uint8_t value)
{
    bus_write8(m, address & V2_M68K_ADDRESS_MASK, value);
}

void v2_bus_write16(v2_machine *m, uint32_t address, uint16_t value)
{
    bus_write16(m, address & V2_M68K_ADDRESS_MASK & ~1u, value);
}

void v2_bus_write32(v2_machine *m, uint32_t address, uint32_t value)
{
    v2_bus_write16(m, address, (uint16_t)(value >> 16));
    v2_bus_write16(m, address + 2, (uint16_t)value);
}

uint8_t *v2_machine_ram(v2_machine *m, uint32_t address, uint32_t size)
{
    address &= V2_M68K_ADDRESS_MASK;
    if (address >= m->ram_size || size > m->ram_size - address) {
        return NULL;
    }
    return m->ram + address;
}

bool v2_machine_is_memory(const v2_machine *m, uint32_t address, bool write)
{
    address &= V2_M68K_ADDRESS_MASK;
    if (address >= 0xC00000u && address < 0xE00000u) {
        /* The pages of the mode: one at 65536 colours, two at 256, four at 16. */
        static const uint32_t pages[4] = {4, 2, 2, 1};

        return (address - 0xC00000u) >> 19 < pages[gvram_mode(m)];
    }
    if (address >= 0xE00000u && address < 0xE80000u) {
        return !write || (m->crtc[21] & 0x0300u) == 0;
    }
    if (address >= 0xE82000u && address < 0xE82000u + V2_PALETTE_SIZE) {
        return true;
    }
    if (address >= V2_SPRITE_BASE && address < V2_SPRITE_BASE + V2_SPRITE_SIZE) {
        const uint32_t offset = address - V2_SPRITE_BASE;

        return offset < 0x400u || offset >= 0x8000u;
    }
    return !write && address >= V2_ROM_BASE;
}

uint16_t v2_machine_peek_register(v2_machine *m, uint32_t address, unsigned size)
{
    uint16_t value;

    address &= V2_M68K_ADDRESS_MASK;
    m->peeking = true;
    if (address < m->ram_size) {
        value = size == 1 ? m->ram[address] : v2_read_be16(m->ram + (address & ~1u));
    } else if (size == 1) {
        value = io_read8(m, address);
    } else {
        value = io_read16(m, address & ~1u);
    }
    m->peeking = false;
    return value;
}

unsigned v2_machine_register_kind(const v2_machine *m, uint32_t address)
{
    address &= V2_M68K_ADDRESS_MASK;
    (void)m;
    if (address >= 0xE80028u && address < 0xE8002Cu) {
        return V2_REGISTER_MAPPING; /* R20 (memory mode), R21 (text VRAM planes and mask) */
    }
    if (address >= 0xE8002Eu && address < 0xE80030u) {
        return V2_REGISTER_MAPPING; /* R23 (text VRAM bit mask) */
    }
    if (address < 0xE80030u && address >= 0xE80000u) {
        return V2_REGISTER_STORED; /* the other CRTC registers */
    }
    if ((address & ~1u) == 0xE80480u) {
        return V2_REGISTER_STORED; /* CRTC operation port */
    }
    if ((address & ~1u) == 0xE82400u || (address & ~1u) == 0xE82500u ||
        (address & ~1u) == 0xE82600u) {
        return V2_REGISTER_STORED; /* video controller R0-R2 */
    }
    if (address >= V2_SPRITE_BASE + 0x800u && address < V2_SPRITE_BASE + 0x812u) {
        return V2_REGISTER_STORED; /* sprite and BG control */
    }
    if (address >= 0xE88000u && address < 0xE88040u && (address & 1u) != 0) {
        switch ((address - 0xE88000u) / 2u) {
        case V2_MFP_AER:
        case V2_MFP_DDR:
        case V2_MFP_IERA:
        case V2_MFP_IERB:
        case V2_MFP_IMRA:
        case V2_MFP_IMRB:
        case V2_MFP_VR:
        case V2_MFP_TACR:
        case V2_MFP_TBCR:
        case V2_MFP_TCDCR:
            return V2_REGISTER_STORED;
        default:
            return V2_REGISTER_OTHER;
        }
    }
    if (address == 0xE9A005u) {
        return V2_REGISTER_STORED; /* PPI port C */
    }
    if (address == 0xE90001u || address == 0xE90003u || address == 0xE92001u ||
        address == 0xE92003u) {
        return V2_REGISTER_SEPARATE; /* OPM address/data and status, ADPCM command/data and status
                                      */
    }
    if (address >= 0xE8E000u && address < 0xE8E010u && (address & 1u) != 0 &&
        address != 0xE8E00Bu) {
        return V2_REGISTER_STORED; /* system port */
    }
    if (address >= 0xE9C000u && address < 0xE9C004u) {
        return V2_REGISTER_STORED; /* I/O controller */
    }
    return V2_REGISTER_OTHER;
}

bool v2_machine_peek(const v2_machine *m, uint32_t address, uint8_t *value)
{
    address &= V2_M68K_ADDRESS_MASK;
    if (address < m->ram_size) {
        *value = m->ram[address];
        return true;
    }
    if (address >= 0xC00000u && address < 0xC00000u + V2_GVRAM_WORDS * 2u) {
        const uint16_t word = m->gvram[(address - 0xC00000u) >> 1];

        *value = (uint8_t)((address & 1u) != 0 ? word : word >> 8);
        return true;
    }
    if (address >= 0xE00000u && address < 0xE80000u) {
        *value = m->tvram[address - 0xE00000u];
        return true;
    }
    if (address >= 0xE82000u && address < 0xE82000u + V2_PALETTE_SIZE) {
        *value = m->palette[address - 0xE82000u];
        return true;
    }
    if (address >= 0xEB0000u && address < 0xEC0000u) {
        *value = m->sprite[address - 0xEB0000u];
        return true;
    }
    return false;
}

/* One step of the state hash: mixes a 64-bit word into h (multiply and rotate). */
static uint64_t hash_mix(uint64_t h, uint64_t word)
{
    word *= 0x87C37B91114253D5u;
    word = (word << 31) | (word >> 33);
    h ^= word * 0x4CF5AD432745937Fu;
    return ((h << 27) | (h >> 37)) * 5u + 0x52DCE729u;
}

uint32_t v2_machine_state_hash(const v2_machine *m)
{
    const v2_m68k_cpu *cpu = &m->cpu;
    uint64_t h = m->ram_size;

    /* Main memory eight bytes at a time (its size is a multiple of 1 MiB). */
    for (uint32_t offset = 0; offset + 8 <= m->ram_size; offset += 8) {
        uint64_t word;

        memcpy(&word, m->ram + offset, sizeof word);
        h = hash_mix(h, word);
    }
    for (unsigned i = 0; i < 8; ++i) {
        h = hash_mix(h, (uint64_t)cpu->d[i] << 32 | cpu->a[i]);
    }
    h = hash_mix(h, (uint64_t)cpu->pc << 32 | cpu->sr);
    h = hash_mix(h, (uint64_t)cpu->usp << 32 | cpu->ssp);
    h = hash_mix(h, cpu->cycles);
    h ^= h >> 33;
    h *= 0xFF51AFD7ED558CCDu;
    h ^= h >> 33;
    return (uint32_t)(h ^ (h >> 32));
}

/* ---------------------------------------------------------------------------------------------
 * Life cycle and execution
 */

bool v2_machine_create(v2_machine *m, uint32_t ram_size)
{
    v2_m68k_bus bus;

    memset(m, 0, sizeof *m);
    ram_size = (ram_size + 0xFFFFFu) & ~0xFFFFFu;
    if (ram_size == 0 || ram_size > V2_RAM_MAX) {
        ram_size = 2u * 1024u * 1024u;
    }
    m->ram_size = ram_size;
    m->ram = calloc(1, ram_size);
    m->gvram = calloc(V2_GVRAM_WORDS, sizeof *m->gvram);
    m->tvram = calloc(1, V2_TVRAM_SIZE);
    m->sprite = calloc(1, V2_SPRITE_SIZE);
    m->sram = calloc(1, V2_SRAM_SIZE);
    m->rom = calloc(1, V2_ROM_SIZE);
    m->cgrom = calloc(1, V2_CGROM_SIZE);
    m->io_log = calloc(1, sizeof *m->io_log);
    if (m->ram == NULL || m->gvram == NULL || m->tvram == NULL || m->sprite == NULL ||
        m->sram == NULL || m->rom == NULL || m->cgrom == NULL || m->io_log == NULL) {
        v2_machine_destroy(m);
        return false;
    }
    bus.context = m;
    bus.read8 = bus_read8;
    bus.read16 = bus_read16;
    bus.write8 = bus_write8;
    bus.write16 = bus_write16;
    bus.fetch = bus_fetch;
    bus.acknowledge = bus_acknowledge;
    bus.reset = bus_reset;
    if (!v2_m68k_init(&m->cpu, &bus)) {
        v2_machine_destroy(m);
        return false;
    }
    /* Native code reads and writes main memory directly, as bus_read8() and the others do. */
    m->cpu.fast_ram = m->ram;
    m->cpu.fast_read_size = m->ram_size;
    m->cpu.fast_write_size = m->ram_size;
    v2_machine_reset(m);
    return true;
}

void v2_machine_destroy(v2_machine *m)
{
    v2_m68k_free(&m->cpu);
    free(m->ram);
    free(m->gvram);
    free(m->tvram);
    free(m->sprite);
    free(m->sram);
    free(m->rom);
    free(m->cgrom);
    free(m->io_log);
    memset(m, 0, sizeof *m);
}

void v2_machine_set_line_hook(v2_machine *m, v2_machine_line_hook hook, void *context)
{
    m->line_hook = hook;
    m->line_hook_context = context;
}

void v2_machine_set_sound_hooks(v2_machine *m, const v2_machine_sound_hooks *hooks)
{
    if (hooks != NULL) {
        m->sound = *hooks;
    } else {
        memset(&m->sound, 0, sizeof m->sound);
    }
}

uint64_t v2_machine_sound_time(const v2_machine *m)
{
    /* The ADPCM voice has run at least this far; the CPU, which writes the OPM, too. */
    return m->devices_time < m->cpu.cycles ? m->devices_time : m->cpu.cycles;
}

void v2_machine_log_sound_summary(const v2_machine *m)
{
    const double rate = (double)V2_CPU_CLOCK_HZ / (double)m->adpcm.period;

    V2_LOGI(LOG_TAG,
            "sound: %llu OPM register writes; ADPCM: %llu playbacks, %llu samples decoded "
            "(%.1f s at the last rate, %.0f Hz), %llu bytes by DMA, %s at the end",
            (unsigned long long)m->opm.writes, (unsigned long long)m->adpcm.starts,
            (unsigned long long)m->adpcm.samples, (double)m->adpcm.samples / rate, rate,
            (unsigned long long)m->dmac.bytes[3], m->adpcm.playing ? "playing" : "stopped");
}

void v2_machine_reset(v2_machine *m)
{
    /* 768x512 31 kHz timing, as after power-on. */
    static const uint16_t crtc_defaults[9] = {0x89, 0x0E, 0x1C,  0x7C, 0x237,
                                              0x05, 0x28, 0x228, 0x1B};

    memset(m->ram, 0, m->ram_size);
    memset(m->gvram, 0, V2_GVRAM_WORDS * sizeof *m->gvram);
    memset(m->tvram, 0, V2_TVRAM_SIZE);
    memset(m->sprite, 0, V2_SPRITE_SIZE);
    memset(m->palette, 0, sizeof m->palette);
    memset(m->crtc, 0, sizeof m->crtc);
    memcpy(m->crtc, crtc_defaults, sizeof crtc_defaults);
    m->crtc[20] = 0x0016;
    memset(m->vc, 0, sizeof m->vc);
    memset(&m->opm, 0, sizeof m->opm);
    memset(&m->dmac, 0, sizeof m->dmac);
    memset(m->sysport, 0, sizeof m->sysport);
    memset(m->ioc, 0, sizeof m->ioc);
    m->ppi_c = 0x0B; /* ADPCM outputs off, 15.6 kHz divider */
    m->ppi_control = 0;
    memset(&m->adpcm, 0, sizeof m->adpcm);
    m->adpcm.period = adpcm_period(m);
    m->adpcm.outputs = adpcm_outputs(m);
    m->adpcm.next_tick = m->cpu.cycles + m->adpcm.period;
    m->adpcm.request_phase = true;
    m->joystick[0] = 0xFF;
    m->joystick[1] = 0xFF;
    memset(&m->raster, 0, sizeof m->raster);
    raster_configure(m);
    m->raster.line = 0;
    m->raster.line_start = m->cpu.cycles;
    m->raster.vdisp = false;
    m->devices_time = m->cpu.cycles;
    m->mfp_residue = 0;
    v2_mfp_reset(&m->mfp, gpip_inputs(m, false));
    m->cpu.irq_level = 0;
}

static void end_of_line(v2_machine *m, uint64_t end)
{
    v2_raster *r = &m->raster;
    bool vdisp;

    advance_devices(m, end);
    if (m->line_hook != NULL) {
        m->line_hook(m->line_hook_context, m, r->line);
    }
    r->line_start = end;
    if (++r->line >= r->total_lines) {
        r->line = 0;
        ++r->frame;
    }
    vdisp = r->line >= (m->crtc[6] & 0x3FFu) && r->line < (m->crtc[7] & 0x3FFu);
    r->vdisp = vdisp;
    /* Horizontal retrace, then display: one H-SYNC pulse per line. */
    v2_mfp_set_gpip(&m->mfp, gpip_inputs(m, false));
    v2_mfp_set_gpip(&m->mfp, gpip_inputs(m, true));
    v2_machine_update_irq(m);
}

bool v2_machine_run_line(v2_machine *m)
{
    v2_raster *r = &m->raster;
    const uint32_t total = r->line_cycles_x256 + r->fraction;
    const uint64_t end = r->line_start + (total >> 8);

    while (!m->cpu.halted && m->cpu.cycles < end) {
        v2_m68k_run(&m->cpu, end - m->cpu.cycles);
        advance_devices(m, m->cpu.cycles < end ? m->cpu.cycles : end);
    }
    if (m->cpu.halted) {
        return false;
    }
    r->fraction = total & 0xFFu;
    end_of_line(m, end);
    return true;
}

bool v2_machine_run_frame(v2_machine *m)
{
    const uint64_t frame = m->raster.frame;

    while (m->raster.frame == frame) {
        if (!v2_machine_run_line(m)) {
            return false;
        }
    }
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * State
 */

enum { STATE_VERSION = 1, STATE_WORDS = 4096 };

/* Graphic VRAM (words in host order), little-endian in the blob. */
static void save_gvram(const v2_machine *m, v2_blob *b)
{
    uint8_t bytes[2 * STATE_WORDS];

    for (size_t at = 0; at < V2_GVRAM_WORDS; at += STATE_WORDS) {
        for (size_t i = 0; i < STATE_WORDS; ++i) {
            bytes[2 * i] = (uint8_t)m->gvram[at + i];
            bytes[2 * i + 1] = (uint8_t)(m->gvram[at + i] >> 8);
        }
        v2_blob_bytes(b, bytes, sizeof bytes);
    }
}

static void load_gvram(v2_machine *m, v2_blob_reader *r)
{
    uint8_t bytes[2 * STATE_WORDS];

    for (size_t at = 0; at < V2_GVRAM_WORDS; at += STATE_WORDS) {
        v2_blob_get_bytes(r, bytes, sizeof bytes);
        for (size_t i = 0; i < STATE_WORDS; ++i) {
            m->gvram[at + i] = (uint16_t)(bytes[2 * i] | bytes[2 * i + 1] << 8);
        }
    }
}

static void save_mfp(const v2_mfp *f, v2_blob *b)
{
    v2_blob_u8(b, f->gpip_in);
    v2_blob_u8(b, f->gpip_out);
    v2_blob_u8(b, f->aer);
    v2_blob_u8(b, f->ddr);
    v2_blob_u16(b, f->ier);
    v2_blob_u16(b, f->ipr);
    v2_blob_u16(b, f->isr);
    v2_blob_u16(b, f->imr);
    v2_blob_u8(b, f->vr);
    v2_blob_u8(b, f->scr);
    v2_blob_u8(b, f->ucr);
    v2_blob_u8(b, f->rsr);
    v2_blob_u8(b, f->tsr);
    v2_blob_u8(b, f->udr);
    for (unsigned i = 0; i < 4; ++i) {
        v2_blob_u8(b, f->timer[i].control);
        v2_blob_u8(b, f->timer[i].reload);
        v2_blob_u16(b, f->timer[i].counter);
        v2_blob_u32(b, f->timer[i].prescale);
    }
    for (unsigned i = 0; i < 16; ++i) {
        v2_blob_u64(b, f->interrupts[i]);
    }
}

static void load_mfp(v2_mfp *f, v2_blob_reader *r)
{
    f->gpip_in = v2_blob_get_u8(r);
    f->gpip_out = v2_blob_get_u8(r);
    f->aer = v2_blob_get_u8(r);
    f->ddr = v2_blob_get_u8(r);
    f->ier = v2_blob_get_u16(r);
    f->ipr = v2_blob_get_u16(r);
    f->isr = v2_blob_get_u16(r);
    f->imr = v2_blob_get_u16(r);
    f->vr = v2_blob_get_u8(r);
    f->scr = v2_blob_get_u8(r);
    f->ucr = v2_blob_get_u8(r);
    f->rsr = v2_blob_get_u8(r);
    f->tsr = v2_blob_get_u8(r);
    f->udr = v2_blob_get_u8(r);
    for (unsigned i = 0; i < 4; ++i) {
        f->timer[i].control = v2_blob_get_u8(r);
        f->timer[i].reload = v2_blob_get_u8(r);
        f->timer[i].counter = v2_blob_get_u16(r);
        f->timer[i].prescale = v2_blob_get_u32(r);
    }
    for (unsigned i = 0; i < 16; ++i) {
        f->interrupts[i] = v2_blob_get_u64(r);
    }
}

bool v2_machine_save_state(const v2_machine *m, v2_blob *b)
{
    const v2_m68k_cpu *c = &m->cpu;

    v2_blob_u16(b, STATE_VERSION);
    v2_blob_u32(b, m->ram_size);
    /* The CPU. */
    for (unsigned i = 0; i < 8; ++i) {
        v2_blob_u32(b, c->d[i]);
    }
    for (unsigned i = 0; i < 8; ++i) {
        v2_blob_u32(b, c->a[i]);
    }
    v2_blob_u32(b, c->pc);
    v2_blob_u16(b, c->sr);
    v2_blob_u32(b, c->usp);
    v2_blob_u32(b, c->ssp);
    v2_blob_bool(b, c->stopped);
    v2_blob_bool(b, c->halted);
    v2_blob_u32(b, c->irq_level);
    v2_blob_u64(b, c->cycles);
    v2_blob_u64(b, c->instructions);
    v2_blob_u64(b, c->native_instructions);
    v2_blob_u32(b, c->last_pc);
    v2_blob_u32(b, c->watch_done);
    /* The memories. */
    v2_blob_bytes(b, m->ram, m->ram_size);
    save_gvram(m, b);
    v2_blob_bytes(b, m->tvram, V2_TVRAM_SIZE);
    v2_blob_bytes(b, m->sprite, V2_SPRITE_SIZE);
    v2_blob_bytes(b, m->sram, V2_SRAM_SIZE);
    v2_blob_bytes(b, m->rom, V2_ROM_SIZE);
    v2_blob_bytes(b, m->palette, sizeof m->palette);
    /* The devices. */
    for (unsigned i = 0; i < 24; ++i) {
        v2_blob_u16(b, m->crtc[i]);
    }
    v2_blob_u8(b, m->crtc_operation);
    for (unsigned i = 0; i < 3; ++i) {
        v2_blob_u16(b, m->vc[i]);
    }
    save_mfp(&m->mfp, b);
    v2_blob_u8(b, m->opm.address);
    v2_blob_bytes(b, m->opm.reg, sizeof m->opm.reg);
    v2_blob_u8(b, m->opm.status);
    v2_blob_u32(b, m->opm.timer_a_left);
    v2_blob_u32(b, m->opm.timer_b_left);
    v2_blob_u64(b, m->opm.writes);
    v2_blob_bool(b, m->opm.csm_warned);
    v2_blob_bytes(b, m->dmac.reg, sizeof m->dmac.reg);
    for (unsigned i = 0; i < 4; ++i) {
        v2_blob_u64(b, m->dmac.busy_until[i]);
        v2_blob_bool(b, m->dmac.running[i]);
        v2_blob_u64(b, m->dmac.bytes[i]);
    }
    v2_blob_bool(b, m->dmac.size_warned);
    v2_blob_u8(b, m->adpcm.command);
    v2_blob_bool(b, m->adpcm.playing);
    v2_blob_u8(b, m->adpcm.data);
    v2_blob_bool(b, m->adpcm.high_nibble);
    v2_blob_u32(b, (uint32_t)m->adpcm.decoder.signal);
    v2_blob_u32(b, (uint32_t)m->adpcm.decoder.step);
    v2_blob_u32(b, m->adpcm.outputs);
    v2_blob_u32(b, m->adpcm.period);
    v2_blob_u64(b, m->adpcm.next_tick);
    v2_blob_bool(b, m->adpcm.request_phase);
    v2_blob_u64(b, m->adpcm.starts);
    v2_blob_u64(b, m->adpcm.samples);
    v2_blob_bool(b, m->adpcm.record_warned);
    v2_blob_u8(b, m->ppi_c);
    v2_blob_u8(b, m->ppi_control);
    v2_blob_bytes(b, m->sysport, sizeof m->sysport);
    v2_blob_bytes(b, m->ioc, sizeof m->ioc);
    v2_blob_bytes(b, m->joystick, sizeof m->joystick);
    /* The raster and the devices' time. */
    v2_blob_u32(b, m->raster.line);
    v2_blob_u64(b, m->raster.line_start);
    v2_blob_u32(b, m->raster.line_cycles_x256);
    v2_blob_u32(b, m->raster.fraction);
    v2_blob_u32(b, m->raster.total_lines);
    v2_blob_u64(b, m->raster.frame);
    v2_blob_bool(b, m->raster.vdisp);
    v2_blob_u32(b, m->mfp_residue);
    v2_blob_u64(b, m->devices_time);
    return !b->failed;
}

bool v2_machine_load_state(v2_machine *m, v2_blob_reader *r)
{
    v2_m68k_cpu *c = &m->cpu;

    if (v2_blob_get_u16(r) != STATE_VERSION || v2_blob_get_u32(r) != m->ram_size) {
        return false;
    }
    for (unsigned i = 0; i < 8; ++i) {
        c->d[i] = v2_blob_get_u32(r);
    }
    for (unsigned i = 0; i < 8; ++i) {
        c->a[i] = v2_blob_get_u32(r);
    }
    c->pc = v2_blob_get_u32(r);
    c->sr = v2_blob_get_u16(r);
    c->usp = v2_blob_get_u32(r);
    c->ssp = v2_blob_get_u32(r);
    c->stopped = v2_blob_get_bool(r);
    c->halted = v2_blob_get_bool(r);
    c->irq_level = v2_blob_get_u32(r);
    c->cycles = v2_blob_get_u64(r);
    c->instructions = v2_blob_get_u64(r);
    c->native_instructions = v2_blob_get_u64(r);
    c->last_pc = v2_blob_get_u32(r);
    c->watch_done = v2_blob_get_u32(r);
    c->yield = false;
    c->run_end = c->cycles;
    c->stop_cycle = c->cycles;
    v2_blob_get_bytes(r, m->ram, m->ram_size);
    load_gvram(m, r);
    v2_blob_get_bytes(r, m->tvram, V2_TVRAM_SIZE);
    v2_blob_get_bytes(r, m->sprite, V2_SPRITE_SIZE);
    v2_blob_get_bytes(r, m->sram, V2_SRAM_SIZE);
    v2_blob_get_bytes(r, m->rom, V2_ROM_SIZE);
    v2_blob_get_bytes(r, m->palette, sizeof m->palette);
    for (unsigned i = 0; i < 24; ++i) {
        m->crtc[i] = v2_blob_get_u16(r);
    }
    m->crtc_operation = v2_blob_get_u8(r);
    for (unsigned i = 0; i < 3; ++i) {
        m->vc[i] = v2_blob_get_u16(r);
    }
    load_mfp(&m->mfp, r);
    m->opm.address = v2_blob_get_u8(r);
    v2_blob_get_bytes(r, m->opm.reg, sizeof m->opm.reg);
    m->opm.status = v2_blob_get_u8(r);
    m->opm.timer_a_left = v2_blob_get_u32(r);
    m->opm.timer_b_left = v2_blob_get_u32(r);
    m->opm.writes = v2_blob_get_u64(r);
    m->opm.csm_warned = v2_blob_get_bool(r);
    v2_blob_get_bytes(r, m->dmac.reg, sizeof m->dmac.reg);
    for (unsigned i = 0; i < 4; ++i) {
        m->dmac.busy_until[i] = v2_blob_get_u64(r);
        m->dmac.running[i] = v2_blob_get_bool(r);
        m->dmac.bytes[i] = v2_blob_get_u64(r);
    }
    m->dmac.size_warned = v2_blob_get_bool(r);
    m->adpcm.command = v2_blob_get_u8(r);
    m->adpcm.playing = v2_blob_get_bool(r);
    m->adpcm.data = v2_blob_get_u8(r);
    m->adpcm.high_nibble = v2_blob_get_bool(r);
    m->adpcm.decoder.signal = (int)(int32_t)v2_blob_get_u32(r);
    m->adpcm.decoder.step = (int)(int32_t)v2_blob_get_u32(r);
    m->adpcm.outputs = v2_blob_get_u32(r);
    m->adpcm.period = v2_blob_get_u32(r);
    m->adpcm.next_tick = v2_blob_get_u64(r);
    m->adpcm.request_phase = v2_blob_get_bool(r);
    m->adpcm.starts = v2_blob_get_u64(r);
    m->adpcm.samples = v2_blob_get_u64(r);
    m->adpcm.record_warned = v2_blob_get_bool(r);
    m->ppi_c = v2_blob_get_u8(r);
    m->ppi_control = v2_blob_get_u8(r);
    v2_blob_get_bytes(r, m->sysport, sizeof m->sysport);
    v2_blob_get_bytes(r, m->ioc, sizeof m->ioc);
    v2_blob_get_bytes(r, m->joystick, sizeof m->joystick);
    m->raster.line = v2_blob_get_u32(r);
    m->raster.line_start = v2_blob_get_u64(r);
    m->raster.line_cycles_x256 = v2_blob_get_u32(r);
    m->raster.fraction = v2_blob_get_u32(r);
    m->raster.total_lines = v2_blob_get_u32(r);
    m->raster.frame = v2_blob_get_u64(r);
    m->raster.vdisp = v2_blob_get_bool(r);
    m->mfp_residue = v2_blob_get_u32(r);
    m->devices_time = v2_blob_get_u64(r);
    m->peeking = false;
    return v2_blob_done(r) && m->raster.total_lines != 0 &&
           m->adpcm.decoder.step >= 0 && m->adpcm.decoder.step < V2_MSM6258_STEPS;
}
