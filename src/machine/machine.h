/*
 * The X68000 as the game sees it: 68000 CPU, main RAM, video memories, I/O
 * registers and the raster timing that drives V-DISP, H-SYNC and the timers.
 *
 * Address map (24 bits):
 *   $000000-$BFFFFF  main RAM (the configured size; the rest is unmapped)
 *   $C00000-$DFFFFF  graphic VRAM: 512 KiB of words seen as 1 to 4 pages
 *   $E00000-$E7FFFF  text VRAM: 4 planes of 128 KiB
 *   $E80000-$E81FFF  CRTC (R00-R23, operation port $E80481)
 *   $E82000-$E83FFF  video controller (palettes, R0-R2)
 *   $E84000-$E85FFF  DMAC          $E88000-$E89FFF  MFP
 *   $E8A000-$E8BFFF  RTC           $E8E000-$E8FFFF  system port
 *   $E90000-$E91FFF  OPM           $E92000-$E93FFF  ADPCM
 *   $E94000-$E95FFF  FDC           $E98000-$E99FFF  SCC
 *   $E9A000-$E9BFFF  PPI           $E9C000-$E9DFFF  I/O controller
 *   $EB0000-$EBFFFF  sprites, BG and PCG
 *   $ED0000-$ED3FFF  SRAM          $F00000-$FBFFFF  character ROM (absent)
 *   $FE0000-$FFFFFF  IPL ROM area, holding the system service entry points
 *
 * What is modelled: memories (with the GVRAM page aliases and the TVRAM
 * simultaneous-plane writes), the character ROM image when one is provided,
 * the MFP, the OPM timers and status, the MSM6258 ADPCM voice fed byte by byte
 * by DMAC channel 3, the raster timing, the joystick ports, and every register
 * the video renderer reads (CRTC display and scroll registers, video
 * controller, sprite and BG control). The other registers keep the values
 * written to them. Every I/O register access is counted, and the first access
 * to anything not modelled is logged.
 *
 * The picture and the sound are produced outside the machine: a line hook,
 * called at the end of every raster line, lets a renderer draw that line from
 * the state of the video memories and registers at that moment; sound hooks
 * pass on every OPM register write and every ADPCM output sample with the CPU
 * cycle it happens at, for a synthesizer to turn into audio.
 *
 * ADPCM: the sample clock is 8 or 4 MHz (OPM register $1B bit 7, set for
 * 4 MHz) divided by 1024, 768 or 512 (PPI port C bits 2-3), 15.6 kHz at most;
 * port C bits 0 and 1 switch off the right and the left output. Every second
 * sample the voice asks DMAC channel 3 for a byte; the channel transfers it
 * from memory (normal, continued, array-chained or link-chained blocks) and
 * keeps its address and count registers up to date. The voice decodes its
 * last byte, low nibble first, while it is playing.
 */
#ifndef V2_MACHINE_MACHINE_H
#define V2_MACHINE_MACHINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "base/blob.h"
#include "m68k/m68k_cpu.h"
#include "machine/mfp.h"
#include "machine/msm6258.h"

/* Crystals of the video circuits: dot clocks of the 31 kHz and the 15 kHz modes. */
#define V2_CRTC_CLOCK_31K_HZ 69551990.0
#define V2_CRTC_CLOCK_15K_HZ 38863630.0

enum {
    V2_CPU_CLOCK_HZ = 10000000,
    V2_RAM_MAX = 12 * 1024 * 1024,
    V2_GVRAM_WORDS = 256 * 1024,
    V2_TVRAM_SIZE = 512 * 1024,
    V2_SPRITE_BASE = 0xEB0000,
    V2_SPRITE_SIZE = 64 * 1024,
    V2_SRAM_BASE = 0xED0000,
    V2_SRAM_SIZE = 16 * 1024,
    V2_CGROM_BASE = 0xF00000,
    V2_CGROM_SIZE = 0xC0000, /* $F00000-$FBFFFF */
    V2_ROM_BASE = 0xFE0000,
    V2_ROM_SIZE = 128 * 1024,
    V2_PALETTE_SIZE = 0x400
};

typedef struct v2_opm {
    uint8_t address;
    uint8_t reg[256];
    uint8_t status;        /* bit 0 timer A overflow, bit 1 timer B overflow */
    uint32_t timer_a_left; /* clock ticks to the next overflow while running */
    uint32_t timer_b_left;
    uint64_t writes;
    bool csm_warned;
} v2_opm;

typedef struct v2_dmac {
    uint8_t reg[256];       /* four channels of $40 bytes; $FF is the general control register */
    uint64_t busy_until[4]; /* channels 0-2: CPU cycle at which a running transfer completes */
    bool running[4];
    uint64_t bytes[4]; /* bytes transferred (channel 3) */
    bool size_warned;
} v2_dmac;

