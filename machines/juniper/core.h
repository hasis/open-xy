#pragma once
#include <opxy/audio.hpp>

namespace juniper {
struct Voice {
    opxy::u32 phase, sub_phase, lfo;   // the oscillator, its sub-octave and the pulse-width LFO
    opxy::i32 stage[4];                // four one-pole stages of the ladder filter
    opxy::i32 env;                     // filter envelope, Q31
    opxy::i32 cutoff, reso;            // smoothed controls
    opxy::u32 chorus_lfo;              // the chorus sweep, spread across voices
    opxy::i32 delay;                   // chorus delay in samples, Q16
    opxy::u32 write;                   // chorus write index
    opxy::i32 line[512];               // chorus delay line (11.6 ms)
};
// Polyphony is the firmware's. Nothing is shared.
struct Shared {};
}
