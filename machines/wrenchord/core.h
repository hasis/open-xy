#pragma once
#include <opxy/audio.hpp>

namespace wrenchord {
struct Voice {
    opxy::u32 phase, phase2, sub;   // saw, detuned pulse, sub-octave triangle
    opxy::u32 lfo;                  // slow motion LFO
    opxy::i32 pole[2];              // two one-pole low-pass stages
    opxy::i32 env;                  // cutoff bloom, Q31, decays after each note start
    opxy::i32 cutoff;               // smoothed Tone
};
// State shared by every voice; empty when voices share nothing.
struct Shared {};
}
