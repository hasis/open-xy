#include "core.h"
#include "dsp.hpp"
#include "scale.hpp"

namespace oracle {
namespace {
using namespace opxy_dsp;
const i32 smooth_rate = 63000000;   // ~3% per control update
// Per-voice output ceiling: eight voices at typical levels stay under half scale. The declared outputPeakQ31 is this value.
const i32 voice_level = 0x0a000000;
}

static inline void start(Voice& voice, Shared&, opxy::u32) { voice.env = one; }
static inline void initialize(Voice& voice, Shared&, opxy::u32) {
    voice.phase = voice.phase2 = 0;
    voice.stage[0] = voice.stage[1] = voice.stage[2] = voice.stage[3] = 0;
    voice.env = voice.cutoff = voice.reso = 0;
}
static inline void destroy(Voice&, Shared&, opxy::u32) {}

// Two-oscillator poly in the manner of a five-voice classic: oscillator A is a saw, B a pulse tuned from a fine
// detune to an octave either way; Poly-Mod sends the decaying envelope to B's pitch and to the filter (bells and
// sweeps), Sync restarts B with every cycle of A, and a four-pole (24 dB) ladder lowpass follows.
// Controls: 0 cutoff, 1 reso, 2 B tune, 3 poly-mod, 4 decay, 5 sync (past halfway), 6 scale, 7 key.
static inline void render(Voice& v, Shared&, opxy::u32, opxy::Output output,
                   opxy::Parameters p, opxy::Pitch pitch) {
    const opxy::u32 snap = opxy_scale::snap(pitch[0], p[6], p[7]);
    const i32 decay = decay_rate(p[4]);
    const i32 polymod = nonnegative(p[3]);
    const bool sync = p[5] > 0x40000000;
    // B tuning: 2^(8 d^3) for d = knob - 0.5, in Q31 octaves (+-one is an octave).
    const i32 d = nonnegative(p[2]) - 0x40000000;
    const i32 tune = clamp32(static_cast<i64>(multiply(multiply(d, d), d)) * 8);
    for (unsigned base = 0; base < opxy::block_frames; base += control_period) {
        v.cutoff += multiply(nonnegative(p[0]) - v.cutoff, smooth_rate);
        v.reso += multiply(nonnegative(p[1]) - v.reso, smooth_rate);
        v.env -= multiply(v.env, decay);
        const i32 swing = multiply(v.env, polymod);
        // B's ratio over A is 2^(tune + swing); a quarter of it in Q31 is 0.125 * 2^(tune + swing + 1 + 1)... kept in Q26 octaves.
        const u32 steps = static_cast<u32>((static_cast<i64>(tune) + one + swing) >> 5);   // octaves + 1, Q26 (0..3)
        const i32 quarter = clamp32(pow2_scale(0x10000000, steps));                       // ratio / 4
        const u32 octaves = static_cast<u32>(multiply(v.cutoff, 10 << 26)) + static_cast<u32>(multiply(swing, 5 << 26));
        const i32 g = ladder_g(octaves, snap == opxy_scale::unity_half ? pitch[base] : retuned(pitch[base], snap));
        const i32 makeup = multiply(one - v.cutoff, 0x60000000);
        for (unsigned i = base; i < base + control_period; ++i) {
            const u32 step = snap == opxy_scale::unity_half ? pitch[i] : retuned(pitch[i], snap);
            const u32 step2 = static_cast<u32>(multiply(static_cast<i32>(step >> 1), quarter)) << 3;
            const i32 x = shape(v.phase, step, half_turn, 0) / 4 + shape(v.phase2, step2, half_turn, one) / 4;
            const u32 before = v.phase;
            v.phase += step;
            v.phase2 = sync && v.phase < before ? 0 : v.phase2 + step2;   // hard sync restarts B when A wraps
            const i32 fed = multiply(multiply(v.stage[3], v.reso), one - g / 2);
            const i32 fed2 = sat_add(fed, fed);
            i32 in = saturate(sat_add(x, -sat_add(fed2, fed2)));
            for (unsigned s = 0; s < 4; ++s) {
                v.stage[s] = sat_add(v.stage[s], multiply(sat_add(in, -v.stage[s]), g));
                in = v.stage[s];
            }
            const i32 lift = multiply(in, makeup);
            output[i] = multiply(saturate(sat_add(in, sat_add(lift, lift))), voice_level + voice_level / 2);
        }
    }
}
}
