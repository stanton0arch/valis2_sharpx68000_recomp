/*
 * MC68901 multi-function peripheral (MFP), as wired in the X68000.
 *
 * Registers sit on the odd addresses $E88001-$E8802F (register n at offset
 * 2n + 1). Sixteen interrupt channels, highest priority first:
 *
 *   15 GPIP7 H-SYNC      11 receive error     7 GPIP5 (unused)   3 GPIP3 OPM IRQ
 *   14 GPIP6 CRTC raster 10 transmit empty    6 GPIP4 V-DISP     2 GPIP2 power switch
 *   13 timer A           9 transmit error     5 timer C          1 GPIP1 external power
 *   12 receive full      8 timer B            4 timer D          0 GPIP0 RTC alarm
 *
 * The vector is the upper nibble of VR combined with the channel number. In
 * software end-of-interrupt mode (VR bit 3) an acknowledged channel stays in
 * service until the program clears its ISR bit. The timers count a 4 MHz clock
 * through their prescaler (delay mode); timer A can count the edges of its
 * input instead (event count mode), which the X68000 connects to V-DISP.
 * The USART is not emulated: the keyboard is handled at the IOCS level.
 */
#ifndef V2_MACHINE_MFP_H
#define V2_MACHINE_MFP_H

#include <stdbool.h>
#include <stdint.h>

enum {
    V2_MFP_GPIP = 0,
    V2_MFP_AER,
    V2_MFP_DDR,
    V2_MFP_IERA,
    V2_MFP_IERB,
    V2_MFP_IPRA,
    V2_MFP_IPRB,
    V2_MFP_ISRA,
    V2_MFP_ISRB,
    V2_MFP_IMRA,
    V2_MFP_IMRB,
    V2_MFP_VR,
    V2_MFP_TACR,
    V2_MFP_TBCR,
    V2_MFP_TCDCR,
    V2_MFP_TADR,
    V2_MFP_TBDR,
    V2_MFP_TCDR,
    V2_MFP_TDDR,
    V2_MFP_SCR,
    V2_MFP_UCR,
    V2_MFP_RSR,
    V2_MFP_TSR,
    V2_MFP_UDR,
    V2_MFP_REGISTER_COUNT
};

/* Interrupt channels. */
enum {
    V2_MFP_CH_GPIP0 = 0,
    V2_MFP_CH_GPIP3 = 3,
    V2_MFP_CH_TIMER_D = 4,
    V2_MFP_CH_TIMER_C = 5,
    V2_MFP_CH_GPIP4 = 6,
    V2_MFP_CH_TIMER_B = 8,
    V2_MFP_CH_TIMER_A = 13,
    V2_MFP_CH_GPIP6 = 14,
    V2_MFP_CH_GPIP7 = 15
};

/* GPIP input bits. */
enum {
    V2_GPIP_ALARM = 0x01,
    V2_GPIP_EXPON = 0x02,
    V2_GPIP_POWSW = 0x04,
    V2_GPIP_FMIRQ = 0x08,
    V2_GPIP_VDISP = 0x10,
    V2_GPIP_UNUSED = 0x20,
    V2_GPIP_CIRQ = 0x40,
    V2_GPIP_HSYNC = 0x80
};

enum { V2_MFP_CLOCK_HZ = 4000000 };

typedef struct v2_mfp_timer {
    uint8_t control; /* 0 stopped, 1-7 delay prescaler, 8 event count, 9-15 pulse width */
    uint8_t reload;  /* data register value; 0 counts 256 */
    uint16_t counter;
    uint32_t prescale; /* clock ticks accumulated toward the next count */
} v2_mfp_timer;

typedef struct v2_mfp {
    uint8_t gpip_in; /* input levels */
    uint8_t gpip_out;
    uint8_t aer;
    uint8_t ddr;
    uint16_t ier; /* bit n = channel n */
    uint16_t ipr;
    uint16_t isr;
    uint16_t imr;
    uint8_t vr;
    uint8_t scr, ucr, rsr, tsr, udr;
    v2_mfp_timer timer[4];   /* A, B, C, D */
    uint64_t interrupts[16]; /* acknowledged interrupts per channel (statistics) */
} v2_mfp;

void v2_mfp_reset(v2_mfp *mfp, uint8_t gpip_inputs);

uint8_t v2_mfp_read(v2_mfp *mfp, unsigned reg);
void v2_mfp_write(v2_mfp *mfp, unsigned reg, uint8_t value);

/* Changes the GPIP input levels; enabled channels go pending on their active edge. */
void v2_mfp_set_gpip(v2_mfp *mfp, uint8_t inputs);

/* Advances the timers by this many 4 MHz clock ticks. */
void v2_mfp_advance(v2_mfp *mfp, uint32_t ticks);

/* True when an interrupt request is presented to the CPU (level 6 on the X68000). */
bool v2_mfp_irq(const v2_mfp *mfp);
/* Interrupt acknowledge: returns the vector, or -1 when nothing is pending. */
int v2_mfp_acknowledge(v2_mfp *mfp);

#endif
