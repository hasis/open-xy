#include "display.h"

namespace cherd {
namespace {
using opxy::i32;
using opxy::u32;
using namespace opxy::draw;

// The OP-XY's own screen is a dot matrix, so everything here is dots, in greys: the root letter in 5 x 7 dots, a flat in
// 3 x 5, the chord's name in small dot letters, and the keyboard one dot per key.
// Palette: 0 unlit, 1 chord tone, 2 root or picked modifier, 3 to 9 the Spice colors. Spice is the one place the screen has
// color: while its left key is held the dots shimmer through the seven.
const u32 unlit = 0, tone_shade = 1, strong = 2, spice_first = 3, spice_colors = 7;
const u32 spice_modifier = 12;                              // Spice's number in the modifier names

// The keyboard is a view of the chord as it sounds: 32 semitones from a C, nineteen white keys and thirteen black, one dot each. The
// last chord's notes are lit; the window moves with the voicing, so an open or smooth-led chord shows as it is.
const i32 white_pitch = 23, key_x = 36, white_y = 196, black_y = 170;
const u32 key_semitones = 32, first_black_key = 19;
const int white_index[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6};     // by pitch class from C: the white key's place in its octave
const int black_index[12] = {-1, 0, -1, 1, -1, -1, 2, -1, 3, -1, 4, -1};   // and the black key's
const u32 first_letter_dot = 32, letter_dots = 20, first_flat_dot = 52, flat_dots = 12, first_name_dot = 64, name_dots = 56;
const u32 first_background_dot = 120, background_columns = 16, background_rows = 6;
const i32 letter_pitch = 16, flat_pitch = 11, glyph_pitch = 9, letter_top = 36;     // the type is a third larger than it was
const i32 dot_scale = unit * 7 / 5;                                                // its dots are drawn at 1.4 times the artwork's
const i32 dot_diameter = 8, glyph_gap = 6;                                         // a dot as drawn, and the space between letters

// Root names, flats as on the Orchid; chord names in jazz notation, in the order of Name in chord_logic.hpp; the name shown
// for each modifier while its left key is held, by Modifier; scale names that fit the header.
const char* const root_names[12] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
const char* const sharp_names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};   // when the Key spells with sharps
// Fakebook symbols: ^ the triangle of a major seventh, - minor, o diminished, O half-diminished, + augmented.
const char* const names[40] = {"", "-", "^7", "-7", "7", "ADD9", "-9", "^9", "SUS2", "SUS4", "o", "+", "6", "-6", "9",
                               "O7", "o7", "-^7", "-ADD9", "7SUS4", "^7+", "Mb5", "7b5", "2b5", "6SUS4", "13", "^13", "-11", "5", "69", "^#11", "7b9", "7#9", "7#5", "7#11", "7ALT", "7#5#9", "7b5#9", "7b9#11", "7#5b9"};
const char* const modifier_names[17] = {"", "7TH", "MAJ", "9TH", "-", "ADD9", "7", "SUS2", "SUS4", "o", "ADD6", "ALT", "*", "5", "69", "^#11", "7b9"};
const u32 left_modifier[12] = {10, 9, 7, 4, 8, 2, 5, 3, 11, 1, 6, 12};   // chord_logic::left_modifier, as numbers

const char* const scale_names[35] = {"off", "major", "minor", "dor", "mixo", "lyd", "phr", "loc", "harm", "mel", "phrD", "pent", "mpent", "blues", "whole", "dimin",
                                     "mblues", "hmaj", "lydD", "alt", "dimHW", "hung", "dharm", "hira", "insen", "iwato", "kumoi", "nikr", "bopD", "bopM", "bopDo", "lydA", "mixb6", "loc2", "dorb2"};
const char* const flow_names[12] = {"off", "color", "jazz", "pop", "soul", "gosp", "bossa", "amb", "blues", "rock", "monk", "djang"};
const char* const spread_names[4] = {"close", "open", "wide", "bass"};

// Letters A to G in rows of 5 bits, top to bottom; and the flat.
const unsigned char letters[7][7] = {
    {0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11}, {0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e}, {0x0e, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0e},
    {0x1e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1e}, {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f}, {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10},
    {0x0e, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0e}};
// The dotted Che of Cherd, shown while there is nothing else to say.
const unsigned char che[7] = {0x11, 0x11, 0x11, 0x0f, 0x01, 0x01, 0x01};
const unsigned char flat[5] = {0x4, 0x4, 0x6, 0x5, 0x6};
const unsigned char sharp[5] = {0x5, 0x7, 0x5, 0x7, 0x5};

// The small dot alphabet of the chord names: 3 columns wide, or 5 for m, M and the wider symbols; five rows.
struct Glyph { unsigned char rows[5]; u32 width; };
static inline Glyph glyph_of(char c) {
    switch (c) {
        case 'A': return {{0x2, 0x5, 0x7, 0x5, 0x5}, 3};
        case 'D': return {{0x6, 0x5, 0x5, 0x5, 0x6}, 3};
        case 'G': return {{0x3, 0x4, 0x5, 0x5, 0x3}, 3};
        case 'H': return {{0x5, 0x5, 0x7, 0x5, 0x5}, 3};
        case 'I': return {{0x7, 0x2, 0x2, 0x2, 0x7}, 3};
        case 'J': return {{0x1, 0x1, 0x1, 0x5, 0x2}, 3};
        case 'L': return {{0x4, 0x4, 0x4, 0x4, 0x7}, 3};
        case 'S': return {{0x3, 0x4, 0x2, 0x1, 0x6}, 3};
        case 'T': return {{0x7, 0x2, 0x2, 0x2, 0x2}, 3};
        case 'U': return {{0x5, 0x5, 0x5, 0x5, 0x7}, 3};
        case 'b': return {{0x4, 0x4, 0x6, 0x5, 0x6}, 3};
        case '1': return {{0x2, 0x6, 0x2, 0x2, 0x7}, 3};
        case '2': return {{0x6, 0x1, 0x2, 0x4, 0x7}, 3};
        case '3': return {{0x6, 0x1, 0x6, 0x1, 0x6}, 3};
        case '4': return {{0x5, 0x5, 0x7, 0x1, 0x1}, 3};
        case '5': return {{0x7, 0x4, 0x6, 0x1, 0x6}, 3};
        case '6': return {{0x3, 0x4, 0x7, 0x5, 0x7}, 3};
        case '7': return {{0x7, 0x1, 0x2, 0x2, 0x2}, 3};
        case '9': return {{0x7, 0x5, 0x7, 0x1, 0x7}, 3};
        case '^': return {{0x04, 0x0a, 0x0a, 0x11, 0x1f}, 5};   // the triangle
        case '-': return {{0x0, 0x0, 0x7, 0x0, 0x0}, 3};
        case 'o': return {{0x2, 0x5, 0x2, 0x0, 0x0}, 3};        // the degree sign, raised
        case 'O': return {{0x0e, 0x13, 0x15, 0x19, 0x0e}, 5};   // a circle with a slash
        case '+': return {{0x0, 0x2, 0x7, 0x2, 0x0}, 3};
        case 'm': return {{0x00, 0x00, 0x1a, 0x15, 0x15}, 5};
        case 'M': return {{0x11, 0x1b, 0x15, 0x11, 0x11}, 5};
        case '#': return {{0x5, 0x7, 0x5, 0x7, 0x5}, 3};
        case '*': return {{0x04, 0x15, 0x0e, 0x15, 0x04}, 5};
        case '~': return {{0x00, 0x08, 0x15, 0x02, 0x00}, 5};
        default: return {{0x00, 0x00, 0x00, 0x00, 0x00}, 3};   // nothing is drawn for a character without a glyph
    }
}

// A triangle wave, -1024..1024, over a phase of 0..4095.
static inline i32 triangle(u32 phase) {
    phase &= 4095;
    return phase < 2048 ? static_cast<i32>(phase) - 1024 : 3071 - static_cast<i32>(phase);
}

// The x of a white key, by its number from the left.
static inline i32 white_x(u32 index) { return key_x + static_cast<i32>(index) * white_pitch; }

// Lights the dots of one glyph from a pool of nodes, continuing at `used`; returns the new count. `size` is the dots' scale, which
// a chord name grows through as it fills in.
static inline u32 glyph(Frame& frame, u32 first, u32 pool, u32 used, const unsigned char* rows, u32 row_count, u32 columns, i32 x, i32 y,
                        i32 pitch, i32 size) {
    for (u32 r = 0; r < row_count; ++r)
        for (u32 c = 0; c < columns; ++c)
            if (rows[r] >> (columns - 1 - c) & 1 && used < pool)
                place(frame, first + used++, (x + static_cast<i32>(c) * pitch) * unit, (y + static_cast<i32>(r) * pitch) * unit, size, strong,
                      fill_and_stroke);
    return used;
}
static inline void park(Frame& frame, u32 first, u32 pool, u32 used) {
    for (; used < pool; ++used) hide(frame, first + used);
}
static inline i32 text_width(const char* text) {
    i32 total = 0;
    for (u32 i = 0; text[i]; ++i) total += static_cast<i32>(glyph_of(text[i]).width - 1) * glyph_pitch + dot_diameter + (text[i + 1] ? glyph_gap : 0);
    return total;
}
}

