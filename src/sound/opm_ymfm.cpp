/*
 * YM2151 (OPM) synthesis by the ymfm library, behind a C interface.
 */
#include "sound/opm_ymfm.h"

#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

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

/*
 * What ymfm's own state of the chip leaves out, reached through classes of
 * their own (never made), as members of the classes they derive from:
 *  - the engine's channel masks: ymfm rebuilds the channels' caches at the
 *    next sample instead, which also restarts its sweep of the channels gone
 *    quiet (a channel then clocked a while longer or shorter);
 *  - the LFO's noise waveform, a table the chip fills as it plays (one entry
 *    ahead of the LFO at each step), which a chip just made has empty.
 * Without them the sound of a chip taken up again would differ for a moment.
 */
using engine = ymfm::ym2151::fm_engine;
using registers = ymfm::opm_registers;

struct chip_access : ymfm::ym2151 {
    static engine &fm(ymfm::ym2151 &chip)
    {
        return chip.*(&chip_access::m_fm);
    }
};

struct engine_access : engine {
    static uint32_t &active(engine &e)
    {
        return e.*(&engine_access::m_active_channels);
    }
    static uint32_t &modified(engine &e)
    {
        return e.*(&engine_access::m_modified_channels);
    }
    static uint32_t &prepare_count(engine &e)
    {
        return e.*(&engine_access::m_prepare_count);
    }
};

struct registers_access : registers {
    static constexpr size_t noise_entries = sizeof m_lfo_waveform[3] / sizeof m_lfo_waveform[3][0];

    /* The noise waveform: noise_entries entries. */
    static int16_t *noise_waveform(registers &r)
    {
        return (r.*(&registers_access::m_lfo_waveform))[3];
    }
};

enum {
    OPM_CHANNELS = 8,
    NOISE_ENTRIES = 256,
    EXTRA_BYTES = 12 + 2 * NOISE_ENTRIES /* the masks, the noise waveform */
};

static_assert(registers_access::noise_entries == NOISE_ENTRIES, "the LFO's noise waveform");

void put32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = static_cast<uint8_t>(value >> (8 * i));
    }
}

uint32_t get32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 |
           static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24;
}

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

/*
 * ymfm's state of the chip, then the engine's channel masks and the LFO's
 * noise waveform. (A state is a few kilobytes: its vectors are not expected
 * to run out of memory. Saving leaves the chip as it was: ymfm's own saving
 * makes its caches be rebuilt at the next sample, so the masks are put back.)
 */
extern "C" uint8_t *v2_ymfm_opm_save(v2_ymfm_opm *o, size_t *size)
{
    engine &fm = chip_access::fm(o->chip);
    const uint32_t active = engine_access::active(fm);
    const uint32_t modified = engine_access::modified(fm);
    const uint32_t prepare_count = engine_access::prepare_count(fm);
    const int16_t *noise = registers_access::noise_waveform(fm.regs());
    std::vector<uint8_t> buffer;
    ymfm::ymfm_saved_state state(buffer, true);
    uint8_t *bytes;
    uint8_t *extra;

    o->chip.save_restore(state);
    engine_access::modified(fm) = modified;
    bytes = static_cast<uint8_t *>(std::malloc(buffer.size() + EXTRA_BYTES));
    if (bytes == nullptr) {
        return nullptr;
    }
    std::memcpy(bytes, buffer.data(), buffer.size());
    extra = bytes + buffer.size();
    put32(extra, active);
    put32(extra + 4, modified);
    put32(extra + 8, prepare_count);
    for (uint32_t i = 0; i < NOISE_ENTRIES; ++i) {
        const uint16_t entry = static_cast<uint16_t>(noise[i]);

        extra[12 + 2 * i] = static_cast<uint8_t>(entry);
        extra[12 + 2 * i + 1] = static_cast<uint8_t>(entry >> 8);
    }
    *size = buffer.size() + EXTRA_BYTES;
    return bytes;
}

extern "C" bool v2_ymfm_opm_restore(v2_ymfm_opm *o, const uint8_t *data, size_t size)
{
    engine &fm = chip_access::fm(o->chip);
    int16_t *noise = registers_access::noise_waveform(fm.regs());
    std::vector<uint8_t> check;
    const uint8_t *extra;

    /* The size of a state of this chip, to tell a state of another. */
    {
        ymfm::ymfm_saved_state probe(check, true);

        o->chip.save_restore(probe);
    }
    if (size < EXTRA_BYTES || check.size() != size - EXTRA_BYTES) {
        return false;
    }
    extra = data + size - EXTRA_BYTES;
    std::vector<uint8_t> buffer(data, extra);
    ymfm::ymfm_saved_state state(buffer, false);

    o->chip.save_restore(state);
    for (uint32_t i = 0; i < NOISE_ENTRIES; ++i) {
        noise[i] = static_cast<int16_t>(extra[12 + 2 * i] | extra[12 + 2 * i + 1] << 8);
    }
    /* The channels' caches made from the registers, then the masks as they were. */
    for (uint32_t ch = 0; ch < OPM_CHANNELS; ++ch) {
        fm.debug_channel(ch)->prepare();
    }
    engine_access::active(fm) = get32(extra);
    engine_access::modified(fm) = get32(extra + 4);
    engine_access::prepare_count(fm) = get32(extra + 8);
    return true;
}
