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
const u32 spice_position = 11;                              // the left key that picks Spice (E)

// The unit's note keys run F to E twice with a notch between the octaves: the left octave shows which modifier is held, the
// right octave which notes the chord plays (as the notes those keys sound). White keys in a bottom row, black above.
const i32 key_x = 52, white_step = 28, notch = 12, white_y = 196, black_y = 170;
const u32 white_position[7] = {0, 2, 4, 6, 7, 9, 11};      // key position within an octave (0 = F) of each white key
const u32 black_position[5] = {1, 3, 5, 8, 10};
const u32 black_after[5] = {0, 1, 2, 4, 5};                // the white key each black key sits to the right of
const u32 first_letter_dot = 24, letter_dots = 20, first_flat_dot = 44, flat_dots = 8, first_name_dot = 52, name_dots = 56;
const u32 first_background_dot = 108, background_columns = 16, background_rows = 6;
const i32 letter_pitch = 16, flat_pitch = 11, glyph_pitch = 9, letter_top = 36;     // the type is a third larger than it was
const i32 dot_scale = unit * 7 / 5;                                                // its dots are drawn at 1.4 times the artwork's
const i32 dot_diameter = 8, glyph_gap = 6;                                         // a dot as drawn, and the space between letters

// Root names, flats as on the Orchid; chord names in jazz notation, in the order of Name in chord_logic.hpp; the name shown
// for each modifier while its left key is held, by Modifier; scale names that fit the header.
const char* const root_names[12] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
// Fakebook symbols: ^ the triangle of a major seventh, - minor, o diminished, O half-diminished, + augmented.
const char* const names[20] = {"", "-", "^7", "-7", "7", "ADD9", "-9", "^9", "SUS2", "SUS4", "o", "+", "6", "-6", "9",
                               "O7", "o7", "-^7", "-ADD9", "7SUS4"};
const char* const modifier_names[13] = {"", "7TH", "MAJ", "9TH", "-", "ADD9", "7", "SUS2", "SUS4", "o", "ADD6", "~", "*"};
const u32 left_modifier[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};   // chord_logic::left_modifier, as numbers
const char* const scale_names[16] = {"off", "major", "minor", "dor", "mixo", "lyd", "phr", "loc", "harm", "mel", "phrD", "pent", "mpent", "blues", "whole", "dimin"};
const char* const flow_names[3] = {"off", "color", "jazz"};
const char* const spread_names[4] = {"close", "open", "wide", "bass"};

// Letters A to G in rows of 5 bits, top to bottom; and the flat.
const unsigned char letters[7][7] = {
    {0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11}, {0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e}, {0x0e, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0e},
    {0x1e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1e}, {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f}, {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10},
    {0x0e, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0e}};
// The dotted Che of Cherd, shown while there is nothing else to say.
const unsigned char che[7] = {0x11, 0x11, 0x11, 0x0f, 0x01, 0x01, 0x01};
const unsigned char flat[5] = {0x4, 0x4, 0x6, 0x5, 0x6};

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
        case 'S': return {{0x3, 0x4, 0x2, 0x1, 0x6}, 3};
        case 'T': return {{0x7, 0x2, 0x2, 0x2, 0x2}, 3};
        case 'U': return {{0x5, 0x5, 0x5, 0x5, 0x7}, 3};
        case 'b': return {{0x4, 0x4, 0x6, 0x5, 0x6}, 3};
        case '2': return {{0x6, 0x1, 0x2, 0x4, 0x7}, 3};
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

