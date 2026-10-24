#pragma once
#include <opxy/audio.hpp>

namespace chorda {
struct Voice {
    opxy::u32 phase[4];     // one saw per chord tone
    opxy::i32 stage[4];     // four one-pole stages of the ladder filter
    opxy::i32 env;          // filter envelope, Q31
    opxy::i32 cutoff;       // smoothed control
    opxy::u32 age;          // samples since the note started, for the strum
};
// Polyphony is the firmware's. Nothing is shared.
struct Shared {};
}
