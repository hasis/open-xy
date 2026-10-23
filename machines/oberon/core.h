#pragma once
#include <opxy/audio.hpp>

namespace oberon {
struct Voice {
    opxy::u32 phase, phase2, lfo;  // VCO 1, VCO 2 and the pulse-width LFO
    opxy::i32 low, band;           // state-variable filter
    opxy::i32 env;                 // filter envelope, Q31
    opxy::u32 rising;              // 1 while the envelope's attack is still climbing
    opxy::i32 cutoff, reso;        // smoothed controls
};
// Polyphony is the firmware's: every note gets its own voice. Nothing is shared.
struct Shared {};
}
