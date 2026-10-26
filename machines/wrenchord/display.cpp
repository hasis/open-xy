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

// Palette: 0 unlit dot, 1 lit dot, 2 root or picked flavor.
const u32 unlit = 0, lit = 1, accent = 2;

// The OP-XY's own screen is a dot matrix, so everything here is dots. The keyboard is two octaves with a notch between
// them as on the unit: a row of white keys, a row of black keys above, one dot each. The left octave shows the picked
// flavor, the right octave the chord's notes. The root letter is a 5 x 7 dot glyph, a flat a small 3 x 5 one.
const i32 key_x = 52, white_step = 28, notch = 12, white_y = 196, black_y = 170;
const u32 white_pc[7] = {0, 2, 4, 5, 7, 9, 11};
const u32 black_pc[5] = {1, 3, 6, 8, 10};
const u32 black_after[5] = {0, 1, 3, 4, 5};   // the white key each black key sits to the right of
const u32 first_letter_dot = 24, letter_dots = 20, first_flat_dot = 44, flat_dots = 8;
const i32 letter_pitch = 12, flat_pitch = 8, letter_top = 44;

// Rows of 5 bits, top to bottom, for A to G; and the flat.
const unsigned char letters[7][7] = {
    {0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11},   // A
    {0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e},   // B
    {0x0e, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0e},   // C
    {0x1e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1e},   // D
    {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f},   // E
    {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10},   // F
    {0x0e, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0e}};  // G
const unsigned char flat[5] = {0x4, 0x4, 0x6, 0x5, 0x6};

static inline i32 white_x(u32 index) { return key_x + static_cast<i32>(index) * white_step + (index >= 7 ? notch : 0); }

// Lights the dots of a glyph from a pool of nodes and parks the rest.
template <u32 Rows, u32 Columns>
static inline void glyph(Frame& frame, u32 first, u32 pool, const unsigned char (&rows)[Rows], i32 x, i32 y, i32 pitch) {
    u32 used = 0;
    for (u32 r = 0; r < Rows; ++r)
        for (u32 c = 0; c < Columns; ++c)
            if (rows[r] >> (Columns - 1 - c) & 1 && used < pool)
                place(frame, first + used++, (x + static_cast<i32>(c) * pitch) * unit, (y + static_cast<i32>(r) * pitch) * unit, unit, lit,
                      fill_and_stroke);
    for (; used < pool; ++used) hide(frame, first + used);
}
}

static inline void display_reset(DisplayState& state) { state.init = 0; }

static inline void display(DisplayState&, const opxy::draw::Input& input, Frame& frame) {
    const u32 packed = input.note_off_serial;
    const u32 root = (packed >> 7 & 1) ? (packed & 0x7f) % 12 : 0;         // C until a key has been played
    u32 type = packed >> 8 & 15;
    if (type > 11) type = 11;
    const u32 target = packed >> 12 & 15;

    // Which pitch classes the chord plays.
    bool tone[12] = {};
    tone[root] = true;
    for (u32 k = 0; k < 4 && intervals[type][k]; ++k) tone[(root + intervals[type][k]) % 12] = true;

    for (u32 octave = 0; octave < 2; ++octave) {
        for (u32 w = 0; w < 7; ++w) {
            const u32 pc = white_pc[w];
            u32 shade = unlit;
            if (octave == 0 ? pc == flavor_key[type] : tone[pc]) shade = (octave == 0 || pc == root) ? accent : lit;
            place(frame, octave * 7 + w, white_x(octave * 7 + w) * unit, white_y * unit, unit, shade, fill_and_stroke);
        }
        for (u32 b = 0; b < 5; ++b) {
            const u32 pc = black_pc[b];
            u32 shade = unlit;
            if (octave == 0 ? pc == flavor_key[type] : tone[pc]) shade = (octave == 0 || pc == root) ? accent : lit;
            place(frame, 14 + octave * 5 + b, (white_x(octave * 7 + black_after[b]) + white_step / 2) * unit, black_y * unit, unit,
                  shade, fill_and_stroke);
        }
    }

    // The chord's name, centred: the root letter in dots, a flat beside it, the quality raised after it in the stock font.
    const char* name = root_names[root];
    const char* quality = suffixes[type];
    const bool has_flat = name[1] == 'b';
    u32 quality_length = 0;
    while (quality[quality_length]) ++quality_length;
    const i32 letter_width = 4 * letter_pitch + 10, flat_width = 2 * flat_pitch + 6, quality_width = static_cast<i32>(quality_length) * 22;
    const i32 total = letter_width + (has_flat ? 6 + flat_width : 0) + (quality_length ? 10 + quality_width : 0);
    i32 x = (480 - total) / 2;
    glyph<7, 5>(frame, first_letter_dot, letter_dots, letters[name[0] - 'A'], x, letter_top, letter_pitch);
    x += letter_width;
    if (has_flat) {
        x += 6;
        glyph<5, 3>(frame, first_flat_dot, flat_dots, flat, x, letter_top, flat_pitch);
        x += flat_width;
    } else {
        for (u32 i = 0; i < flat_dots; ++i) hide(frame, first_flat_dot + i);
    }
    if (quality_length) text(frame, 0, (x + 10) * unit, (letter_top + 30) * unit, unit * 2, quality);
    else text(frame, 0, hidden_x * unit, hidden_y * unit, unit, "");

    // Under the knobs: the chord's full name over the Chord position, the target track over Target, and the device test
    // counters (step-entry calls under Tone, record calls under Level; counts since boot, a byte each).
    char full[8];
    u32 n = 0;
    for (u32 i = 0; name[i] && n < 7; ++i) full[n++] = name[i];
    for (u32 i = 0; quality[i] && n < 7; ++i) full[n++] = quality[i];
    full[n] = 0;
    header(frame, 1, full);
    char to[8] = {'h', 'e', 'r', 'e', 0};
    if (target) { to[0] = 'T'; to[1] = 'r'; to[2] = 'k'; to[3] = ' '; to[4] = static_cast<char>('0' + target % 10); to[5] = 0; }
    header(frame, 3, to);
    for (u32 k = 0; k < 2; ++k) {
        const u32 count_value = (packed >> (16 + 8 * k)) & 0xff;
        char count[4] = {static_cast<char>('0' + count_value / 100), static_cast<char>('0' + count_value / 10 % 10),
                         static_cast<char>('0' + count_value % 10), 0};
        header(frame, k * 2, count);
    }
}
}
