#pragma once
#include <opxy/q31.hpp>

// Scale mode: snap each note's pitch to the nearest note of a chosen scale and key, so playing the chromatic keys
// stays in scale. Works on the pitch the firmware supplies (the phase increment), so bend and glide keep their offset.
// The scale and key parameters are enums, decoded as the SDK does: ((q31 >> 16) * labels) >> 15.
//   Scale: Off, Major, Minor, Pent Major, Pent Minor, Dorian, Mixolydian, Blues, Harm Minor, Whole Tone
//   Key:   C, Db, D, Eb, E, F, Gb, G, Ab, A, Bb, B
namespace opxy_scale {
const opxy::u32 unity_half = 0x40000000u;   // a ratio of 1.0, halved, in Q31

// Phase increment of C4 at 44.1 kHz, and the increments halfway (in pitch) between neighbouring semitones above it.
const opxy::u32 c4 = 25480119u;
const opxy::u32 edges[13] = {24754749u, 26226743u, 27786267u, 29438524u, 31189030u, 33043626u, 35008502u, 37090216u, 39295715u, 41632360u, 44107949u, 46730744u, 49509499u};
const opxy::u16 masks[9] = {0xab5, 0x5ad, 0x295, 0x4a9, 0x6ad, 0x6b5, 0x4e9, 0x9ad, 0x555};   // semitones above the key, bit 0 = the key itself
const opxy::u32 ratio_half[5] = {0x39047c0fu, 0x3c686fceu, 0x40000000u, 0x43ce3e4bu, 0x47d66b0fu};   // 2^(d/12) / 2 for d = -2..+2 semitones

// Half the ratio by which to multiply the block's pitch to land on a scale note (unity_half when off or in scale).
// Apply it as: step = multiply(i32(step >> 1), ratio) << 2.
static inline opxy::u32 snap(opxy::u32 step, opxy::i32 scale_q31, opxy::i32 key_q31) {
    const opxy::u32 scale = ((static_cast<opxy::u32>(scale_q31 < 0 ? 0 : scale_q31) >> 16) * 10u) >> 15;
    if (scale == 0 || step == 0) return unity_half;
    const opxy::u32 key = ((static_cast<opxy::u32>(key_q31 < 0 ? 0 : key_q31) >> 16) * 12u) >> 15;
    opxy::u32 s = step;                         // bring the pitch into the octave above C4
    while (s >= 2 * c4) s >>= 1;
    while (s < c4) s <<= 1;
    opxy::u32 k = 12;                           // nearest semitone, 0..12 (12 is C an octave up)
    while (k > 0 && s < edges[k]) --k;
    const opxy::u32 relative = (k % 12 + 12 - key) % 12;
    const opxy::u32 mask = masks[scale - 1];
    for (opxy::u32 distance = 0; distance < 3; ++distance) {
        if (mask >> ((relative + 12 - distance) % 12) & 1u) return ratio_half[2 - distance];   // down first on a tie
        if (mask >> ((relative + distance) % 12) & 1u) return ratio_half[2 + distance];
    }
    return unity_half;
}
}
