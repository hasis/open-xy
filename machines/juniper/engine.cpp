#include "core.h"
#include "dsp.hpp"
#include "scale.hpp"

namespace juniper {
namespace {
using namespace opxy_dsp;
const i32 smooth_rate = 63000000;           // ~3% per control update
const u32 lfo_step = 68176 * control_period;  // ~0.7 Hz at 44.1 kHz, per control update
// Per-voice output ceiling: eight voices at typical levels stay under half scale. The declared outputPeakQ31 is this value.
const i32 voice_level = 0x0a000000;
}

static inline void start(Voice& voice, Shared&, opxy::u32) { voice.env = one; }
static inline void initialize(Voice& voice, Shared&, opxy::u32 owner) {
    voice.phase = voice.sub_phase = 0;
    voice.lfo = owner * 0x1c71c71cu;   // spread the voices' width sweeps
    voice.stage[0] = voice.stage[1] = voice.stage[2] = voice.stage[3] = 0;
    voice.env = voice.cutoff = voice.reso = 0;
}
static inline void destroy(Voice&, Shared&, opxy::u32) {}

// Polyphonic chorus-less string/pad voice in the manner of a DCO synth: a saw plus a swept-width pulse, a square
// sub-oscillator one octave down, a resonant four-pole (24 dB) ladder lowpass and a decay envelope on the cutoff.
// Controls: 0 cutoff, 1 reso, 2 env amount, 3 decay, 4 pwm depth, 5 sub level, 6 scale, 7 key.
static inline void render(Voice& v, Shared&, opxy::u32, opxy::Output output,
                   opxy::Parameters p, opxy::Pitch pitch) {
    const opxy::u32 snap = opxy_scale::snap(pitch[0], p[6], p[7]);
    const i32 decay = decay_rate(p[3]);
    const i32 amount = nonnegative(p[2]), pwm = nonnegative(p[4]), sub = nonnegative(p[5]);
    for (unsigned base = 0; base < opxy::block_frames; base += control_period) {
        v.cutoff += multiply(nonnegative(p[0]) - v.cutoff, smooth_rate);
        v.reso += multiply(nonnegative(p[1]) - v.reso, smooth_rate);
        v.env -= multiply(v.env, decay);
        v.lfo += lfo_step;
        const u32 width = half_turn + static_cast<u32>(multiply(multiply(triangle(v.lfo), pwm), 0x66666666));
        const u32 octaves = static_cast<u32>(multiply(v.cutoff, 10 << 26))
                          + static_cast<u32>(multiply(multiply(v.env, amount), 6 << 26));
        const i32 g = ladder_g(octaves, snap == opxy_scale::unity_half ? pitch[base] : retuned(pitch[base], snap));
        const i32 makeup = multiply(one - v.cutoff, 0x60000000);   // dark patches are much quieter otherwise
        for (unsigned i = base; i < base + control_period; ++i) {
            const u32 step = snap == opxy_scale::unity_half ? pitch[i] : retuned(pitch[i], snap);
            const i32 dco = shape(v.phase, step, width, 0x40000000) / 2;            // saw and pulse together
            const i32 square = v.sub_phase & half_turn ? -one : one;
            const i32 x = sat_add(dco, multiply(square, sub) / 4);
            v.phase += step;
            v.sub_phase += step >> 1;
            const i32 fed = multiply(multiply(v.stage[3], v.reso), one - g / 2);   // up to 4x: four poles self-oscillate there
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
