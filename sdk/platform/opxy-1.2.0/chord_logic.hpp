// The Cherd machine's chord rules, pure and free of the platform so a host test can check every degree and scale.
// A chord is the notes above its root, in semitones. The diatonic modifiers stack scale steps, so they cannot leave the
// key; the override modifiers are fixed intervals and leave it on purpose.
#pragma once
#include <opxy/types.hpp>

namespace chord_logic {
using opxy::i32;
using opxy::u32;

enum Modifier : u32 { none, seventh, major, ninth, minor, add9, dom7, sus2, sus4, dim, add6, borrow, spice };
// The modifier each left-octave key picks, by position from the first key (F F# G G# A A# B C C# D D# E).
const u32 left_modifier[12] = {seventh, major, ninth, minor, add9, dom7, sus2, sus4, dim, add6, borrow, spice};

// Scales as semitones above the tonic, seven notes each. The Scale control picks one; 0 is off.
const u32 scales[7][7] = {{0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 9, 10}, {0, 2, 4, 5, 7, 9, 10},
                          {0, 2, 4, 6, 7, 9, 11}, {0, 1, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 8, 11}};
const u32 locrian[7] = {0, 1, 3, 5, 6, 8, 10};

// Chord names, as indexes into the display's list of names.
enum Name : u32 { n_major, n_minor, n_maj7, n_min7, n_dom7, n_add9, n_min9, n_maj9, n_sus2, n_sus4, n_dim, n_aug, n_six,
                  n_min6, n_nine, n_m7b5, n_dim7, n_minmaj7, n_minadd9 };

struct Chord { i32 above[5]; u32 count; u32 name; };

// The semitones above the root of the scale step n above `degree`.
inline i32 step(const u32* rows, u32 degree, u32 n) {
    const u32 i = degree + n;
    return static_cast<i32>(rows[i % 7] + 12 * (i / 7)) - static_cast<i32>(rows[degree]);
}

// The name of a chord from its notes above the root.
inline u32 name_of(const i32* above, u32 count) {
    i32 third = 0, fifth = 0, seventh_note = 0, sixth_or_augmented = 0;
    bool second = false, fourth = false, ninth_note = false;
    for (u32 i = 0; i < count; ++i) {
        const i32 o = above[i];
        if (o == 3 || o == 4) third = o;
        else if (o == 2) second = true;
        else if (o == 5) fourth = true;
        else if (o == 6 || o == 7) fifth = o;
        else if (o == 8 || o == 9) sixth_or_augmented = o;
        else if (o == 10 || o == 11) seventh_note = o;
        else if (o >= 13 && o <= 15) ninth_note = true;
    }
    if (!third) return second ? n_sus2 : fourth ? n_sus4 : n_major;
    bool six = false;
    if (sixth_or_augmented == 8 && !fifth) fifth = 8;   // a lone 8 is an augmented fifth
    else if (sixth_or_augmented) six = true;
    if (third == 3) {
        if (fifth == 6) return seventh_note == 10 ? n_m7b5 : (six && !seventh_note) ? n_dim7 : n_dim;
        if (seventh_note == 11) return n_minmaj7;
        if (seventh_note == 10) return ninth_note ? n_min9 : n_min7;
        if (six) return n_min6;
        return ninth_note ? n_minadd9 : n_minor;
    }
    if (fifth == 8) return n_aug;
    if (seventh_note == 11) return ninth_note ? n_maj9 : n_maj7;
    if (seventh_note == 10) return ninth_note ? n_nine : n_dom7;
    if (six) return n_six;
    return ninth_note ? n_add9 : n_major;
}

inline void put(Chord& c, i32 note) { c.above[c.count++] = note; }

// The chord for a root pitch class in a Key and Scale, with a modifier. A root in the scale gets its degree's chord; a root
// outside it is stacked on a major scale from itself, or on a locrian one for the passing notes (a semitone and a tritone
// above the key's tonic, and the leading tone), so the right hand alone gets a diminished or borrowed major chord there.
inline Chord make(u32 scale, u32 key, u32 root_class, u32 modifier) {
    Chord c = {};
    const u32 relative = (root_class + 12 - key) % 12;
    const u32* rows = nullptr;
    u32 degree = 0;
    if (scale >= 1 && scale <= 7)
        for (u32 d = 0; d < 7; ++d)
            if (scales[scale - 1][d] == relative) { rows = scales[scale - 1]; degree = d; break; }
    if (!rows) rows = scale != 0 && (relative == 1 || relative == 6 || relative == 11) ? locrian : scales[0];
    switch (modifier) {
        case major: put(c, 4); put(c, 7); break;
        case minor: put(c, 3); put(c, 7); break;
        case dom7: put(c, 4); put(c, 7); put(c, 10); break;
        case dim: put(c, 3); put(c, 6); break;
        case seventh: put(c, step(rows, degree, 2)); put(c, step(rows, degree, 4)); put(c, step(rows, degree, 6)); break;
        case ninth: put(c, step(rows, degree, 2)); put(c, step(rows, degree, 4)); put(c, step(rows, degree, 6));
                    put(c, step(rows, degree, 8)); break;
        case add9: put(c, step(rows, degree, 2)); put(c, step(rows, degree, 4)); put(c, step(rows, degree, 8)); break;
        case sus2: put(c, step(rows, degree, 1)); put(c, step(rows, degree, 4)); break;
        case sus4: put(c, step(rows, degree, 3)); put(c, step(rows, degree, 4)); break;
        case add6: put(c, step(rows, degree, 2)); put(c, step(rows, degree, 4)); put(c, step(rows, degree, 5)); break;
        case borrow: {   // the other quality of the same degree: the third flips between major and minor
            const i32 third = step(rows, degree, 2), fifth = step(rows, degree, 4);
            put(c, 7 - third);
            put(c, fifth == 6 ? 7 : fifth);
            break;
        }
        case spice: {    // a seventh chord, with the ninth too unless it would be a flat ninth or the fifth is diminished
            put(c, step(rows, degree, 2)); put(c, step(rows, degree, 4)); put(c, step(rows, degree, 6));
            const i32 ninth_step = step(rows, degree, 8);
            if (ninth_step != 13 && step(rows, degree, 4) != 6) put(c, ninth_step);
            break;
        }
        default: put(c, step(rows, degree, 2)); put(c, step(rows, degree, 4)); break;
    }
    c.name = name_of(c.above, c.count);
    return c;
}
}
