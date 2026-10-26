#include "display.h"

namespace wrenchord {
namespace {
using opxy::i32;
using opxy::u32;
using namespace opxy::draw;

// Chord names, flats as on the Orchid. Types are the knob's order and must match kChords in
// sdk/platform/opxy-1.2.0/chord_probe.cpp, which plays them: the semitones above the root are repeated here.
const char* const root_names[12] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
const char* const suffixes[12] = {"", "m", "maj7", "m7", "7", "add9", "m9", "maj9", "sus2", "sus4", "dim", "aug"};
const u32 intervals[12][4] = {{4, 7}, {3, 7}, {4, 7, 11}, {3, 7, 10}, {4, 7, 10}, {4, 7, 14}, {3, 7, 10, 14}, {4, 7, 11, 14},
                              {2, 7}, {5, 7}, {3, 6}, {4, 8}};
// The key of the left octave that picks each type: the white keys take the common ones.
const u32 flavor_key[12] = {0, 2, 4, 5, 7, 9, 1, 11, 3, 6, 8, 10};

// Palette: 0 idle white key, 1 idle black key, 2 root or picked flavor, 3 other chord tone.
const u32 idle = 0, idle_black = 1, lit_root = 2, lit_tone = 3;

// Two octaves with a notch between them, as on the OP-XY: the left octave shows which flavor is picked, the right
// octave which notes the chord plays.
const i32 key_x = 40, key_y = 150, white_step = 28, notch = 8, black_inset = 8;
const u32 white_pc[7] = {0, 2, 4, 5, 7, 9, 11};
const u32 black_pc[5] = {1, 3, 6, 8, 10};
const u32 black_after[5] = {0, 1, 3, 4, 5};   // the white key each black key sits to the right of

static inline i32 white_x(u32 index) { return key_x + static_cast<i32>(index) * white_step + (index >= 7 ? notch : 0); }
}

static inline void display_reset(DisplayState& state) { state.init = 0; }

static inline void display(DisplayState&, const opxy::draw::Input& input, Frame& frame) {
    const u32 packed = input.note_off_serial;
    const u32 root = (packed >> 7 & 1) ? (packed & 0x7f) % 12 : 0;         // C until a key has been played
    u32 type = packed >> 8 & 15;
    if (type > 11) type = 11;
    const u32 target = packed >> 12 & 15;

    // Which pitch classes the chord plays, and the flavor key picked.
    bool tone[12] = {};
    tone[root] = true;
    for (u32 k = 0; k < 4 && intervals[type][k]; ++k) tone[(root + intervals[type][k]) % 12] = true;

    for (u32 octave = 0; octave < 2; ++octave) {
        for (u32 w = 0; w < 7; ++w) {
            const u32 pc = white_pc[w];
            u32 shade = idle;
            if (octave == 0 ? pc == flavor_key[type] : tone[pc]) shade = (octave == 0 || pc == root) ? lit_root : lit_tone;
            place(frame, octave * 7 + w, white_x(octave * 7 + w) * unit, key_y * unit, unit, shade, fill_and_stroke);
        }
        for (u32 b = 0; b < 5; ++b) {
            const u32 pc = black_pc[b];
            u32 shade = idle_black;
            if (octave == 0 ? pc == flavor_key[type] : tone[pc]) shade = (octave == 0 || pc == root) ? lit_root : lit_tone;
            place(frame, 14 + octave * 5 + b, (white_x(octave * 7 + black_after[b]) + white_step - black_inset) * unit,
                  key_y * unit, unit, shade, fill_and_stroke);
        }
    }

    // The chord's name: the root at twice the stock size, the quality raised after it at the stock size, plain white.
    const char* name = root_names[root];
    const char* quality = suffixes[type];
    u32 name_length = 0, quality_length = 0;
    while (name[name_length]) ++name_length;
    while (quality[quality_length]) ++quality_length;
    const i32 name_width = static_cast<i32>(name_length) * 25, quality_width = static_cast<i32>(quality_length) * 11;
    const i32 total = name_width + (quality_length ? 4 + quality_width : 0);
    const i32 left = (480 - total) / 2;
    text(frame, 0, left * unit, 112 * unit, unit * 2, name);
    if (quality_length) text(frame, 1, (left + name_width + 4) * unit, 92 * unit, unit, quality);
    else text(frame, 1, hidden_x * unit, hidden_y * unit, unit, "");

    // Under the knobs: the chord's full name over the Chord position, the target track over Target.
    char full[8];
    u32 n = 0;
    for (u32 i = 0; name[i] && n < 7; ++i) full[n++] = name[i];
    for (u32 i = 0; quality[i] && n < 7; ++i) full[n++] = quality[i];
    full[n] = 0;
    header(frame, 1, full);
    char to[8] = {'h', 'e', 'r', 'e', 0};
    if (target) { to[0] = 'T'; to[1] = 'r'; to[2] = 'k'; to[3] = ' '; to[4] = static_cast<char>('0' + target % 10); to[5] = 0; }
    header(frame, 3, to);
    // Device test counters: step-entry calls under Tone, record calls under Level (counts since boot, a byte each).
    for (u32 k = 0; k < 2; ++k) {
        const u32 n = (packed >> (16 + 8 * k)) & 0xff;
        char count[4] = {static_cast<char>('0' + n / 100), static_cast<char>('0' + n / 10 % 10), static_cast<char>('0' + n % 10), 0};
        header(frame, k * 2, count);
    }
}
}
