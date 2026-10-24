#pragma once
#include <opxy/audio.hpp>

namespace tabby {
struct Voice {
    opxy::u32 phase;
    opxy::i32 stage[3];        // three one-pole stages of the diode-style ladder
    opxy::i32 env;             // filter envelope, Q31: set on every note, then decays
    opxy::i32 cutoff, reso;    // smoothed controls
    opxy::i32 gain;            // fades toward 1 while this voice is the newest note, else 0
};
struct Shared { opxy::u32 newest; };  // owner of the latest note: the others fade out (mono)
}
