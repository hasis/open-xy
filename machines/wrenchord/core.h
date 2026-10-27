#pragma once
#include <opxy/audio.hpp>

namespace wrenchord {
// Cherd makes no sound of its own: its track is a MIDI-style home for the chords it plays and records.
struct Voice { opxy::u32 unused; };
// State shared by every voice; empty when voices share nothing.
struct Shared {};
}
