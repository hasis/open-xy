#include "core.h"
#include "dsp.hpp"
#include "chord.hpp"

namespace chorda {
namespace {
using namespace opxy_dsp;
const i32 smooth_rate = 63000000;             // ~3% per control update
// Per-voice output ceiling: a chord of up to four saws, eight voices of it, stays below full scale.
const i32 voice_level = 0x2d000000;
const u32 strum_max = 2500;                   // samples between tones at full Strum (57 ms)
const i32 ramp_rate = 0x01000000;             // a tone fades in over 128 samples
}

static inline void start(Voice& voice, Shared&, opxy::u32) {
    voice.env = one;
    voice.age = 0;
    for (unsigned j = 0; j < 4; ++j) voice.phase[j] = j * 0x2f1c9d35u;   // keep the saws from lining up
}
static inline void initialize(Voice& voice, Shared&, opxy::u32) {
    for (unsigned j = 0; j < 4; ++j) voice.phase[j] = voice.stage[j] = 0;
    voice.env = voice.cutoff = 0;
    voice.age = 0;
}
static inline void destroy(Voice&, Shared&, opxy::u32) {}

// One key plays a chord in the chosen scale and key: the pitch snaps to a scale degree and the chord is stacked
// on it. The tones are saws into a shared resonant 24 dB ladder with a decaying cutoff envelope.
// Controls: 0 chord, 1 voicing, 2 strum, 3 cutoff, 4 scale, 5 key, 6 decay, 7 detune.
static inline void render(Voice& v, Shared&, opxy::u32, opxy::Output output,
                   opxy::Parameters p, opxy::Pitch pitch) {
    const u32 chord = opxy_chord::decode(p[0], 8), voicing = opxy_chord::decode(p[1], 4);
    const u32 scale = opxy_chord::decode(p[4], 9), key = opxy_chord::decode(p[5], 12);
    const u32 spacing = static_cast<u32>(multiply(nonnegative(p[2]), static_cast<i32>(strum_max)));
    const i32 decay = decay_rate(p[6]);
    const i32 detune = nonnegative(p[7]);
    for (unsigned base = 0; base < opxy::block_frames; base += control_period) {
        v.cutoff += multiply(nonnegative(p[3]) - v.cutoff, smooth_rate);
        v.env -= multiply(v.env, decay);
        i32 shift[4] = {0, 0, 0, 0};
        const u32 count = opxy_chord::plan(pitch[base], scale, key, chord, voicing, shift);
        u32 step[4];
        i32 fine[4];
        for (unsigned j = 0; j < 4; ++j) {
            step[j] = j < count ? opxy_chord::shifted(pitch[base], shift[j]) : 0;
            const i32 wobble = multiply(static_cast<i32>(step[j] >> 8), detune);      // a few cents between the saws
            fine[j] = j & 1 ? wobble * static_cast<i32>(j) : -wobble * static_cast<i32>(j);
        }
        const u32 octaves = static_cast<u32>(multiply(v.cutoff, 10 << 26))
                          + static_cast<u32>(multiply(multiply(v.env, 0x40000000), 6 << 26));
        const i32 g = ladder_g(octaves, pitch[base]);
        for (unsigned i = base; i < base + control_period; ++i) {
            i32 x = 0;
            for (unsigned j = 0; j < count; ++j) {
                const u32 on = j * spacing;
                if (step[j] != 0 && v.age >= on) {
                    const u32 since = v.age - on;
                    const i32 fade = since >= 128 ? one : static_cast<i32>(since) * ramp_rate;
                    const u32 inc = step[j] + static_cast<u32>(fine[j]);
                    x = sat_add(x, multiply(shape(v.phase[j], inc, half_turn, 0) / 8, fade));
                    v.phase[j] += inc;
                }
            }
            ++v.age;
            const i32 fed = multiply(multiply(v.stage[3], 0x20000000), one - g / 2);
            i32 in = saturate(sat_add(x, -sat_add(fed, fed)));
            for (unsigned s = 0; s < 4; ++s) {
                v.stage[s] = sat_add(v.stage[s], multiply(sat_add(in, -v.stage[s]), g));
                in = v.stage[s];
            }
            output[i] = multiply(saturate(in), voice_level + voice_level / 2);
        }
    }
}
}
