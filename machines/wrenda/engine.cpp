#include "core.h"
#include <opxy/q31.hpp>
#include "scale.hpp"

namespace wrenda {
// Callbacks run serially per voice; owner is a stable nonzero voice ID.
static inline void initialize(Voice& voice, Shared&, opxy::u32) { voice.phase = 0; }
static inline void start(Voice& voice, Shared&, opxy::u32) { voice.phase = 0; }
static inline void destroy(Voice&, Shared&, opxy::u32) {}

// Learning oscillator: triangle/pulse blend. Add band-limiting and sound tests
// before treating a modified oscillator as a production instrument.
static inline void render(Voice& voice, Shared&, opxy::u32, opxy::Output output,
                   opxy::Parameters parameters, opxy::Pitch pitch) {
    const opxy::i32 half = 0x40000000;  // 0.5 in Q31: half-scale output
    const opxy::i32 blend = parameters[0];
    // Width 0..1 sets the pulse's duty cycle from 25% to 75% of the 32-bit phase.
    const opxy::u32 width = 0x40000000u + static_cast<opxy::u32>(parameters[1]);
    // Scale mode: Scale (parameter 4) and Key (parameter 5) snap the note to the scale.
    const opxy::u32 snap = opxy_scale::snap(pitch[0], parameters[4], parameters[5]);
    for (unsigned i = 0; i < opxy::block_frames; ++i) {
        const opxy::u32 step = snap == opxy_scale::unity_half ? pitch[i]
            : static_cast<opxy::u32>(opxy::q31::multiply(static_cast<opxy::i32>(pitch[i] >> 1), static_cast<opxy::i32>(snap))) << 2;
        opxy::u32 folded = voice.phase & 0x7fffffffu;
        if (voice.phase & 0x80000000u) folded = 0x7fffffffu - folded;
        const opxy::i32 triangle = static_cast<opxy::i32>(folded) - half;
        const opxy::i32 pulse = voice.phase < width ? half : -half;
        const opxy::i32 mixed = opxy::q31::multiply(triangle, 0x7fffffff - blend)
                             + opxy::q31::multiply(pulse, blend);
        output[i] = opxy::q31::multiply(mixed, parameters[2]) / 4;  // headroom for chords
        voice.phase += step;
    }
}
}
