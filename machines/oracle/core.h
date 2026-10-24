#pragma once
#include <opxy/audio.hpp>

namespace oracle {
struct Voice {
    opxy::u32 phase, phase2;         // oscillators A and B
    opxy::i32 stage[4];              // four one-pole stages of the ladder filter
    opxy::i32 env;                   // envelope, Q31
    opxy::i32 cutoff, reso;          // smoothed controls
};
// Polyphony is the firmware's. Nothing is shared.
struct Shared {};
}
