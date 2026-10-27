#include "core.h"

namespace wrenchord {
// Silent by design. The chords come from the platform's note hook (sdk/platform/opxy-1.2.0/chord_probe.cpp) and are
// recorded on the track they are sent to; swap this track's instrument for any other synth to hear what it holds.
static inline void start(Voice&, Shared&, opxy::u32) {}
static inline void initialize(Voice& voice, Shared&, opxy::u32) { voice.unused = 0; }
static inline void destroy(Voice&, Shared&, opxy::u32) {}
static inline void render(Voice&, Shared&, opxy::u32, opxy::Output output, opxy::Parameters, opxy::Pitch) {
    for (opxy::u32 i = 0; i < opxy::block_frames; ++i) output[i] = 0;
}
}
