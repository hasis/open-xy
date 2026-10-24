#include "core.h"
#include "dsp.hpp"
#include "scale.hpp"

namespace mischief {
namespace {
using namespace opxy_dsp;
const i32 smooth_rate = 63000000;   // ~3% per control update
// Per-voice output ceiling: eight voices at typical levels stay under half scale. The declared outputPeakQ31 is this value.
const i32 voice_level = 0x0a000000;
}

static inline void start(Voice& voice, Shared&, opxy::u32) { voice.env = one; }
static inline void initialize(Voice& voice, Shared&, opxy::u32) {
    voice.phase = 0;
    voice.hp_low = voice.hp_band = voice.lp_low = voice.lp_band = 0;
    voice.env = voice.lp = voice.hp = voice.peak = 0;
}
static inline void destroy(Voice&, Shared&, opxy::u32) {}

// Screamer in the manner of a semi-modular: a saw/pulse oscillator through a highpass and then a lowpass, one shared
// resonant "peak" that is driven hard into a soft clip, and one envelope that opens both filters.
// Controls: 0 lowpass cutoff, 1 highpass cutoff, 2 peak, 3 env amount, 4 decay, 5 wave, 6 scale, 7 key.
static inline void render(Voice& v, Shared&, opxy::u32, opxy::Output output,
                   opxy::Parameters p, opxy::Pitch pitch) {
    const opxy::u32 snap = opxy_scale::snap(pitch[0], p[6], p[7]);
    const i32 decay = decay_rate(p[4]);
    const i32 amount = nonnegative(p[3]), wave = nonnegative(p[5]);
    for (unsigned base = 0; base < opxy::block_frames; base += control_period) {
        v.lp += multiply(nonnegative(p[0]) - v.lp, smooth_rate);
        v.hp += multiply(nonnegative(p[1]) - v.hp, smooth_rate);
        v.peak += multiply(nonnegative(p[2]) - v.peak, smooth_rate);
        v.env -= multiply(v.env, decay);
        const i32 swing = multiply(v.env, amount);
        const i32 f_lp = svf_f(static_cast<u32>(multiply(v.lp, 10 << 26)) + static_cast<u32>(multiply(swing, 6 << 26)),
                               snap == opxy_scale::unity_half ? pitch[base] : retuned(pitch[base], snap));
        const i32 f_hp = svf_f(static_cast<u32>(multiply(v.hp, 8 << 26)) + static_cast<u32>(multiply(swing, 3 << 26)), 0);
        const i32 damping = one - multiply(v.peak, 0x7c000000);   // half the damping: 1.0 .. 0.03
        const i32 makeup = multiply(one - v.lp, 0x60000000);
        for (unsigned i = base; i < base + control_period; ++i) {
            const u32 step = snap == opxy_scale::unity_half ? pitch[i] : retuned(pitch[i], snap);
            const i32 x = shape(v.phase, step, half_turn, wave) / 2;
            v.phase += step;
            // Highpass: one step per sample.
            v.hp_low = sat_add(v.hp_low, multiply(v.hp_band, f_hp));
            const i32 damped_hp = multiply(damping, saturate(v.hp_band));
            const i32 high = sat_add(sat_add(x, -v.hp_low), -sat_add(damped_hp, damped_hp));
            v.hp_band = sat_add(v.hp_band, multiply(high, f_hp));
            // Lowpass: two steps per sample, the resonance driven into the soft clip.
            for (unsigned k = 0; k < 2; ++k) {
                v.lp_low = sat_add(v.lp_low, multiply(v.lp_band, f_lp));
                const i32 damped = multiply(damping, saturate(v.lp_band));
                const i32 top = sat_add(sat_add(high, -v.lp_low), -sat_add(damped, damped));
                v.lp_band = sat_add(v.lp_band, multiply(top, f_lp));
            }
            const i32 lift = multiply(v.lp_low, makeup);
            output[i] = multiply(saturate(sat_add(v.lp_low, sat_add(lift, lift))), voice_level + voice_level / 2);
        }
    }
}
}
