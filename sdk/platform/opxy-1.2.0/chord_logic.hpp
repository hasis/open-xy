// The Cherd machine's chord rules, pure and free of the platform so a host test can check every degree and scale.
// A chord is the notes above its root, in semitones. The diatonic modifiers stack scale steps, so they cannot leave the
// key; the override modifiers are fixed intervals and leave it on purpose. Flow looks at the previous chord to color the
// next. Voicing turns a chord into pitches, spread out and led smoothly from the last one.
#pragma once
#include <opxy/types.hpp>

namespace chord_logic {
using opxy::i32;
using opxy::u32;

enum Modifier : u32 { none, seventh, major, ninth, minor, add9, dom7, sus2, sus4, dim, add6, borrow, spice };
// The modifier each left-octave key picks, by position from the first key (F F# G G# A A# B C C# D D# E).
const u32 left_modifier[12] = {seventh, major, ninth, minor, add9, dom7, sus2, sus4, dim, add6, borrow, spice};

// Scales as semitones above the tonic. The Scale control's zone 0 is off, zones 1.. are these: major, minor, dorian, mixolydian,
// lydian, phrygian, locrian, harmonic minor, melodic minor, phrygian dominant, major and minor pentatonic, blues, whole tone and
// the whole-half diminished scale.
struct Scale { u32 size; u32 rows[8]; };
const u32 scale_count = 15;
const Scale scales[scale_count] = {
    {7, {0, 2, 4, 5, 7, 9, 11}}, {7, {0, 2, 3, 5, 7, 8, 10}}, {7, {0, 2, 3, 5, 7, 9, 10}}, {7, {0, 2, 4, 5, 7, 9, 10}},
    {7, {0, 2, 4, 6, 7, 9, 11}}, {7, {0, 1, 3, 5, 7, 8, 10}}, {7, {0, 1, 3, 5, 6, 8, 10}}, {7, {0, 2, 3, 5, 7, 8, 11}},
    {7, {0, 2, 3, 5, 7, 9, 11}}, {7, {0, 1, 4, 5, 7, 8, 10}}, {5, {0, 2, 4, 7, 9}},       {5, {0, 3, 5, 7, 10}},
    {6, {0, 3, 5, 6, 7, 10}},    {6, {0, 2, 4, 6, 8, 10}},    {8, {0, 2, 3, 5, 6, 8, 9, 11}}};
const u32 major_scale = 0, locrian_scale = 6;   // indexes into scales, for roots outside the chosen one

// Chord names, as indexes into the display's list of names.
enum Name : u32 { n_major, n_minor, n_maj7, n_min7, n_dom7, n_add9, n_min9, n_maj9, n_sus2, n_sus4, n_dim, n_aug, n_six,
                  n_min6, n_nine, n_m7b5, n_dim7, n_minmaj7, n_minadd9 };

struct Chord { i32 above[5]; u32 count; u32 name; };

// The semitones above the root of the scale step n above `degree`.
inline i32 step(const Scale& scale, u32 degree, u32 n) {
    const u32 i = degree + n;
    return static_cast<i32>(scale.rows[i % scale.size] + 12 * (i / scale.size)) - static_cast<i32>(scale.rows[degree]);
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

inline void put(Chord& c, i32 note) { if (c.count < 5) c.above[c.count++] = note; }
inline bool has(const Chord& c, i32 note) {
    for (u32 i = 0; i < c.count; ++i) if (c.above[i] == note) return true;
    return false;
}

// The chord for a root pitch class in a Key and a Scale zone (0 off), with a modifier. A root in the scale gets its degree's
// chord; a root outside it is stacked on a major scale from itself, or on a locrian one for the passing notes (a semitone and a
// tritone above the key's tonic, and the leading tone), so the right hand alone gets a diminished or borrowed major chord there.
// With no modifier, Flow (0 off, 1 color, 2 jazz) colors the chord from where the last one came: previous_root is its pitch
// class, 12 for none.
//   Flow 1: the chord on the key's fifth, when major, takes its flat seventh; a chord a fifth below the last one's root (a
//           resolution) takes its seventh.
//   Flow 2: every chord is a seventh chord with the ninth where it is not a flat ninth; passing diminished chords become
//           diminished sevenths and borrowed major chords dominant sevenths.
inline Chord make(u32 scale_zone, u32 key, u32 root_class, u32 modifier, u32 flow = 0, u32 previous_root = 12) {
    Chord c = {};
    const u32 relative = (root_class + 12 - key) % 12;
    const Scale* scale = nullptr;
    u32 degree = 0;
    if (scale_zone >= 1 && scale_zone <= scale_count)
        for (u32 d = 0; d < scales[scale_zone - 1].size; ++d)
            if (scales[scale_zone - 1].rows[d] == relative) { scale = &scales[scale_zone - 1]; degree = d; break; }
    const bool in_scale = scale != nullptr;
    const bool passing = scale_zone != 0 && !in_scale && (relative == 1 || relative == 6 || relative == 11);
    if (!scale) scale = &scales[passing ? locrian_scale : major_scale];
    switch (modifier) {
        case major: put(c, 4); put(c, 7); break;
        case minor: put(c, 3); put(c, 7); break;
        case dom7: put(c, 4); put(c, 7); put(c, 10); break;
        case dim: put(c, 3); put(c, 6); break;
        case seventh: put(c, step(*scale, degree, 2)); put(c, step(*scale, degree, 4)); put(c, step(*scale, degree, 6)); break;
        case ninth: put(c, step(*scale, degree, 2)); put(c, step(*scale, degree, 4)); put(c, step(*scale, degree, 6));
                    put(c, step(*scale, degree, 8)); break;
        case add9: put(c, step(*scale, degree, 2)); put(c, step(*scale, degree, 4)); put(c, step(*scale, degree, 8)); break;
        case sus2: put(c, step(*scale, degree, 1)); put(c, step(*scale, degree, 4)); break;
        case sus4: put(c, step(*scale, degree, 3)); put(c, step(*scale, degree, 4)); break;
        case add6: put(c, step(*scale, degree, 2)); put(c, step(*scale, degree, 4)); put(c, step(*scale, degree, 5)); break;
        case borrow: {   // the other quality of the same degree: the third flips between major and minor
            const i32 third = step(*scale, degree, 2), fifth = step(*scale, degree, 4);
            put(c, 7 - third);
            put(c, fifth == 6 ? 7 : fifth);
            break;
        }
        case spice: {    // a seventh chord, with the ninth too unless it would be a flat ninth or the fifth is diminished
            put(c, step(*scale, degree, 2)); put(c, step(*scale, degree, 4)); put(c, step(*scale, degree, 6));
            const i32 ninth_step = step(*scale, degree, 8);
            if (ninth_step != 13 && step(*scale, degree, 4) != 6) put(c, ninth_step);
            break;
        }
        default: {
            put(c, step(*scale, degree, 2)); put(c, step(*scale, degree, 4));
            if (flow == 2) {
                const i32 seventh_step = step(*scale, degree, 6), ninth_step = step(*scale, degree, 8);
                if (in_scale || !scale_zone) {
                    put(c, seventh_step);
                    if (ninth_step != 13 && step(*scale, degree, 4) != 6) put(c, ninth_step);
                } else if (passing) {
                    put(c, 9);        // a diminished seventh
                } else {
                    put(c, 10);       // a borrowed major chord becomes a dominant seventh
                }
            } else if (flow == 1) {
                const bool major_triad = has(c, 4) && has(c, 7);
                const bool fifth_below_last = previous_root < 12 && (previous_root + 12 - root_class) % 12 == 7;
                if (in_scale && relative == 7 && major_triad) put(c, 10);
                else if (fifth_below_last) put(c, in_scale ? step(*scale, degree, 6) : 11);
            }
            break;
        }
    }
    c.name = name_of(c.above, c.count);
    return c;
}

// The notes a chord plays, as pitches: the root first, then the chord's notes, then Spread's and Smooth's changes.
struct Voicing { i32 note[8]; u32 count; };

inline i32 distance(i32 a, i32 b) { return a < b ? b - a : a - b; }

// How far a set of notes is from the last chord's, voice by voice when there are as many, otherwise each note to its nearest.
inline i32 leading_cost(const i32* notes, u32 n, const i32* previous, u32 previous_count) {
    i32 cost = 0;
    if (n == previous_count) {
        for (u32 i = 0; i < n; ++i) cost += distance(notes[i], previous[i]);
        return cost;
    }
    for (u32 i = 0; i < n; ++i) {
        i32 nearest = 1000;
        for (u32 j = 0; j < previous_count; ++j) if (distance(notes[i], previous[j]) < nearest) nearest = distance(notes[i], previous[j]);
        cost += nearest;
    }
    const i32 gap = static_cast<i32>(n > previous_count ? n - previous_count : previous_count - n);
    return cost + 2 * gap;
}

inline void sort_up(i32* tones, u32 n) {
    for (u32 i = 1; i < n; ++i)
        for (u32 j = i; j > 0 && tones[j - 1] > tones[j]; --j) { const i32 t = tones[j]; tones[j] = tones[j - 1]; tones[j - 1] = t; }
}

// root_note is the key's pitch. spread is 0 close, 1 lifts the fifth an octave, 2 lifts the third and fifth, 3 also adds a bass
// an octave under the lowest note. With smooth set, and a previous chord (its pitches, ascending), the chord is inverted and
// moved by octaves to sit nearest it, voice by voice, so chords change by steps. Pitches outside 0..127 are left out.
inline Voicing voice(i32 root_note, const Chord& chord, u32 spread, bool smooth, const i32* previous, u32 previous_count) {
    i32 tones[7];
    u32 n = 0;
    tones[n++] = 0;
    for (u32 i = 0; i < chord.count && n < 6; ++i) tones[n++] = chord.above[i];
    if (smooth && previous_count) {
        i32 best[7];
        i32 best_cost = 1 << 30;
        for (u32 k = 0; k < n; ++k)
            for (i32 shift = -12; shift <= 12; shift += 12) {
                i32 candidate[7], notes[7];
                for (u32 i = 0; i < n; ++i) {
                    candidate[i] = tones[i] + (i < k ? 12 : 0) + shift;
                    notes[i] = root_note + candidate[i];
                }
                sort_up(notes, n);
                const i32 cost = leading_cost(notes, n, previous, previous_count);
                if (cost < best_cost) {
                    best_cost = cost;
                    for (u32 i = 0; i < n; ++i) best[i] = candidate[i];
                }
            }
        for (u32 i = 0; i < n; ++i) tones[i] = best[i];
    }
    sort_up(tones, n);
    if (spread >= 1 && n >= 3) tones[2] += 12;
    if (spread >= 2 && n >= 2) tones[1] += 12;
    sort_up(tones, n);
    if (spread >= 3) { for (u32 i = n; i > 0; --i) tones[i] = tones[i - 1]; tones[0] = tones[1] - 12; ++n; }
    Voicing v = {};
    for (u32 i = 0; i < n; ++i) {
        const i32 pitch = root_note + tones[i];
        if (pitch >= 0 && pitch <= 127) v.note[v.count++] = pitch;
    }
    return v;
}
}
