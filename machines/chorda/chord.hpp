#pragma once
#include <opxy/q31.hpp>

// Chord from one key: the played pitch snaps to the nearest note of the chosen scale and key, then the chord is
// stacked in thirds (or the shape's own steps) on that scale degree, so every chord stays in key.
//   Scale: Major, Minor, Pent Major, Pent Minor, Dorian, Mixolydian, Blues, Harm Minor, Whole Tone
//   Key:   C, Db, D, Eb, E, F, Gb, G, Ab, A, Bb, B
//   Chord: Power, Triad, Sus2, Sus4, Six, 7th, Add9, Quartal
//   Voicing: Close, Inv 1, Inv 2, Open
// Controls are enums, decoded as the SDK does: ((q31 >> 16) * labels) >> 15.
namespace opxy_chord {
const opxy::u32 c4 = 25480119u;   // phase increment of C4 at 44.1 kHz, and the ones halfway (in pitch) above it
const opxy::u32 edges[13] = {24754749u, 26226743u, 27786267u, 29438524u, 31189030u, 33043626u, 35008502u, 37090216u, 39295715u, 41632360u, 44107949u, 46730744u, 49509499u};
// Semitones above the key, bit 0 = the key itself.
const opxy::u16 masks[9] = {0xab5, 0x5ad, 0x295, 0x4a9, 0x6ad, 0x6b5, 0x4e9, 0x9ad, 0x555};
// 2^(r/12) / 2 for r = 0..11
const opxy::u32 ratio_half[12] = {0x40000000u, 0x43ce3e4bu, 0x47d66b0fu, 0x4c1bf829u, 0x50a28be6u, 0x556e0424u, 0x5a82799au, 0x5fe4435eu, 0x6597fa95u, 0x6ba27e65u, 0x7208f81du, 0x78d0df9cu};
const opxy::u8 count_of[8] = {3, 3, 3, 3, 4, 4, 4, 4};
// Scale steps above the root; 100 stands for one octave (the scale's own size).
const opxy::u8 steps[8][4] = {{0, 4, 100, 0}, {0, 2, 4, 0}, {0, 1, 4, 0}, {0, 3, 4, 0}, {0, 2, 4, 5}, {0, 2, 4, 6}, {0, 2, 4, 8}, {0, 3, 6, 9}};

static inline opxy::u32 decode(opxy::i32 q31, opxy::u32 labels) {
    return ((static_cast<opxy::u32>(q31 < 0 ? 0 : q31) >> 16) * labels) >> 15;
}

// Semitone shifts of up to four chord tones relative to the pitch played; returns the tone count.
static inline opxy::u32 plan(opxy::u32 step, opxy::u32 scale, opxy::u32 key, opxy::u32 chord, opxy::u32 voicing, opxy::i32* shift) {
    if (step == 0) return 0;
    opxy::u32 s = step;                         // bring the pitch into the octave above C4
    while (s >= 2 * c4) s >>= 1;
    while (s < c4) s <<= 1;
    opxy::u32 k = 12;                           // nearest semitone, 0..12
    while (k > 0 && s < edges[k]) --k;
    const opxy::u32 relative = (k % 12 + 12 - key) % 12;
    const opxy::u32 mask = masks[scale];
    opxy::u32 root = relative;                  // nearest scale note, down first on a tie
    opxy::i32 snapped = 0;
    for (opxy::i32 d = 0; d < 3; ++d) {
        if (mask >> ((relative + 12 - d) % 12) & 1u) { root = (relative + 12 - d) % 12; snapped = -d; break; }
        if (mask >> ((relative + d) % 12) & 1u) { root = (relative + d) % 12; snapped = d; break; }
    }
    opxy::u32 notes[12], n = 0, degree = 0;     // the scale's notes above the key
    for (opxy::u32 i = 0; i < 12; ++i)
        if (mask >> i & 1u) { if (i == root) degree = n; notes[n++] = i; }
    const opxy::u32 count = count_of[chord];
    for (opxy::u32 j = 0; j < count; ++j) {
        const opxy::u32 at = degree + (steps[chord][j] == 100 ? n : steps[chord][j]);
        shift[j] = snapped + static_cast<opxy::i32>(notes[at % n] + 12 * (at / n) - notes[degree]);
    }
    if (voicing == 1) shift[0] += 12;
    if (voicing == 2) { shift[0] += 12; shift[1] += 12; }
    if (voicing == 3) { shift[0] -= 12; shift[1] += 12; }
    return count;
}

// step * 2^(semitones / 12), or 0 above Nyquist.
static inline opxy::u32 shifted(opxy::u32 step, opxy::i32 semitones) {
    opxy::i32 octave = 0, r = semitones;
    while (r < 0) { r += 12; --octave; }
    while (r >= 12) { r -= 12; ++octave; }
    opxy::u32 out = static_cast<opxy::u32>(opxy::q31::multiply(static_cast<opxy::i32>(step >> 1), static_cast<opxy::i32>(ratio_half[r]))) << 2;
    if (octave < 0) return out >> (-octave);
    for (; octave > 0; --octave) { if (out >= 0x40000000u) return 0; out <<= 1; }
    return out;
}
}
