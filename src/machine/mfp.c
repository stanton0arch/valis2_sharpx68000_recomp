/*
 * MC68901 multi-function peripheral.
 */
#include "machine/mfp.h"

#include <string.h>

static const uint8_t k_gpip_channel[8] = {0, 1, 2, 3, 6, 7, 14, 15};
static const uint8_t k_timer_channel[4] = {V2_MFP_CH_TIMER_A, V2_MFP_CH_TIMER_B, V2_MFP_CH_TIMER_C,
                                           V2_MFP_CH_TIMER_D};
static const uint16_t k_prescaler[8] = {0, 4, 10, 16, 50, 64, 100, 200};

static unsigned period_of(const v2_mfp_timer *t)
{
    return t->reload != 0 ? t->reload : 256u;
}

static void request(v2_mfp *mfp, unsigned channel)
{
    const uint16_t bit = (uint16_t)(1u << channel);

    if (mfp->ier & bit) {
        mfp->ipr |= bit;
    }
}

void v2_mfp_reset(v2_mfp *mfp, uint8_t gpip_inputs)
{
    memset(mfp, 0, sizeof *mfp);
    mfp->gpip_in = gpip_inputs;
    mfp->tsr = 0x80; /* transmit buffer empty */
    for (unsigned i = 0; i < 4; ++i) {
        mfp->timer[i].counter = 256;
    }
}

static void timer_timeout(v2_mfp *mfp, unsigned index)
{
    request(mfp, k_timer_channel[index]);
}

/* Counts n events on a timer. */
static void timer_count(v2_mfp *mfp, unsigned index, uint32_t n)
{
    v2_mfp_timer *t = &mfp->timer[index];

    while (n > 0) {
        if (n >= t->counter) {
            n -= t->counter;
            t->counter = (uint16_t)period_of(t);
            timer_timeout(mfp, index);
        } else {
            t->counter = (uint16_t)(t->counter - n);
            n = 0;
        }
    }
}

void v2_mfp_set_gpip(v2_mfp *mfp, uint8_t inputs)
{
    const uint8_t changed = (uint8_t)(mfp->gpip_in ^ inputs);

    if (changed == 0) {
        return;
    }
    for (unsigned bit = 0; bit < 8; ++bit) {
        const uint8_t mask = (uint8_t)(1u << bit);
        bool rising;
        bool active;

        if ((changed & mask) == 0) {
            continue;
        }
        rising = (inputs & mask) != 0;
        active = rising == ((mfp->aer & mask) != 0);
        if (!active) {
            continue;
        }
        if ((mfp->ddr & mask) == 0) {
            request(mfp, k_gpip_channel[bit]);
        }
        /* Timer A counts its input, wired to V-DISP (GPIP4), in event count mode. */
        if (mask == V2_GPIP_VDISP && mfp->timer[0].control == 8) {
            timer_count(mfp, 0, 1);
        }
    }
    mfp->gpip_in = inputs;
}

void v2_mfp_advance(v2_mfp *mfp, uint32_t ticks)
{
    for (unsigned i = 0; i < 4; ++i) {
        v2_mfp_timer *t = &mfp->timer[i];
        const unsigned mode = t->control;
        unsigned divider;
        uint32_t total;

        if (mode == 0 || mode == 8) {
            continue; /* stopped, or counting events */
        }
        divider = k_prescaler[mode & 7u];
        total = t->prescale + ticks;
        t->prescale = total % divider;
        timer_count(mfp, i, total / divider);
    }
}

static int highest_bit(uint16_t value)
{
    for (int i = 15; i >= 0; --i) {
        if (value & (1u << i)) {
            return i;
        }
    }
    return -1;
}

static int pending_channel(const v2_mfp *mfp)
{
    const int pending = highest_bit((uint16_t)(mfp->ipr & mfp->imr));
    const int in_service = highest_bit(mfp->isr);

    if (pending < 0 || pending <= in_service) {
        return -1;
    }
    return pending;
}

bool v2_mfp_irq(const v2_mfp *mfp)
{
    return pending_channel(mfp) >= 0;
}

int v2_mfp_acknowledge(v2_mfp *mfp)
{
    const int channel = pending_channel(mfp);

    if (channel < 0) {
        return -1;
    }
    mfp->ipr &= (uint16_t)~(1u << channel);
    if (mfp->vr & 0x08) {
        mfp->isr |= (uint16_t)(1u << channel);
    }
    ++mfp->interrupts[channel];
    return (mfp->vr & 0xF0) | channel;
}

