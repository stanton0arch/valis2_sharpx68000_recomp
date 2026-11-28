/*
 * YM2151 (OPM) synthesis by the ymfm library, behind a C interface.
 */
#include "sound/opm_ymfm.h"

#include <new>

#include "ymfm_opm.h"

namespace
{

/*
 * The default interface does nothing with the timers, the interrupt line, the
 * busy flag or the CT outputs: all of them are the machine's business.
 */
class silent_interface : public ymfm::ymfm_interface
{
};

} // namespace

struct v2_ymfm_opm {
    silent_interface intf;
    ymfm::ym2151 chip;

    v2_ymfm_opm() : chip(intf)
    {
    }
};

extern "C" v2_ymfm_opm *v2_ymfm_opm_create(void)
{
    v2_ymfm_opm *o = new (std::nothrow) v2_ymfm_opm();

    if (o != nullptr) {
        o->chip.reset();
    }
    return o;
}

extern "C" void v2_ymfm_opm_destroy(v2_ymfm_opm *o)
{
    delete o;
}

extern "C" void v2_ymfm_opm_reset(v2_ymfm_opm *o)
{
    o->chip.reset();
}

extern "C" void v2_ymfm_opm_write(v2_ymfm_opm *o, uint8_t reg, uint8_t value)
{
    o->chip.write_address(reg);
    o->chip.write_data(value);
}

extern "C" void v2_ymfm_opm_generate(v2_ymfm_opm *o, int32_t *left_right, size_t count)
{
    ymfm::ym2151::output_data out;

    for (size_t i = 0; i < count; ++i) {
        o->chip.generate(&out, 1);
        left_right[2 * i] = out.data[0];
        left_right[2 * i + 1] = out.data[1];
    }
}

extern "C" uint32_t v2_ymfm_opm_sample_rate(const v2_ymfm_opm *o, uint32_t clock)
{
    return o->chip.sample_rate(clock);
}
