#pragma once
#include <opxy/audio.hpp>

namespace juniper {
struct Voice {
    opxy::u32 phase, sub_phase, lfo;   // the oscillator, its sub-octave and the pulse-width LFO
    opxy::i32 stage[4];                // four one-pole stages of the ladder filter
    opxy::i32 env;                     // filter envelope, Q31
    opxy::i32 cutoff, reso;            // smoothed controls
};
// Polyphony is the firmware's. Nothing is shared.
struct Shared {};
}