uint8_t v2_mfp_read(v2_mfp *mfp, unsigned reg)
{
    switch (reg) {
    case V2_MFP_GPIP:
        return (uint8_t)((mfp->gpip_in & ~mfp->ddr) | (mfp->gpip_out & mfp->ddr));
    case V2_MFP_AER:
        return mfp->aer;
    case V2_MFP_DDR:
        return mfp->ddr;
    case V2_MFP_IERA:
        return (uint8_t)(mfp->ier >> 8);
    case V2_MFP_IERB:
        return (uint8_t)mfp->ier;
    case V2_MFP_IPRA:
        return (uint8_t)(mfp->ipr >> 8);
    case V2_MFP_IPRB:
        return (uint8_t)mfp->ipr;
    case V2_MFP_ISRA:
        return (uint8_t)(mfp->isr >> 8);
    case V2_MFP_ISRB:
        return (uint8_t)mfp->isr;
    case V2_MFP_IMRA:
        return (uint8_t)(mfp->imr >> 8);
    case V2_MFP_IMRB:
        return (uint8_t)mfp->imr;
    case V2_MFP_VR:
        return mfp->vr;
    case V2_MFP_TACR:
        return mfp->timer[0].control;
    case V2_MFP_TBCR:
        return mfp->timer[1].control;
    case V2_MFP_TCDCR:
        return (uint8_t)(mfp->timer[2].control << 4 | mfp->timer[3].control);
    case V2_MFP_TADR:
    case V2_MFP_TBDR:
    case V2_MFP_TCDR:
    case V2_MFP_TDDR:
        return (uint8_t)mfp->timer[reg - V2_MFP_TADR].counter;
    case V2_MFP_SCR:
        return mfp->scr;
    case V2_MFP_UCR:
        return mfp->ucr;
    case V2_MFP_RSR:
        return mfp->rsr;
    case V2_MFP_TSR:
        return mfp->tsr;
    case V2_MFP_UDR:
        return mfp->udr;
    default:
        return 0xFF;
    }
}

static void set_half(uint16_t *reg, bool high, uint8_t value)
{
    if (high) {
        *reg = (uint16_t)((*reg & 0x00FFu) | (unsigned)value << 8);
    } else {
        *reg = (uint16_t)((*reg & 0xFF00u) | value);
    }
}

/* IPR and ISR bits are cleared by writing 0; writing 1 leaves them alone. */
static void clear_half(uint16_t *reg, bool high, uint8_t value)
{
    if (high) {
        *reg &= (uint16_t)((unsigned)value << 8 | 0x00FFu);
    } else {
        *reg &= (uint16_t)(0xFF00u | value);
    }
}

static void write_timer_control(v2_mfp_timer *t, uint8_t control)
{
    if (t->control == 0 && control != 0) {
        t->prescale = 0;
    }
    t->control = control;
}

void v2_mfp_write(v2_mfp *mfp, unsigned reg, uint8_t value)
{
    switch (reg) {
    case V2_MFP_GPIP:
        mfp->gpip_out = value;
        break;
    case V2_MFP_AER:
        mfp->aer = value;
        break;
    case V2_MFP_DDR:
        mfp->ddr = value;
        break;
    case V2_MFP_IERA:
    case V2_MFP_IERB:
        set_half(&mfp->ier, reg == V2_MFP_IERA, value);
        mfp->ipr &= mfp->ier; /* disabling a channel drops its pending request */
        break;
    case V2_MFP_IPRA:
    case V2_MFP_IPRB:
        clear_half(&mfp->ipr, reg == V2_MFP_IPRA, value);
        break;
    case V2_MFP_ISRA:
    case V2_MFP_ISRB:
        clear_half(&mfp->isr, reg == V2_MFP_ISRA, value);
        break;
    case V2_MFP_IMRA:
    case V2_MFP_IMRB:
        set_half(&mfp->imr, reg == V2_MFP_IMRA, value);
        break;
    case V2_MFP_VR:
        mfp->vr = value;
        if ((value & 0x08) == 0) {
            mfp->isr = 0;
        }
        break;
    case V2_MFP_TACR:
    case V2_MFP_TBCR:
        write_timer_control(&mfp->timer[reg - V2_MFP_TACR], (uint8_t)(value & 0x0F));
        break;
    case V2_MFP_TCDCR:
        write_timer_control(&mfp->timer[2], (uint8_t)((value >> 4) & 7));
        write_timer_control(&mfp->timer[3], (uint8_t)(value & 7));
        break;
    case V2_MFP_TADR:
    case V2_MFP_TBDR:
    case V2_MFP_TCDR:
    case V2_MFP_TDDR: {
        v2_mfp_timer *t = &mfp->timer[reg - V2_MFP_TADR];

        t->reload = value;
        if (t->control == 0) {
            t->counter = (uint16_t)period_of(t);
        }
        break;
    }
    case V2_MFP_SCR:
        mfp->scr = value;
        break;
    case V2_MFP_UCR:
        mfp->ucr = value;
        break;
    case V2_MFP_RSR:
        mfp->rsr = value;
        break;
    case V2_MFP_TSR:
        mfp->tsr = (uint8_t)((mfp->tsr & 0x80) | (value & 0x7F));
        break;
    case V2_MFP_UDR:
        mfp->udr = value;
        break;
    default:
        break;
    }
}