/* ADPCM outputs, from PPI port C bits 0-1 (a set bit switches an output off). */
enum { V2_ADPCM_LEFT = 1u << 0, V2_ADPCM_RIGHT = 1u << 1 };

/* MSM6258 ADPCM voice. */
typedef struct v2_adpcm {
    uint8_t command; /* last command written ($E92001): bit 0 stop, bit 1 play */
    bool playing;
    uint8_t data;     /* last byte received */
    bool high_nibble; /* the high nibble of data is decoded next */
    v2_msm6258 decoder;
    unsigned outputs;   /* V2_ADPCM_LEFT, V2_ADPCM_RIGHT */
    uint32_t period;    /* CPU cycles per sample */
    uint64_t next_tick; /* CPU cycle of the next sample */
    bool request_phase; /* the next sample asks the DMAC for a byte */
    uint64_t starts;    /* statistics */
    uint64_t samples;
    bool record_warned;
} v2_adpcm;

/* Sound sources for a synthesizer outside the machine; times are CPU cycles, in order per source.
 */
typedef struct v2_machine_sound_hooks {
    /* A write to an OPM register. */
    void (*opm_write)(void *context, uint64_t cycle, uint8_t reg, uint8_t value);
    /* The ADPCM output from cycle on: a 12-bit signal (0 when stopped) and its outputs. */
    void (*adpcm_output)(void *context, uint64_t cycle, int signal, unsigned outputs);
    void *context;
} v2_machine_sound_hooks;

typedef struct v2_raster {
    uint32_t line;             /* current raster line, 0 = start of vertical sync */
    uint64_t line_start;       /* CPU cycle at which the current line started */
    uint32_t line_cycles_x256; /* line length in CPU cycles, 8 fractional bits */
    uint32_t fraction;         /* fractional cycles carried between lines */
    uint32_t total_lines;
    uint64_t frame; /* frames completed */
    bool vdisp;
} v2_raster;

typedef struct v2_io_log v2_io_log;
typedef struct v2_machine v2_machine;

/* Called at the end of every raster line with the number of that line (0 = start of vertical sync). */
typedef void (*v2_machine_line_hook)(void *context, const v2_machine *m, uint32_t line);

struct v2_machine {
    v2_m68k_cpu cpu;

    uint8_t *ram;
    uint32_t ram_size;
    uint16_t *gvram; /* one word per pixel position, host order */
    uint8_t *tvram;  /* big-endian bytes, plane 0 first */
    uint8_t *sprite; /* $EB0000-$EBFFFF */
    uint8_t *sram;
    uint8_t *rom;
    uint8_t *cgrom;    /* character ROM image, $F00000-$FBFFFF (zero when absent) */
    bool cgrom_loaded; /* true once a font image was put in cgrom */
    uint8_t palette[V2_PALETTE_SIZE];

    uint16_t crtc[24];
    uint8_t crtc_operation;
    uint16_t vc[3];
    v2_mfp mfp;
    v2_opm opm;
    v2_dmac dmac;
    v2_adpcm adpcm;
    uint8_t ppi_c;
    uint8_t ppi_control;
    uint8_t sysport[8];
    uint8_t ioc[4];
    uint8_t joystick[2]; /* active-low inputs of the two joystick ports */

    v2_raster raster;
    uint32_t mfp_residue;  /* CPU cycles not yet converted to 4 MHz ticks */
    uint64_t devices_time; /* CPU cycle the devices were last advanced to */

    v2_machine_line_hook line_hook;
    void *line_hook_context;
    v2_machine_sound_hooks sound;

    v2_io_log *io_log;
    bool peeking; /* inside v2_machine_peek_register */
};

/*
 * The machine's state (the CPU's registers and time, the memories, the device
 * registers, the raster), written into a blob and read back over a machine of
 * the same memory size, which then goes on as the first one would have. The
 * hooks, the character ROM image and the I/O log are not part of it.
 */
bool v2_machine_save_state(const v2_machine *m, v2_blob *b);
bool v2_machine_load_state(v2_machine *m, v2_blob_reader *r);

/* Allocates the machine; ram_size is rounded up to a multiple of 1 MiB. */
bool v2_machine_create(v2_machine *m, uint32_t ram_size);
void v2_machine_destroy(v2_machine *m);

/* Clears the memories and registers and sets the power-on raster timing (the character ROM stays). */
void v2_machine_reset(v2_machine *m);

/* Installs the function called at the end of every raster line (NULL removes it). */
void v2_machine_set_line_hook(v2_machine *m, v2_machine_line_hook hook, void *context);