static inline i32 white_x(u32 index) { return key_x + static_cast<i32>(index) * white_step + (index >= 7 ? notch : 0); }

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
    u32 name = packed >> 16 & 0x1f;
    if (name > 19) name = 0;
    const u32 target = packed >> 21 & 0xf, held = packed >> 25 & 0x1f;   // held: the left key down, its position + 1
    const bool sounding = packed >> 30 & 1;                               // a right-hand key is down
    const bool chord = mask != 0;                                         // nothing to name before the first chord

    // Spice held in the left hand: the whole background comes alive. Time runs only while it is held, and not at all with reduced
    // motion. The chord name pops in over it, in a third of a second, when a right-hand key joins.
    const bool spice = held == spice_position + 1;
    const i32 step = input.elapsed < 0 ? 0 : input.elapsed > 64 ? 64 : input.elapsed;
    if (spice && !input.reduced_motion) state.clock += static_cast<u32>(step);
    if (sounding) state.fill = state.fill + static_cast<u32>(step) > 1024 ? 1024 : state.fill + static_cast<u32>(step);
    else state.fill = 0;
    const u32 spice_phase = state.clock >> 6;                             // about 16 steps a second
    const i32 fill_scale = dot_scale / 4 + static_cast<i32>(static_cast<u32>(dot_scale) * 3 / 4 * (state.fill > 340 ? 340 : state.fill) / 340);

    // The background: a grid of dots that ripples through the seven colors while Spice is held, and is gone otherwise.
    for (u32 row = 0; row < background_rows; ++row)
        for (u32 column = 0; column < background_columns; ++column) {
            const u32 node = first_background_dot + row * background_columns + column;
            if (!spice) { hide(frame, node); continue; }
            const u32 wave = spice_phase + column + row * 2;
            const i32 pulse = triangle(spice_phase * 256 + column * 300 + row * 500);           // -1024..1024
            place(frame, node, (26 + static_cast<i32>(column) * 28) * unit, (36 + static_cast<i32>(row) * 18) * unit,
                  unit / 2 + (pulse + 1024) * unit / 2 / 2048 * 2, spice_first + wave % spice_colors, fill_and_stroke);
        }

    // The keyboard. Position j (0 = F) sounds pitch class (5 + j) % 12. Under Spice its lit keys take the colors and pulse too.
    for (u32 octave = 0; octave < 2; ++octave) {
        for (u32 w = 0; w < 7; ++w) {
            const u32 j = white_position[w], pc = (5 + j) % 12;
            u32 shade = unlit;
            if (octave == 0) { if (held == j + 1) shade = strong; }
            else if (chord && mask >> ((pc + 12 - root) % 12) & 1) shade = pc == root ? strong : tone_shade;
            i32 size = unit;
            if (spice && shade != unlit) {
                shade = spice_first + (spice_phase + j) % spice_colors;
                size = unit + triangle((spice_phase + j) * 256) * unit / 8 / 1024 + unit / 8;
            }
            place(frame, octave * 7 + w, white_x(octave * 7 + w) * unit, white_y * unit, size, shade, fill_and_stroke);
        }
        for (u32 b = 0; b < 5; ++b) {
            const u32 j = black_position[b], pc = (5 + j) % 12;
            u32 shade = unlit;
            if (octave == 0) { if (held == j + 1) shade = strong; }
            else if (chord && mask >> ((pc + 12 - root) % 12) & 1) shade = pc == root ? strong : tone_shade;
            i32 size = unit;
            if (spice && shade != unlit) {
                shade = spice_first + (spice_phase + j) % spice_colors;
                size = unit + triangle((spice_phase + j) * 256) * unit / 8 / 1024 + unit / 8;
            }
            place(frame, 14 + octave * 5 + b, (white_x(octave * 7 + black_after[b]) + white_step / 2) * unit, black_y * unit, size, shade,
                  fill_and_stroke);
        }
    }

    // The chord's name, centred, in dots: the root letter large, a flat and the name raised beside it. While a right-hand key is
    // down it is the chord being played, and under Spice it fills in over the animation. A modifier held with no right-hand key
    // down shows alone, as a preview, in plain white, unless it is Spice, whose preview is the animation itself.
    const bool preview = held >= 1 && held <= 12 && !sounding && !spice;
    const bool nothing = (!chord || (spice && !sounding)) && !preview;
    const char* label = preview ? modifier_names[left_modifier[held - 1]] : names[name];
    const bool show_root = chord && !preview && !nothing, has_flat = show_root && root_names[root][1] == 'b';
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
        if (show_root) {
            park(frame, first_letter_dot, letter_dots,
                 glyph(frame, first_letter_dot, letter_dots, 0, letters[root_names[root][0] - 'A'], 7, 5, x, letter_top, letter_pitch, fill_scale));
            x += letter_width;
        } else {
            park(frame, first_letter_dot, letter_dots, 0);
        }
        if (has_flat) {
            x += glyph_gap;
            park(frame, first_flat_dot, flat_dots, glyph(frame, first_flat_dot, flat_dots, 0, flat, 5, 3, x, letter_top, flat_pitch, fill_scale));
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

    // Under the knobs, from what the hook itself reads, so the screen cannot disagree with the chords: the Key's note name, the
    // Scale's name (or Smooth's state while that encoder shows Smooth), the Spread zone and the Target track.
    const u32 w = input.note_serial;
    const u32 hook_scale = w & 0xf, hook_key = w >> 4 & 0xf, spread_zone = w >> 20 & 3, smooth = w >> 22 & 1, flow_zone = w >> 23 & 3;
    header(frame, 0, root_names[hook_key < 12 ? hook_key : 0]);
    header(frame, 1, input.shown[1] == 6 ? (smooth ? "on" : "off") : scale_names[hook_scale]);
    header(frame, 2, input.shown[2] == 5 ? flow_names[flow_zone < 3 ? flow_zone : 0] : spread_names[spread_zone]);
    char to[8] = {'h', 'e', 'r', 'e', 0};
    if (target) { to[0] = 'T'; to[1] = 'r'; to[2] = 'k'; to[3] = ' '; to[4] = static_cast<char>('0' + target % 10); to[5] = 0; }
    header(frame, 3, to);
}
}
