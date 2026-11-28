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
 * the MFP, the OPM timers and status, the DMAC channel 3 transfer time, the
 * raster timing, the joystick ports, and every register the video renderer
 * reads (CRTC display and scroll registers, video controller, sprite and BG
 * control). The other registers keep the values written to them. Every I/O
 * register access is counted, and the first access to anything not modelled
 * is logged.
 *
 * The picture itself is produced outside the machine: a line hook, called at
 * the end of every raster line, lets a renderer draw that line from the state
 * of the video memories and registers at that moment.
 */
#ifndef V2_MACHINE_MACHINE_H
#define V2_MACHINE_MACHINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "m68k/m68k_cpu.h"
#include "machine/mfp.h"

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
} v2_opm;

typedef struct v2_dmac {
    uint8_t reg[256];       /* four channels of $40 bytes; $FF is the general control register */
    uint64_t busy_until[4]; /* CPU cycle at which a running transfer completes */
    bool running[4];
} v2_dmac;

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
    uint8_t ppi_c;
    uint8_t ppi_control;
    uint8_t sysport[8];
    uint8_t adpcm_command;
    uint8_t ioc[4];
    uint8_t joystick[2]; /* active-low inputs of the two joystick ports */

    v2_raster raster;
    uint32_t mfp_residue;  /* CPU cycles not yet converted to 4 MHz ticks */
    uint64_t devices_time; /* CPU cycle the devices were last advanced to */

    v2_machine_line_hook line_hook;
    void *line_hook_context;

    v2_io_log *io_log;
};

/* Allocates the machine; ram_size is rounded up to a multiple of 1 MiB. */
bool v2_machine_create(v2_machine *m, uint32_t ram_size);
void v2_machine_destroy(v2_machine *m);

/* Clears the memories and registers and sets the power-on raster timing (the character ROM stays). */
void v2_machine_reset(v2_machine *m);

/* Installs the function called at the end of every raster line (NULL removes it). */
void v2_machine_set_line_hook(v2_machine *m, v2_machine_line_hook hook, void *context);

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

/* Bus accesses as the CPU makes them (I/O side effects included), for the system services. */
uint8_t v2_bus_read8(v2_machine *m, uint32_t address);
uint16_t v2_bus_read16(v2_machine *m, uint32_t address);
uint32_t v2_bus_read32(v2_machine *m, uint32_t address);
void v2_bus_write8(v2_machine *m, uint32_t address, uint8_t value);
void v2_bus_write16(v2_machine *m, uint32_t address, uint16_t value);
void v2_bus_write32(v2_machine *m, uint32_t address, uint32_t value);

/* Logs every I/O register the program accessed, with counts, then the unmapped accesses. */
void v2_machine_log_io_summary(const v2_machine *m);

#endif