/* Installs the sound hooks (NULL removes them). */
void v2_machine_set_sound_hooks(v2_machine *m, const v2_machine_sound_hooks *hooks);

/*
 * CPU cycle up to which every sound event is known: OPM writes and ADPCM
 * samples up to this time have gone to the sound hooks.
 */
uint64_t v2_machine_sound_time(const v2_machine *m);

/* Logs the sound statistics (ADPCM playbacks, DMA bytes). */
void v2_machine_log_sound_summary(const v2_machine *m);

/*
 * Runs one raster line, or less when the CPU halts or a callback asks it to
 * yield. Returns true while the CPU is not halted.
 */
bool v2_machine_run_line(v2_machine *m);
/* Runs lines until a frame ends (the vertical sync of the next frame starts). */
bool v2_machine_run_frame(v2_machine *m);

/* Recomputes the CPU interrupt level from the devices. */
void v2_machine_update_irq(v2_machine *m);

/* Frames per second given by the CRTC settings. */
double v2_machine_frame_rate(const v2_machine *m);

/* Direct RAM access for the system services: NULL when [address, address + size) is not RAM. */
uint8_t *v2_machine_ram(v2_machine *m, uint32_t address, uint32_t size);

/*
 * Reads a byte without any side effect, for diagnosis: main memory, graphic
 * VRAM ($C00000-$C7FFFF: the physical words, one per pixel position, as in the
 * 65536-colour mode), text VRAM (planes as stored), the palettes, the sprite and
 * BG area. False for any other address.
 */
bool v2_machine_peek(const v2_machine *m, uint32_t address, uint8_t *value);

/*
 * True when a CPU access to an address outside main memory behaves as plain
 * memory in the current state: a read has no side effect, and writing back
 * the word read before a write undoes it. That is graphic VRAM (the pages of
 * the current colour mode), text VRAM (for writes: without simultaneous
 * planes or bit mask, CRTC R21 bits 8-9), the palettes, the sprite attributes
 * and the BG/PCG area, and for reads the IPL ROM area. Registers never are.
 */
bool v2_machine_is_memory(const v2_machine *m, uint32_t address, bool write);

/*
 * What a CPU read of size bytes (1 or 2, a word at an even address) at an
 * address outside main memory would give now, with none of the read's side
 * effects: the I/O statistics do not count it and the MFP's inputs are not
 * updated. Reads of the registers have no other effect in this machine.
 */
uint16_t v2_machine_peek_register(v2_machine *m, uint32_t address, unsigned size);

/* How a register behaves when written, for the comparisons of rewritten routines. */
enum {
    V2_REGISTER_OTHER,   /* a read does not give back what was written */
    V2_REGISTER_STORED,  /* a read gives back what was written last */
    V2_REGISTER_MAPPING, /* it changes how video memory accesses behave (CRTC R20, R21, R23) */
    V2_REGISTER_SEPARATE /* a read reaches another register than a write (OPM, ADPCM status) */
};
unsigned v2_machine_register_kind(const v2_machine *m, uint32_t address);

/*
 * Where a write to text VRAM lands, given CRTC R21 and R23: the planes it
 * reaches (byte offsets of the words from the start of text VRAM; offset is
 * that of the address written) and the bits of each word it changes (lanes:
 * $FF00 or $00FF for a byte, $FFFF for a word). Returns how many planes.
 */
unsigned v2_machine_text_targets(uint32_t offset, uint16_t r21, uint16_t r23, uint16_t lanes,
                                 uint32_t planes[4], uint16_t *bits);

/* Bus accesses as the CPU makes them (I/O side effects included), for the system services. */
uint8_t v2_bus_read8(v2_machine *m, uint32_t address);
uint16_t v2_bus_read16(v2_machine *m, uint32_t address);
uint32_t v2_bus_read32(v2_machine *m, uint32_t address);
void v2_bus_write8(v2_machine *m, uint32_t address, uint8_t value);
void v2_bus_write16(v2_machine *m, uint32_t address, uint16_t value);
void v2_bus_write32(v2_machine *m, uint32_t address, uint32_t value);

/* Logs every I/O register the program accessed, with counts, then the unmapped accesses. */
void v2_machine_log_io_summary(const v2_machine *m);

/*
 * Hash of the state that tells two runs apart: main memory, CPU registers and
 * cycle count (a fast 64-bit multiply-and-rotate hash folded to 32 bits, not a
 * checksum of any standard). Two runs with the same hash at the same frame
 * have, in practice, followed the same course.
 */
uint32_t v2_machine_state_hash(const v2_machine *m);

#endif
