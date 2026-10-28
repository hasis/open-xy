// Decodes Cherd's eight control words the way the hook does (chord_probe.cpp) and prints what a preset sets, then the
// chords it plays on the first, fourth and fifth degrees of its key. Arguments: eight Q15 control values.
#include <cstdio>
#include <cstdlib>
#include "chord_logic.hpp"

using namespace chord_logic;
using opxy::i32;
using opxy::u32;

// These mirror chord_probe.cpp's decoders; tests/test_cherd_presets.py checks the originals still read the same.
static u32 twelfths(i32 value) { return value < 0 ? 0 : ((static_cast<u32>(value) >> 16) * 12) >> 15; }
static u32 eighths(i32 value) { return value < 0 ? 0 : static_cast<u32>(value) >> 28; }
static u32 thirds(i32 value) { return value < 0 ? 0 : ((static_cast<u32>(value) >> 16) * 3) >> 15; }

int main(int argc, char** argv) {
    if (argc != 9) return 2;
    i32 control[8];
    for (int i = 0; i < 8; ++i) {
        const long q15 = std::atol(argv[i + 1]);
        control[i] = static_cast<i32>(q15 >= 32767 ? 0x7fffffff : (q15 << 16) | 0x8000);   // a Q15 default widened to a control word
    }
    const u32 key = key_of_zone(twelfths(control[0])), scale = scale_zone_of(control[1]);
    const u32 spread = eighths(control[2]) >> 1, mode = control[4] >= 0x40000000, flow = thirds(control[5]), smooth = control[6] >= 0x40000000;
    std::printf("key=%u scale=%u spread=%u flow=%u smooth=%u lead=%u\n", key, scale, spread, flow, smooth, mode);
    const u32 degrees[3] = {0, 5, 7};
    for (u32 d : degrees) {
        const Chord c = make(scale, key, (key + d) % 12, none, flow, 12);
        std::printf("chord %u name=%u notes", (key + d) % 12, c.name);
        for (u32 i = 0; i < c.count; ++i) std::printf(" %d", c.above[i]);
        std::printf("\n");
    }
    return 0;
}
