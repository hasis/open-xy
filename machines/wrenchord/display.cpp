#include "display.h"

namespace wrenchord {
namespace {
using opxy::i32;
using opxy::u32;
using namespace opxy::draw;

// The OP-XY's own screen is a dot matrix, so everything here is dots, in greys: the root letter in 5 x 7 dots, a flat in
// 3 x 5, the chord's flavor as one or two 5 x 5 glyphs, and the keyboard one dot per key.
// Palette: 0 unlit, 1 chord tone, 2 root or picked flavor.
const u32 unlit = 0, tone_shade = 1, strong = 2;

// The unit's note keys run F to E twice with a notch between the octaves: the left octave shows which flavor is picked,
// the right octave which notes the chord plays (as the notes those keys sound). White keys in a bottom row, black above.
const i32 key_x = 52, white_step = 28, notch = 12, white_y = 196, black_y = 170;
const u32 white_position[7] = {0, 2, 4, 6, 7, 9, 11};      // key position within an octave (0 = F) of each white key
const u32 black_position[5] = {1, 3, 5, 8, 10};
const u32 black_after[5] = {0, 1, 2, 4, 5};                // the white key each black key sits to the right of
const u32 first_letter_dot = 24, letter_dots = 20, first_flat_dot = 44, flat_dots = 8, first_flavor_dot = 52, flavor_dots = 28;
const i32 letter_pitch = 12, flat_pitch = 8, glyph_pitch = 7, letter_top = 44;

// Names, flats as on the Orchid; the flavor tokens in the order of kFlavors in sdk/platform/opxy-1.2.0/chord_probe.cpp
// (major, minor, maj7, min7, dominant 7, add9, min9, maj9, sus2, sus4, dim, aug); scale names for the header.
const char* const root_names[12] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
const char* const tokens[12] = {"", "m", "M7", "m7", "7", "a9", "m9", "M9", "s2", "s4", "d", "+"};
const u32 left_flavor[12] = {0, 6, 1, 8, 2, 9, 3, 4, 10, 5, 11, 7};   // the flavor each left key picks, as kLeftFlavor in chord_probe.cpp
const char* const scale_names[8] = {"off", "major", "minor", "dorian", "mixo", "lydian", "phryg", "harm"};

// Rows of 5 bits, top to bottom: the letters A to G, the flat, and the flavor glyphs.
const unsigned char letters[7][7] = {
    {0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11}, {0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e}, {0x0e, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0e},
    {0x1e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1e}, {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f}, {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10},
    {0x0e, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0e}};
const unsigned char flat[5] = {0x4, 0x4, 0x6, 0x5, 0x6};
const unsigned char glyph_m[5] = {0x00, 0x1a, 0x15, 0x15, 0x15}, glyph_big_m[5] = {0x11, 0x1b, 0x15, 0x11, 0x11},
                    glyph_7[5] = {0x1f, 0x02, 0x04, 0x08, 0x08}, glyph_9[5] = {0x0e, 0x11, 0x0f, 0x01, 0x0e},
                    glyph_2[5] = {0x0e, 0x11, 0x06, 0x08, 0x1f}, glyph_4[5] = {0x06, 0x0a, 0x12, 0x1f, 0x02},
                    glyph_a[5] = {0x0e, 0x01, 0x0f, 0x11, 0x0f}, glyph_s[5] = {0x0f, 0x10, 0x0e, 0x01, 0x1e},
                    glyph_d[5] = {0x01, 0x01, 0x0f, 0x11, 0x0f}, glyph_plus[5] = {0x04, 0x04, 0x1f, 0x04, 0x04};

static inline const unsigned char* flavor_glyph(char c) {
    switch (c) {
        case 'm': return glyph_m;
        case 'M': return glyph_big_m;
        case '7': return glyph_7;
        case '9': return glyph_9;
        case '2': return glyph_2;
        case '4': return glyph_4;
        case 'a': return glyph_a;
        case 's': return glyph_s;
        case 'd': return glyph_d;
        default: return glyph_plus;
    }
}

static inline i32 white_x(u32 index) { return key_x + static_cast<i32>(index) * white_step + (index >= 7 ? notch : 0); }

// Lights the dots of one glyph from a pool of nodes, continuing at `used`; returns the new count.
static inline u32 glyph(Frame& frame, u32 first, u32 pool, u32 used, const unsigned char* rows, u32 row_count, u32 columns, i32 x, i32 y,
                        i32 pitch) {
    for (u32 r = 0; r < row_count; ++r)
        for (u32 c = 0; c < columns; ++c)
            if (rows[r] >> (columns - 1 - c) & 1 && used < pool)
                place(frame, first + used++, (x + static_cast<i32>(c) * pitch) * unit, (y + static_cast<i32>(r) * pitch) * unit, unit,
                      strong, fill_and_stroke);
    return used;
}
static inline void park(Frame& frame, u32 first, u32 pool, u32 used) {
    for (; used < pool; ++used) hide(frame, first + used);
}
static inline void text_header(Frame& frame, u32 position, const char* text) { header(frame, position, text); }
}

static inline void display_reset(DisplayState& state) { state.init = 0; }

static inline void display(DisplayState&, const opxy::draw::Input& input, Frame& frame) {
    const u32 packed = input.note_off_serial;
    const u32 root_note = packed & 0x7f, mask = packed >> 7 & 0xfff;
    u32 suffix = packed >> 19 & 0xf;
    if (suffix > 11) suffix = 11;
    const u32 target = packed >> 23 & 0xf, flavor = packed >> 27 & 0x1f;
    const bool chord = mask != 0;                   // nothing to name before the first chord
    const u32 root = root_note % 12;

    // The keyboard. Position j (0 = F) sounds pitch class (5 + j) % 12.
    for (u32 octave = 0; octave < 2; ++octave) {
        for (u32 w = 0; w < 7; ++w) {
            const u32 j = white_position[w], pc = (5 + j) % 12;
            u32 shade = unlit;
            if (octave == 0) { if (flavor == j + 1) shade = strong; }
            else if (chord && mask >> ((pc + 12 - root) % 12) & 1) shade = pc == root ? strong : tone_shade;
            place(frame, octave * 7 + w, white_x(octave * 7 + w) * unit, white_y * unit, unit, shade, fill_and_stroke);
        }
        for (u32 b = 0; b < 5; ++b) {
            const u32 j = black_position[b], pc = (5 + j) % 12;
            u32 shade = unlit;
            if (octave == 0) { if (flavor == j + 1) shade = strong; }
            else if (chord && mask >> ((pc + 12 - root) % 12) & 1) shade = pc == root ? strong : tone_shade;
            place(frame, 14 + octave * 5 + b, (white_x(octave * 7 + black_after[b]) + white_step / 2) * unit, black_y * unit, unit, shade,
                  fill_and_stroke);
        }
    }

    // The chord's name, centred: the root letter large, a flat and the flavor raised beside it, all in dots. A flavor held in the
    // left hand shows at once, with the last root if there is one, or alone before the first chord.
    if (flavor && flavor <= 12) suffix = left_flavor[flavor - 1];
    const char* name = root_names[root];
    const char* token = tokens[suffix];
    const bool show_root = chord, has_flat = show_root && name[1] == 'b';
    u32 token_length = 0;
    while (token[token_length]) ++token_length;
    if (!show_root && !(flavor && flavor <= 12)) {
        park(frame, first_letter_dot, letter_dots, 0);
        park(frame, first_flat_dot, flat_dots, 0);
        park(frame, first_flavor_dot, flavor_dots, 0);
    } else {
        const i32 letter_width = 4 * letter_pitch + 10, flat_width = 2 * flat_pitch + 6, glyph_width = 4 * glyph_pitch + 6;
        const i32 token_width = token_length ? static_cast<i32>(token_length) * glyph_width + static_cast<i32>(token_length - 1) * 4 : 0;
        const i32 total = (show_root ? letter_width : 0) + (has_flat ? 6 + flat_width : 0) + (token_length ? (show_root ? 8 : 0) + token_width : 0);
        i32 x = (480 - total) / 2 + 5;
        if (show_root) {
            park(frame, first_letter_dot, letter_dots, glyph(frame, first_letter_dot, letter_dots, 0, letters[name[0] - 'A'], 7, 5, x, letter_top, letter_pitch));
            x += letter_width;
        } else {
            park(frame, first_letter_dot, letter_dots, 0);
        }
        if (has_flat) {
            x += 6;
            park(frame, first_flat_dot, flat_dots, glyph(frame, first_flat_dot, flat_dots, 0, flat, 5, 3, x, letter_top, flat_pitch));
            x += flat_width;
        } else {
            park(frame, first_flat_dot, flat_dots, 0);
        }
        u32 used = 0;
        x += show_root ? 8 : 0;
        for (u32 i = 0; i < token_length; ++i) {
            used = glyph(frame, first_flavor_dot, flavor_dots, used, flavor_glyph(token[i]), 5, 5, x, letter_top, glyph_pitch);
            x += glyph_width + 4;
        }
        park(frame, first_flavor_dot, flavor_dots, used);
    }

    // Over the first position, the Key: the note name the screen reads, and the key number the hook reads. Over the Scale
    // position, the scale index the hook reads, and the name the screen reads. Device debug: each pair should agree.
    const u32 hook_scale = input.note_serial & 0xf, hook_key = input.note_serial >> 4 & 0xf;
    if (input.shown[0] == 0) {
        const u32 key = input.slots[0] < 0 ? 0 : ((static_cast<u32>(input.slots[0]) >> 16) * 12) >> 15;
        char label[8] = {};
        u32 n = 0;
        for (u32 i = 0; root_names[key][i]; ++i) label[n++] = root_names[key][i];
        label[n++] = ' ';
        label[n++] = 'h';
        label[n++] = hook_key < 10 ? static_cast<char>('0' + hook_key) : hook_key == 10 ? 'A' : hook_key == 11 ? 'B' : '?';
        label[n] = 0;
        text_header(frame, 0, label);
    }
    if (input.shown[1] == 1) {
        const u32 scale = input.slots[1] < 0 ? 0 : static_cast<u32>(input.slots[1]) >> 28;
        char label[8] = {'S', static_cast<char>('0' + hook_scale % 10), ' ', 0, 0, 0, 0, 0};
        for (u32 i = 0; i < 4 && scale_names[scale][i]; ++i) label[3 + i] = scale_names[scale][i];
        text_header(frame, 1, label);
    }
    {
        const u32 seen = input.note_serial >> 20 & 0x1f;   // the last note start on another track, to find the CV track
        if (seen) {
            const u32 index = seen - 1;
            char label[8] = {'S', 'e', 'e', 'n', ' ', static_cast<char>('0' + index / 10), static_cast<char>('0' + index % 10), 0};
            text_header(frame, 2, label);
        }
        char to[8] = {'h', 'e', 'r', 'e', 0};
        if (target) { to[0] = 'T'; to[1] = 'r'; to[2] = 'k'; to[3] = ' '; to[4] = static_cast<char>('0' + target % 10); to[5] = 0; }
        text_header(frame, 3, to);
    }
}
}