static inline void display_reset(DisplayState& state) { state.init = 0; state.clock = 0; state.fill = 0; }

static inline void display(DisplayState& state, const opxy::draw::Input& input, Frame& frame) {
    const u32 packed = input.note_off_serial;
    const u32 root = packed & 0xf, mask = packed >> 4 & 0xfff;
    u32 name = packed >> 16 & 0x3f;
    if (name > 39) name = 0;
    const u32 target = packed >> 22 & 0xf, held = packed >> 26 & 0xf;   // held: the left key down, its position + 1
    const bool root_sharp = packed >> 30 & 1;                             // the root is spelled with a sharp
    const bool sounding = packed >> 31 & 1;                               // a right-hand key is down
    const bool chord = mask != 0;                                         // nothing to name before the first chord

    // Spice held in the left hand: the whole background comes alive. Time runs only while it is held, and not at all with reduced
    // motion. The chord name pops in over it, in a third of a second, when a right-hand key joins.
    const bool locked = input.note_serial >> 25 & 1;                      // lead mode, from the hook
    const u32 held_modifier = held >= 1 && held <= 12 ? left_modifier[held - 1] : 0;
    const bool spice = held_modifier == spice_modifier;
    const i32 step = input.elapsed < 0 ? 0 : input.elapsed > 64 ? 64 : input.elapsed;
    if (spice && !input.reduced_motion) state.clock += static_cast<u32>(step);
    if (sounding) state.fill = state.fill + static_cast<u32>(step) > 1024 ? 1024 : state.fill + static_cast<u32>(step);
    else state.fill = 0;
    const u32 spice_phase = state.clock >> 6;                             // about 16 steps a second
    const i32 fill_scale = dot_scale / 4 + static_cast<i32>(static_cast<u32>(dot_scale) * 3 / 4 * (state.fill > 340 ? 340 : state.fill) / 340);

    // The keyboard: the notes of the last chord as it sounds. Under Spice its lit keys take the colors and pulse too.
    const u32 sounded = chord ? input.held_notes : 0;
    for (u32 m = 0; m < key_semitones; ++m) {
        const u32 pc = m % 12, octave = m / 12;
        const bool lit_key = sounded >> m & 1;
        u32 shade = lit_key ? (pc == root ? strong : tone_shade) : unlit;
        i32 size = unit;
        if (spice && lit_key) {
            shade = spice_first + (spice_phase + m) % spice_colors;
            size = unit + triangle((spice_phase + m) * 256) * unit / 8 / 1024 + unit / 8;
        }
        if (white_index[pc] >= 0) {
            const u32 key = octave * 7 + static_cast<u32>(white_index[pc]);
            place(frame, key, white_x(key) * unit, white_y * unit, size, shade, fill_and_stroke);
        } else {
            const u32 left_white = octave * 7 + static_cast<u32>(white_index[pc - 1]);
            place(frame, first_black_key + octave * 5 + static_cast<u32>(black_index[pc]), (white_x(left_white) + white_pitch / 2) * unit,
                  black_y * unit, size, shade, fill_and_stroke);
        }
    }

    // The chord's name, centred, in dots: the root letter large, a flat and the name raised beside it. While a right-hand key is
    // down it is the chord being played, and under Spice it fills in over the animation. A modifier held with no right-hand key
    // down shows alone, as a preview, in plain white, unless it is Spice, whose preview is the animation itself.
    const bool preview = held_modifier != 0 && !sounding && !spice;
    const bool nothing = (!chord || (spice && !sounding)) && !preview;
    i32 text_left = 0, text_right = -1;                                   // where the name is drawn, to quiet the background behind it
    const i32 halo = 6;
    const char* label = preview ? modifier_names[held_modifier] : names[name];
    const bool show_root = chord && !preview && !nothing;
    const char* const root_name = (root_sharp ? sharp_names : root_names)[root < 12 ? root : 0];
    const bool has_flat = show_root && root_name[1] != 0;   // an accidental: a flat or a sharp
    if (nothing) {
        if (!spice) {   // idle: the Che, centred
            park(frame, first_letter_dot, letter_dots,
                 glyph(frame, first_letter_dot, letter_dots, 0, che, 7, 5, (480 - (4 * letter_pitch + dot_diameter)) / 2 + dot_diameter / 2, letter_top, letter_pitch,
                       dot_scale));
        } else {
            park(frame, first_letter_dot, letter_dots, 0);
        }
        park(frame, first_flat_dot, flat_dots, 0);
        park(frame, first_name_dot, name_dots, 0);
    } else {
        const i32 letter_width = 4 * letter_pitch + dot_diameter + 4, flat_width = 2 * flat_pitch + dot_diameter;
        const i32 label_width = text_width(label);
        const i32 total = (show_root ? letter_width : 0) + (has_flat ? glyph_gap + flat_width : 0) +
                          (label_width ? (show_root ? 2 * glyph_gap : 0) + label_width : 0);
        i32 x = (480 - total) / 2 + dot_diameter / 2;
        text_left = x;
        text_right = x + total;
        if (show_root) {
            park(frame, first_letter_dot, letter_dots,
                 glyph(frame, first_letter_dot, letter_dots, 0, letters[root_name[0] - 'A'], 7, 5, x, letter_top, letter_pitch, fill_scale));
            x += letter_width;
        } else {
            park(frame, first_letter_dot, letter_dots, 0);
        }
        if (has_flat) {
            x += glyph_gap;
            park(frame, first_flat_dot, flat_dots, glyph(frame, first_flat_dot, flat_dots, 0, root_sharp ? sharp : flat, 5, 3, x, letter_top, flat_pitch, fill_scale));
            x += flat_width;
        } else {
            park(frame, first_flat_dot, flat_dots, 0);
        }
        u32 used = 0;
        x += show_root ? 2 * glyph_gap : 0;
        for (u32 i = 0; label[i]; ++i) {
            const Glyph g = glyph_of(label[i]);
            used = glyph(frame, first_name_dot, name_dots, used, g.rows, 5, g.width, x, letter_top, glyph_pitch, fill_scale);
            x += static_cast<i32>(g.width - 1) * glyph_pitch + dot_diameter + glyph_gap;
        }
        park(frame, first_name_dot, name_dots, used);
    }

    // The background: a grid of dots that ripples through the seven colors while Spice is held, and is gone otherwise. Behind the name the dots shrink, so the white type stays the loudest thing on the screen.
    for (u32 row = 0; row < background_rows; ++row)
        for (u32 column = 0; column < background_columns; ++column) {
            const u32 node = first_background_dot + row * background_columns + column;
            const i32 x = 26 + static_cast<i32>(column) * 28;
            if (!spice) { hide(frame, node); continue; }
            const bool behind_name = x >= text_left - halo && x <= text_right + halo;
            const u32 wave = spice_phase + column + row * 2;
            const i32 pulse = triangle(spice_phase * 256 + column * 300 + row * 500);           // -1024..1024
            place(frame, node, x * unit, (36 + static_cast<i32>(row) * 18) * unit,
                  (unit / 2 + (pulse + 1024) * unit / 2 / 2048 * 2) / (behind_name ? 3 : 1), spice_first + wave % spice_colors, fill_and_stroke);
        }

    // Under the knobs, from what the hook itself reads, so the screen cannot disagree with the chords: the Key's note name, the
    // Scale's name (or Smooth's state while that encoder shows Smooth), the Spread zone and the Target track.
    const u32 w = input.note_serial;
    const u32 hook_scale = (w >> 26 & 0x1f) | (w & 1) << 5, hook_key = w >> 4 & 0xf, spread_zone = w >> 20 & 3, smooth = w >> 22 & 1, flow_zone = (w >> 23 & 3) | (w >> 1 & 3) << 2;
    // The Key's name.
    char key_text[8];
    u32 k = 0;
    for (const char* r = (w >> 31 ? sharp_names : root_names)[hook_key < 12 ? hook_key : 0]; *r; ++r) key_text[k++] = *r;
    key_text[k] = 0;
    header(frame, 0, key_text);
    header(frame, 1, input.shown[1] == 6 ? (smooth ? "on" : "off") : scale_names[hook_scale < 35 ? hook_scale : 0]);
    header(frame, 2, input.shown[2] == 5 ? flow_names[flow_zone < 12 ? flow_zone : 0] : spread_names[spread_zone]);
    char to[8] = {'s', 'e', 'l', 'f', 0};
    if (target) { to[0] = 'T'; to[1] = 'r'; to[2] = 'k'; to[3] = ' '; to[4] = static_cast<char>('0' + target % 10); to[5] = 0; }
    header(frame, 3, input.shown[3] == 4 ? (locked ? "lead" : "chord") : to);
}
}
