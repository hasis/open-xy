#pragma once
#include <opxy/audio.hpp>

namespace lilith {
struct Voice {
    opxy::u32 phase, phase2;     // VCO 1 and VCO 2
    opxy::i32 stage[4];          // ladder filter poles
    opxy::i32 env;               // filter envelope, Q31, decays after each note start
    opxy::i32 cutoff, reso;      // smoothed controls
    opxy::i32 gain;              // fades toward 1 while this voice is the newest note, else 0
};
struct Shared { opxy::u32 newest; };  // owner of the latest note: the others fade out (mono)
}
