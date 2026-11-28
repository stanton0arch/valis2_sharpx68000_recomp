/*
 * YM2151 (OPM) synthesis by the ymfm library, behind a C interface.
 *
 * Only the sound generation is used: the timers, their interrupt and the busy
 * flag are modelled by the machine, which sees every register write first.
 * The chip produces one stereo sample every 64 clock ticks: 62500 per second
 * at the X68000's 4 MHz.
 */
#ifndef V2_SOUND_OPM_YMFM_H
#define V2_SOUND_OPM_YMFM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct v2_ymfm_opm v2_ymfm_opm;

/* A chip in its reset state; NULL when out of memory. */
v2_ymfm_opm *v2_ymfm_opm_create(void);
void v2_ymfm_opm_destroy(v2_ymfm_opm *o);
void v2_ymfm_opm_reset(v2_ymfm_opm *o);

/* Writes a register (address, then data, as the CPU does). */
void v2_ymfm_opm_write(v2_ymfm_opm *o, uint8_t reg, uint8_t value);

/*
 * Generates count stereo samples (left, right interleaved), each the output
 * of the YM3012 DAC as a value of about 16 bits.
 */
void v2_ymfm_opm_generate(v2_ymfm_opm *o, int32_t *left_right, size_t count);

/* Output samples per second for a clock in Hz. */
uint32_t v2_ymfm_opm_sample_rate(const v2_ymfm_opm *o, uint32_t clock);

#ifdef __cplusplus
}
#endif

#endif
