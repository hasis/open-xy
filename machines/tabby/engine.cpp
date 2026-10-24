#include "core.h"
#include "dsp.hpp"
#include "scale.hpp"

namespace tabby {
namespace {
using namespace opxy_dsp;
const i32 smooth_rate = 63000000;  // ~3% per control update: removes encoder zipper
const i32 fade = 24000000;         // gain step per sample when a newer note takes over
}

static inline void start(Voice& voice, Shared& shared, opxy::u32 owner) { voice.env = one; shared.newest = owner; }
static inline void initialize(Voice& voice, Shared&, opxy::u32) {
    voice.phase = 0;
    voice.stage[0] = voice.stage[1] = voice.stage[2] = 0;
    voice.env = voice.cutoff = voice.reso = voice.gain = 0;
}
static inline void destroy(Voice&, Shared&, opxy::u32) {}

// Acid bass: one saw/square oscillator into a resonant three-pole (18 dB) ladder lowpass, a fast attack and an
// exponential decay on the cutoff, and Accent to push the envelope harder. Monophonic: only the newest note sounds
// (slides are the firmware's portamento). Controls: 0 cutoff, 1 reso, 2 env mod, 3 decay, 4 wave, 5 accent,
// 6 scale, 7 key.
static inline void render(Voice& v, Shared& shared, opxy::u32 owner, opxy::Output output,
                   opxy::Parameters p, opxy::Pitch pitch) {
    if (shared.newest != owner && v.gain == 0) {   // faded out behind a newer note: nothing left to play
        for (unsigned i = 0; i < opxy::block_frames; ++i) output[i] = 0;
        return;
    }
    const opxy::u32 snap = opxy_scale::snap(pitch[0], p[6], p[7]);
    const i32 decay = decay_rate(p[3]);
    const i32 amount = sat_add(nonnegative(p[2]), multiply(nonnegative(p[5]), 0x40000000));
    const i32 wave = nonnegative(p[4]);
    for (unsigned base = 0; base < opxy::block_frames; base += control_period) {
        v.cutoff += multiply(nonnegative(p[0]) - v.cutoff, smooth_rate);
        v.reso += multiply(nonnegative(p[1]) - v.reso, smooth_rate);
        v.env -= multiply(v.env, decay);
        const u32 octaves = static_cast<u32>(multiply(v.cutoff, 9 << 26))
                          + static_cast<u32>(multiply(multiply(v.env, amount), 5 << 26));
        const i32 g = ladder_g(octaves, snap == opxy_scale::unity_half ? pitch[base] : retuned(pitch[base], snap));
        const i32 target = shared.newest == owner ? one : 0;
        for (unsigned i = base; i < base + control_period; ++i) {
            const u32 step = snap == opxy_scale::unity_half ? pitch[i] : retuned(pitch[i], snap);
            const i32 osc = shape(v.phase, step, half_turn, wave) / 2;
            v.phase += step;
            v.gain = v.gain < target ? (target - v.gain < fade ? target : v.gain + fade)
                                     : (v.gain - target < fade ? target : v.gain - fade);
            // Resonance: feedback of up to 7x (three poles self-oscillate at 8x), eased at high cutoff.
            const i32 fed = multiply(multiply(v.stage[2], v.reso), one - g / 2);
            const i32 fed2 = sat_add(fed, fed), fed4 = sat_add(fed2, fed2);
            i32 in = saturate(sat_add(osc, -sat_add(sat_add(fed4, fed2), fed)));
            for (unsigned s = 0; s < 3; ++s) {
                v.stage[s] = sat_add(v.stage[s], multiply(sat_add(in, -v.stage[s]), g));
                in = v.stage[s];
            }
            output[i] = multiply(multiply(saturate(in), 0x60000000), v.gain);   // at most half scale
        }
    }
}
}
