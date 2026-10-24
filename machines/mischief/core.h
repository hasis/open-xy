#pragma once
#include <opxy/audio.hpp>

namespace mischief {
struct Voice {
    opxy::u32 phase;
    opxy::i32 hp_low, hp_band;       // the highpass stage
    opxy::i32 lp_low, lp_band;       // the lowpass stage
    opxy::i32 env;                   // envelope, Q31
    opxy::i32 lp, hp, peak;          // smoothed controls
};
// Polyphony is the firmware's. Nothing is shared.
struct Shared {};
}
