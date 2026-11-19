// The Cherd machine's chord rules, pure and free of the platform so a host test can check every degree and scale.
// A chord is the notes above its root, in semitones. The diatonic modifiers stack scale steps, so they cannot leave the
// key; the override modifiers are fixed intervals and leave it on purpose. Flow looks at the previous chord to color the
// next. Voicing turns a chord into pitches, spread out and led smoothly from the last one.
#pragma once
#include <opxy/types.hpp>

namespace chord_logic {
using opxy::i32;
using opxy::u32;

enum Modifier : u32 { none, seventh, major, ninth, minor, add9, dom7, sus2, sus4, dim, add6, alt, spice, power, six9, maj7s11, dom7b9 };   // power onwards: genres only, no left key
// The modifier each left-octave key picks, by position from the first key (F F# G G# A A# B C C# D D# E).
const u32 left_modifier[12] = {add6, dim, sus2, minor, sus4, major, add9, ninth, alt, seventh, dom7, spice};
// Held together, the left keys add up: a quality (the triad's base) is one key, the latest held; an extension adds notes and any number
// of them can be down.
static inline bool is_quality(u32 m) { return m == major || m == minor || m == dim || m == sus2 || m == sus4; }
// The extensions among the left keys down (bit per key, from the first), as a mask of Modifier bits.
static inline u32 extensions_of(u32 down) {
    u32 e = 0;
    for (u32 k = 0; k < 12; ++k) if ((down >> k & 1) && !is_quality(left_modifier[k])) e |= 1u << left_modifier[k];
    return e;
}
// 1 + the position of the highest quality key down, 0 for none: who takes over when the latest quality key comes up.
static inline u32 quality_key_of(u32 down) {
    u32 found = 0;
    for (u32 k = 0; k < 12; ++k) if ((down >> k & 1) && is_quality(left_modifier[k])) found = k + 1;
    return found;
}

// The Flow control is a genre picker: off, then color and jazz (which colour each chord by where it came from, in make below), then
// genres that dress every chord with a flavour of their own. A genre is the modifier a root gets by its job in the key (one, two, three,
// four, five, six, seven: by its distance from the tonic, so any scale has them): the scale says which notes are in, the genre what to do
// with them. A genre may add colour from outside the scale on purpose (blues, monk, django); the others stay in it. With Scale off a genre plays in
// its own home scale.
const u32 flow_zones = 12;   // 0 off, 1 color, 2 jazz, then the genres below, in order (new ones go last: saved indices stay put)
const u32 first_genre = 3;
const u32 genres[flow_zones - first_genre][7] = {
    {add9, none, none, add9, none, none, none},                        // pop: open triads with a ninth on the one and the four
    {seventh, seventh, seventh, seventh, seventh, seventh, none},      // soul: a seventh chord on every degree
    {ninth, ninth, seventh, ninth, sus4, ninth, seventh},              // gospel: ninths, and the five suspended
    {add6, seventh, seventh, add6, ninth, seventh, seventh},           // bossa: sixths on the one and four, a ninth on the five
    {add9, sus2, sus2, add9, sus4, sus2, none},                        // ambient: suspended and open
    {dom7, none, none, dom7, dom7, none, none},                        // blues: dominant sevenths on the one, four and five
    {power, none, none, power, power, none, none},                     // rock: power chords on the one, four and five, triads on the rest
    {six9, ninth, seventh, maj7s11, dom7b9, dom7b9, seventh},          // monk: a six-nine one, a major seventh sharp eleven four, flat nines on the dominants
    {six9, seventh, seventh, six9, dom7, dom7, seventh}};              // django: six-nine (minor six) on the one and four, plain dominants on the five and six
const u32 home_zone[flow_zones - first_genre] = {1, 3, 1, 1, 5, 1, 4, 1, 8};   // scale zones: pop major, soul dorian, gospel major, bossa major, ambient lydian, blues major, rock mixolydian, monk major, django harmonic minor
// Django (gypsy jazz; Meader/Nolan, Gypsy Jazz Songbook vol 1): the tonic is a six chord, never a seventh (G6/9, Am6); the minor four is a minor
// six (Dm6 in A minor); the dominants are plain sevenths (E7, A7). Roots outside the key are dominant sevenths leading in (Bb7 E7 Am,
// Eb7 D7 Gm6) and passing ones diminished sevenths (G, Bbdim, Am7), both in make below.
const u32 django_flow = 11;
static inline u32 flow_zone_of(i32 value) { return value < 0 ? 0 : ((static_cast<u32>(value) >> 16) * flow_zones) >> 15; }

// Lead mode: the whole keyboard plays single notes locked to the scale, for lead lines. Its 14 white keys are scale degrees, the key under C
// always the tonic, so the finger pattern is the same in every Key and with Key C and a major scale it is exactly the white keys. Each black key
// plays the chromatic note a semitone over the white key below it (the same note when the next degree is only a semitone up).
// The place of a key among the white keys, 0..13 from the first key (an F), or -1 for a black key.
static inline i32 white_index(u32 position) {
    static const i32 within[12] = {0, -1, 1, -1, 2, -1, 3, 4, -1, 5, -1, 6};
    return position < 24 && within[position % 12] >= 0 ? static_cast<i32>(position / 12) * 7 + within[position % 12] : -1;
}

// Scales as semitones above the tonic. The Scale control's zone 0 is off, zones 1.. are these: major, minor, dorian, mixolydian,
// lydian, phrygian, locrian, harmonic minor, melodic minor, phrygian dominant, major and minor pentatonic, blues, whole tone,
// the whole-half diminished scale, then major blues, harmonic major, lydian dominant, altered, the half-whole diminished scale,
// hungarian minor, double harmonic, hirajoshi, in sen, iwato, kumoi, nikriz, then three bebop scales (dominant, major, dorian), lydian augmented, mixolydian b6, locrian #2 and dorian b2.
struct Scale { u32 size; u32 rows[8]; };
const u32 scale_count = 34;
const Scale scales[scale_count] = {
    {7, {0, 2, 4, 5, 7, 9, 11}}, {7, {0, 2, 3, 5, 7, 8, 10}}, {7, {0, 2, 3, 5, 7, 9, 10}}, {7, {0, 2, 4, 5, 7, 9, 10}},
    {7, {0, 2, 4, 6, 7, 9, 11}}, {7, {0, 1, 3, 5, 7, 8, 10}}, {7, {0, 1, 3, 5, 6, 8, 10}}, {7, {0, 2, 3, 5, 7, 8, 11}},
    {7, {0, 2, 3, 5, 7, 9, 11}}, {7, {0, 1, 4, 5, 7, 8, 10}}, {5, {0, 2, 4, 7, 9}},       {5, {0, 3, 5, 7, 10}},
    {6, {0, 3, 5, 6, 7, 10}},    {6, {0, 2, 4, 6, 8, 10}},    {8, {0, 2, 3, 5, 6, 8, 9, 11}},
    {6, {0, 2, 3, 4, 7, 9}},     {7, {0, 2, 4, 5, 7, 8, 11}}, {7, {0, 2, 4, 6, 7, 9, 10}}, {7, {0, 1, 3, 4, 6, 8, 10}},
    {8, {0, 1, 3, 4, 6, 7, 9, 10}}, {7, {0, 2, 3, 6, 7, 8, 11}}, {7, {0, 1, 4, 5, 7, 8, 11}}, {5, {0, 2, 3, 7, 8}},
    {5, {0, 1, 5, 7, 10}},       {5, {0, 1, 5, 6, 10}},       {5, {0, 2, 3, 7, 9}},
    {7, {0, 2, 3, 6, 7, 9, 10}},
    {8, {0, 2, 4, 5, 7, 9, 10, 11}},
    {8, {0, 2, 4, 5, 7, 8, 9, 11}},
    {8, {0, 2, 3, 4, 5, 7, 9, 10}},
    {7, {0, 2, 4, 6, 8, 9, 11}},
    {7, {0, 2, 4, 5, 7, 8, 10}},
    {7, {0, 2, 3, 5, 6, 8, 10}},
    {7, {0, 1, 3, 5, 7, 9, 10}}};
// The Scale control's zones: off and the scales.
const u32 scale_zones = scale_count + 1;
static inline u32 scale_zone_of(i32 value) { return value < 0 ? 0 : ((static_cast<u32>(value) >> 16) * scale_zones) >> 15; }
const u32 major_scale = 0, locrian_scale = 6, blues_scale = 12, harmonic_minor_scale = 7;   // indexes into scales, for roots outside the chosen one

// Chord names, as indexes into the display's list of names.
enum Name : u32 { n_major, n_minor, n_maj7, n_min7, n_dom7, n_add9, n_min9, n_maj9, n_sus2, n_sus4, n_dim, n_aug, n_six,
                  n_min6, n_nine, n_m7b5, n_dim7, n_minmaj7, n_minadd9, n_sus4_7, n_maj7s5, n_b5, n_7b5, n_sus2b5, n_6sus4, n_thirteen, n_maj13, n_min11, n_power, n_six9, n_maj7s11, n_7b9,
                  n_7s9, n_7s5, n_7s11, n_7alt, n_7s5s9, n_7b5s9, n_7b9s11, n_7s5b9 };   // the last eight are the altered dominants (Alt)

struct Chord { i32 above[5]; u32 count; u32 name; };

// The semitones above the root of the scale step n above `degree`.
static inline i32 step(const Scale& scale, u32 degree, u32 n) {
    const u32 i = degree + n;
    return static_cast<i32>(scale.rows[i % scale.size] + 12 * (i / scale.size)) - static_cast<i32>(scale.rows[degree]);
}

// The name of a chord from its notes above the root.
static inline u32 name_of(const i32* above, u32 count) {
    i32 third = 0, fifth = 0, seventh_note = 0, sixth_or_augmented = 0;
    bool second = false, fourth = false, ninth_note = false, flat_ninth = false, sharp_ninth = false, sharp_eleventh = false, eleventh_note = false, thirteenth_note = false;
    for (u32 i = 0; i < count; ++i) {
        const i32 o = above[i];
        if (o == 3 || o == 4) third = o;
        else if (o == 2) second = true;
        else if (o == 5) fourth = true;
        else if (o == 6 || o == 7) fifth = o;
        else if (o == 8 || o == 9) sixth_or_augmented = o;
        else if (o == 10 || o == 11) seventh_note = o;
        else if (o == 13 || o == 14) { ninth_note = true; flat_ninth = o == 13; }
        else if (o == 15) sharp_ninth = true;
        else if (o == 17) eleventh_note = true;
        else if (o == 18) sharp_eleventh = true;
        else if (o == 20) sixth_or_augmented = 8;   // the flat thirteenth is the sharp fifth
        else if (o == 21) thirteenth_note = true;
    }
    if (!third && !second && !fourth && fifth == 7 && count == 1) return n_power;   // a root and a fifth
    if (!third) return second ? (fifth == 6 ? n_sus2b5 : n_sus2) : fourth ? (seventh_note == 10 ? n_sus4_7 : sixth_or_augmented == 9 && !fifth ? n_6sus4 : n_sus4) : n_major;
    bool six = false;
    if (sixth_or_augmented == 8 && !fifth) fifth = 8;   // a lone 8 is an augmented fifth
    else if (sixth_or_augmented) six = true;
    if (third == 3) {
        if (fifth == 6) return seventh_note == 10 ? n_m7b5 : (six && !seventh_note) ? n_dim7 : n_dim;
        if (seventh_note == 11) return n_minmaj7;
        if (seventh_note == 10) return ninth_note && eleventh_note ? n_min11 : ninth_note ? n_min9 : n_min7;
        if (six) return n_min6;
        return ninth_note ? n_minadd9 : n_minor;
    }
    if (seventh_note == 10) {   // a dominant seventh: its alterations name it
        const bool s5 = fifth == 8, b5 = fifth == 6;
        if (flat_ninth && (sharp_ninth || b5)) return n_7alt;
        if (flat_ninth && s5) return n_7s5b9;
        if (flat_ninth && sharp_eleventh) return n_7b9s11;
        if (sharp_ninth && s5) return n_7s5s9;
        if (sharp_ninth && b5) return n_7b5s9;
        if (flat_ninth && !thirteenth_note) return n_7b9;
        if (sharp_ninth) return n_7s9;
        if (s5) return n_7s5;
        if (sharp_eleventh && !b5) return n_7s11;
    }
    if (fifth == 8) return seventh_note == 11 ? n_maj7s5 : n_aug;
    if (fifth == 6) return seventh_note == 10 ? n_7b5 : n_b5;
    if (seventh_note == 11 && sharp_eleventh) return n_maj7s11;
    if (seventh_note == 10 && flat_ninth && !thirteenth_note) return n_7b9;
    if (seventh_note == 11) return ninth_note && thirteenth_note ? n_maj13 : ninth_note ? n_maj9 : n_maj7;
    if (seventh_note == 10) return ninth_note && thirteenth_note ? n_thirteen : ninth_note ? n_nine : n_dom7;
    if (six) return ninth_note && !flat_ninth ? n_six9 : n_six;
    return ninth_note ? n_add9 : n_major;
}

static inline bool has(const Chord& c, i32 note) {
    for (u32 i = 0; i < c.count; ++i) if (c.above[i] == note) return true;
    return false;
}
// Adds a note above the root, unless it doubles the root or a note already there at another octave.
static inline void put(Chord& c, i32 note) {
    if (c.count >= 5 || note <= 0 || note % 12 == 0) return;
    for (u32 i = 0; i < c.count; ++i) if (c.above[i] % 12 == note % 12) return;
    c.above[c.count++] = note;
}

// The seventh (n = 6) and ninth (n = 8) above a degree. Seven-note scales stack steps; the others have no such thirds, so the note
// is found by its distance from the root: a seventh is 10 or 11 semitones above it, a ninth 14 or 15 (a flat ninth, 13, is an
// avoid note and left out), an eleventh 17 or 18 and a thirteenth 20 or 21. 0 means there is none.
static inline i32 tone(const Scale& scale, u32 degree, u32 n) {
    i32 found = 0;
    if (scale.size == 7 || (n != 6 && n != 8 && n != 10 && n != 12)) found = step(scale, degree, n);
    else {
        const i32 low = n == 6 ? 9 : n == 8 ? 13 : n == 10 ? 17 : 20, high = n == 6 ? 11 : n == 8 ? 15 : n == 10 ? 18 : 21;
        for (u32 k = 1; k <= 2 * scale.size; ++k) {
            const i32 o = step(scale, degree, k);
            if (o >= low && o <= high) { found = o; break; }
            if (o > high) break;
        }
    }
    return n == 8 && found == 13 ? 0 : found;
}

// The third and fifth above a degree. Seven-note scales stack steps; the others (pentatonics, whole tone, ...) have no such thirds, so
// they take the major or minor third and the perfect fifth when the scale has them (C major pentatonic's tonic is C E G, not C E A),
// and fall back to the steps.
static inline bool has_above(const Scale& scale, u32 degree, u32 interval) {
    for (u32 i = 0; i < scale.size; ++i) if (scale.rows[i] == (scale.rows[degree] + interval) % 12) return true;
    return false;
}
static inline i32 third_at(const Scale& scale, u32 degree) {
    if (scale.size == 7) return step(scale, degree, 2);
    return has_above(scale, degree, 4) ? 4 : has_above(scale, degree, 3) ? 3 : step(scale, degree, 2);
}
static inline i32 fifth_at(const Scale& scale, u32 degree) {
    if (scale.size == 7) return step(scale, degree, 4);
    return has_above(scale, degree, 7) ? 7 : step(scale, degree, 4);
}

// What a name means, as pitch classes above the root (bit n for n semitones).
static inline u32 name_notes(u32 name) {
    switch (name) {
        case n_major: return 0x091;   case n_minor: return 0x089;   case n_maj7: return 0x891;   case n_min7: return 0x489;
        case n_dom7: return 0x491;    case n_add9: return 0x095;    case n_min9: return 0x48d;   case n_maj9: return 0x895 | 0x4;
        case n_sus2: return 0x085;    case n_sus4: return 0x0a1;    case n_dim: return 0x049;    case n_aug: return 0x111;
        case n_six: return 0x291;     case n_min6: return 0x289;    case n_nine: return 0x495 | 0x0;  case n_m7b5: return 0x449;
        case n_dim7: return 0x249;    case n_minmaj7: return 0x889; case n_minadd9: return 0x08d; case n_sus4_7: return 0x4a1;
        case n_maj7s5: return 0x911;  case n_b5: return 0x051;      case n_7b5: return 0x451;     case n_sus2b5: return 0x045;  case n_6sus4: return 0x221;
        case n_thirteen: return 0x615 | 0x80; case n_maj13: return 0xa15 | 0x80; case n_min11: return 0x42d | 0x80; case n_power: return 0x81;
        case n_six9: return 0x295; case n_maj7s11: return 0x8d1; case n_7b9: return 0x493;
        case n_7s9: return 0x499;   case n_7s5: return 0x511;   case n_7s11: return 0x4d1;  case n_7alt: return 0x5db;
        case n_7s5s9: return 0x519; case n_7b5s9: return 0x459; case n_7b9s11: return 0x4d3; case n_7s5b9: return 0x513;
        default: return 1;
    }
}
static inline u32 chord_notes(const Chord& c) {
    u32 m = 1;
    for (u32 i = 0; i < c.count; ++i) m |= 1u << ((c.above[i] % 12 + 12) % 12);
    return m;
}
static inline u32 chord_notes_of(const i32* above, u32 count) {
    u32 m = 1;
    for (u32 i = 0; i < count; ++i) m |= 1u << ((above[i] % 12 + 12) % 12);
    return m;
}
// Names the chord, dropping its highest note while the name does not describe every note, so the screen never names a chord wrongly.
// A chord that still has no name falls back to the best-named pair of the scale's own notes above its root (a third and a fifth when
// the scale has them, else a suspension) and only then to the nearest plain chord.
static inline void settle(Chord& c, const Scale* scale = nullptr, u32 degree = 0) {
    const Chord stacked = c;
    c.name = name_of(c.above, c.count);
    while (c.count > 2 && (chord_notes(c) & ~name_notes(c.name))) { --c.count; c.name = name_of(c.above, c.count); }
    if (!(chord_notes(c) & ~name_notes(c.name))) return;
    if (scale) {
        i32 best_pair[2] = {0, 0};
        u32 best_name = 0, best_score = 0;
        i32 tones[16];
        u32 n = 0;
        for (u32 k = 1; k <= scale->size && n < 16; ++k) tones[n++] = step(*scale, degree, k);   // the scale's notes above the root
        for (u32 i = 0; i < n; ++i)
            for (u32 j = i + 1; j < n; ++j) {
                const i32 pair[2] = {tones[i], tones[j]};
                if (pair[0] > 11 || pair[1] > 11) continue;
                const u32 name = name_of(pair, 2);
                if (chord_notes_of(pair, 2) & ~name_notes(name)) continue;
                // A major or minor triad, then a diminished or augmented one, then a suspension; the lowest notes win a tie.
                const u32 score = name == n_major || name == n_minor ? 4 : name == n_dim || name == n_aug ? 3 : 2;
                if (score > best_score) { best_score = score; best_pair[0] = pair[0]; best_pair[1] = pair[1]; best_name = name; }
            }
        if (best_score) {
            c = stacked;
            c.above[0] = best_pair[0]; c.above[1] = best_pair[1]; c.count = 2; c.name = best_name;
            return;
        }
    }
    const i32 first = stacked.above[0];   // still no name: the nearest plain chord, by its first note
    c.above[0] = first == 5 || first == 2 || first == 3 ? first : 4;
    c.above[1] = 7;
    c.count = 2;
    c.name = name_of(c.above, c.count);
}

// The scale zone in play: the chosen one, or with Scale off and a genre on, the genre's home scale.
static inline u32 effective_zone(u32 scale_zone, u32 flow) {
    return !scale_zone && flow >= first_genre && flow < flow_zones ? home_zone[flow - first_genre] : scale_zone;
}
static inline bool has_pitch(const Scale& s, u32 pitch_class) {
    for (u32 i = 0; i < s.size; ++i) if (s.rows[i] == pitch_class) return true;
    return false;
}
// What a root does in the key by its distance from the tonic: 0 the one, 1 two, 2 three, 3 four, 4 five, 5 six, 6 seven.
static inline u32 job_of(u32 relative) { static const unsigned char jobs[12] = {0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6}; return jobs[relative]; }
// The modifier the genre in play gives a root: none with no genre, outside the scale, or for a power chord whose perfect fifth is not in the key.
static inline u32 genre_modifier(u32 scale_zone, u32 key, u32 root_class, u32 flow) {
    scale_zone = effective_zone(scale_zone, flow);
    if (flow < first_genre || flow >= flow_zones || scale_zone < 1 || scale_zone > scale_count) return none;
    const Scale& s = scales[scale_zone - 1];
    const u32 relative = (root_class + 12 - key) % 12;
    if (!has_pitch(s, relative)) return none;
    const u32 m = genres[flow - first_genre][job_of(relative)];
    return m == power && !has_pitch(s, (relative + 7) % 12) ? none : m;
}

// The altered dominant (Alt held): a dominant seventh on the root, whatever the scale, with the alterations the other left keys name. Alt alone
// is the 7b9. Each key then plays the altered twin of what it adds: 9th the flat nine, add9 the sharp nine (Minor too: its third is the sharp
// nine), add6 the sharp five, dim the flat five, sus4 the sharp eleven; they stack (add9 and add6 give 7#5#9). Spice is the full altered chord
// (3, b7, b9, #9 and b13, no fifth). The seventh and the dominant seventh keys add nothing: the chord is a dominant already.
static inline Chord make_alt(u32 quality, u32 extensions) {
    Chord c = {};
    const bool sharp9 = (extensions >> add9 & 1) || quality == minor, flat9 = (extensions >> ninth & 1) != 0, sharp5 = (extensions >> add6 & 1) != 0;
    const bool flat5 = quality == dim, sharp11 = quality == sus4, full = (extensions >> spice & 1) != 0;
    const bool named = sharp9 || flat9 || sharp5 || flat5 || sharp11 || full;
    put(c, 4);
    if (full) { put(c, 10); put(c, 13); put(c, 15); put(c, 20); }
    else {
        put(c, flat5 ? 6 : sharp5 ? 8 : 7);
        put(c, 10);
        if (flat9 || !named) put(c, 13);
        if (sharp9) put(c, 15);
        if (sharp11) put(c, 18);
    }
    settle(c);
    return c;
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
//           In a minor key the fifth is the dominant with its flat nine (G7b9 in C minor), the harmonic minor's tonic a minor seventh
//           (Cm7), and the root a semitone above the tonic the Neapolitan major seventh (Dbmaj7), not a passing diminished chord.
// Spice is the one modifier Flow shapes. Its level is 3 (the seventh, ninth and the thirteenth or eleventh), 2 (seventh and ninth),
// 1 (the seventh) or 0 (the plain triad). With Flow off it is always 3. With Flow on it follows the chord's job: 3 on the key's fifth
// and on a chord that resolves a fifth down from the last one, 2 on the fourth, 1 on the second and sixth, 0 on the tonic at rest, the
// third, the seventh and anything outside the scale. Scales that are not seven notes use 3 on the fifth and resolutions, 0 on the tonic
// and 1 elsewhere.
static inline Chord make(u32 scale_zone, u32 key, u32 root_class, u32 modifier, u32 flow = 0, u32 previous_root = 12) {
    Chord c = {};
    scale_zone = effective_zone(scale_zone, flow);
    const u32 relative = (root_class + 12 - key) % 12;
    const Scale* scale = nullptr;
    u32 degree = 0;
    if (scale_zone >= 1 && scale_zone <= scale_count)
        for (u32 d = 0; d < scales[scale_zone - 1].size; ++d)
            if (scales[scale_zone - 1].rows[d] == relative) { scale = &scales[scale_zone - 1]; degree = d; break; }
    const bool in_scale = scale != nullptr;
    // A scale with a minor third and no major one is a minor key. There the root a semitone above the tonic is the Neapolitan chord, a major
    // one (Dbmaj7 in C minor), not a passing diminished one as over a major key.
    const bool minor_key = scale_zone >= 1 && scale_zone <= scale_count && has_pitch(scales[scale_zone - 1], 3) && !has_pitch(scales[scale_zone - 1], 4);
    // In a minor key the raised third and sixth (C# and F# in A minor) are passing diminished chords too (C#dim leads to Dm, F#m7b5 to G),
    // not major chords that clash with the tonic.
    const bool passing = scale_zone != 0 && !in_scale && (relative == 6 || relative == 11 || (relative == 1 && !minor_key) || (minor_key && (relative == 4 || relative == 9)));
    if (!scale) scale = &scales[passing ? locrian_scale : major_scale];
    // Harmonic minor is chosen for its V and vii; its i and III stack on the natural minor (Am, C), not AmM7 and Caug.
    if (in_scale && scale == &scales[harmonic_minor_scale] && (relative == 0 || relative == 3)) scale = &scales[1];
    if (modifier == none) modifier = genre_modifier(scale_zone, key, root_class, flow);
    // The blues scale's chords are dominant: a major triad on every degree, with the seventh (and ninth) the way a twelve-bar blues has
    // it, not the sus chords that stacking its six notes in thirds would give.
    if (scale == &scales[blues_scale] && in_scale && (modifier == none || modifier == seventh || modifier == ninth || modifier == spice || modifier == add9)) {
        put(c, 4); put(c, 7);
        if (modifier == seventh || modifier == ninth || modifier == spice) put(c, 10);
        if (modifier == ninth || modifier == spice || modifier == add9) put(c, 14);
        settle(c);
        return c;
    }
    switch (modifier) {
        case major: put(c, 4); put(c, 7); break;
        case minor: put(c, 3); put(c, 7); break;
        case dom7: put(c, 4); put(c, 7); put(c, 10); break;
        case dim: put(c, 3); put(c, 6); break;
        case seventh: put(c, third_at(*scale, degree)); put(c, fifth_at(*scale, degree)); put(c, tone(*scale, degree, 6)); break;
        case ninth: put(c, third_at(*scale, degree)); put(c, fifth_at(*scale, degree)); put(c, tone(*scale, degree, 6));
                    put(c, tone(*scale, degree, 8)); break;
        case add9: put(c, third_at(*scale, degree)); put(c, fifth_at(*scale, degree)); put(c, tone(*scale, degree, 8)); break;
        case sus2: case sus4: {   // the key's natural 2nd or 4th over a perfect fifth; the other if it has only that; else the triad
            const i32 second = step(*scale, degree, 1), fourth = step(*scale, degree, 3), fifth = fifth_at(*scale, degree);
            const bool has2 = second == 2 && fifth == 7, has4 = fourth == 5 && fifth == 7;
            if (modifier == sus2 ? has2 : has4) { put(c, modifier == sus2 ? 2 : 5); put(c, 7); }
            else if (has2 || has4) { put(c, has4 ? 5 : 2); put(c, 7); }
            else { put(c, third_at(*scale, degree)); put(c, fifth); }
            break;
        }
        case power: put(c, 7); break;   // a root and a perfect fifth, whatever the scale
        case six9: put(c, third_at(*scale, degree)); put(c, 9); put(c, 14); break;   // the third, sixth and ninth, no fifth
        case maj7s11: put(c, 4); put(c, 7); put(c, 11); put(c, 18); break;          // lydian major
        case dom7b9: put(c, 4); put(c, 10); put(c, 13); break;                       // the dominant with its flat nine, no fifth
        case add6: put(c, third_at(*scale, degree)); put(c, fifth_at(*scale, degree)); put(c, step(*scale, degree, 5)); break;
        case alt: return make_alt(none, 0);   // Alt alone: the dominant with its flat nine
        case spice: {    // a seventh chord, with the ninth too unless it would be a flat ninth or the fifth is diminished; a major or dominant
                         // chord with a natural thirteenth takes it and a minor one with a perfect eleventh takes that, both without the fifth
            u32 level = 3;
            if (flow == 1 || flow == 2) {
                const bool resolves = previous_root < 12 && (previous_root + 12 - root_class) % 12 == 7;
                if (!in_scale) level = resolves ? 3 : 0;
                else if (scale->size == 7) level = degree == 4 || resolves ? 3 : degree == 3 ? 2 : degree == 1 || degree == 5 ? 1 : 0;
                else level = relative == 7 || resolves ? 3 : relative == 0 ? 0 : 1;
            }
            const i32 third = third_at(*scale, degree), fifth = fifth_at(*scale, degree), seventh = tone(*scale, degree, 6), ninth = tone(*scale, degree, 8);
            if (level == 3 && fifth == 7 && ninth && third == 4 && (seventh == 10 || seventh == 11) && tone(*scale, degree, 12) == 21) {
                put(c, third); put(c, seventh); put(c, ninth); put(c, 21);
            } else if (level == 3 && fifth == 7 && ninth && third == 3 && seventh == 10 && tone(*scale, degree, 10) == 17) {
                put(c, third); put(c, seventh); put(c, ninth); put(c, 17);
            } else {
                put(c, third); put(c, fifth);
                if (level >= 1) put(c, seventh);
                if (level >= 2 && fifth != 6) put(c, ninth);
                // A dominant whose scale has the flat ninth (harmonic minor's fifth, Phrygian dominant's one) takes it: there the flat ninth is
                // the chord's colour, the 7b9, not an avoid note as over a major key's chords.
                if (level >= 2 && third == 4 && fifth == 7 && seventh == 10 && !ninth && step(*scale, degree, 8) == 13) put(c, 13);
            }
            break;
        }
        default: {
            // Jazz in a minor key: the fifth degree is the dominant with its flat nine (G7b9 in C minor), whatever form of the minor the scale is.
            if (flow == 2 && in_scale && minor_key && relative == 7) { put(c, 4); put(c, 7); put(c, 10); put(c, 13); break; }
            // Color in the (natural) minor: the fifth degree is the dominant seventh (E7 in A minor), the chord that leads home. Dorian and
            // phrygian keep their own minor v, which is their colour.
            if (flow == 1 && in_scale && scale == &scales[1] && relative == 7) { put(c, 4); put(c, 7); put(c, 10); break; }
            put(c, third_at(*scale, degree)); put(c, fifth_at(*scale, degree));
            if (flow == 2) {
                if (in_scale || !scale_zone) {
                    // The harmonic minor's tonic is a minor seventh in jazz (Cm7), not the scale's own minor-major seventh.
                    const i32 seventh_here = tone(*scale, degree, 6);
                    put(c, scale == &scales[harmonic_minor_scale] && relative == 0 && seventh_here == 11 ? 10 : seventh_here);
                    if (fifth_at(*scale, degree) != 6) put(c, tone(*scale, degree, 8));
                } else if (passing) {
                    put(c, 9);        // a diminished seventh
                } else {
                    put(c, relative == 3 || relative == 8 || (relative == 1 && minor_key) ? 11 : 10);   // a borrowed major chord takes the seventh the parallel minor gives it: major on the third, sixth and (the Neapolitan) second, dominant elsewhere
                }
            } else if (flow == django_flow && !in_scale && scale_zone) {
                // A diminished seventh passing (and on the flat three of a major key: G, Bbdim, Am7), else a dominant leading in.
                if (!passing && !minor_key && relative == 3) { c.count = 0; put(c, 3); put(c, 6); put(c, 9); }
                else put(c, passing ? 9 : has(c, 4) && has(c, 7) ? 10 : 0);
            } else if (flow == 1) {
                const bool major_triad = has(c, 4) && has(c, 7);
                const bool fifth_below_last = previous_root < 12 && (previous_root + 12 - root_class) % 12 == 7;
                if (in_scale && relative == 7 && major_triad) put(c, tone(*scale, degree, 6));
                else if (fifth_below_last) put(c, in_scale ? tone(*scale, degree, 6) : has(c, 3) && has(c, 6) ? 9 : 10);
            }
            break;
        }
    }
    settle(c, in_scale ? scale : nullptr, degree);
    return c;
}

// The chord for the left keys held: a quality (none for no key) and the extensions down, as a mask of Modifier bits. Extensions alone
// stack on the key's own steps and stay in the scale (Spice alone wins); with a quality they stack on its triad:
// the genre in play stays underneath (soul with minor held is m7); minor + 7th is m7, major + 7th maj7 (always: Major asks for it), major + dominant 7th a dominant seventh, sus4 + 7th 7sus4, diminished + 7th m7b5. The 9th adds
// the ninth over the seventh, add9 and add6 add theirs alone, and Spice is the full chord with the thirteenth (eleventh over a minor
// seventh) in place of the fifth where the quality has one.
__attribute__((noinline)) static inline Chord make_held(u32 scale_zone, u32 key, u32 root_class, u32 quality, u32 extensions, u32 flow = 0, u32 previous_root = 12) {
    const u32 order[6] = {spice, ninth, dom7, seventh, add9, add6};
    scale_zone = effective_zone(scale_zone, flow);
    if (extensions >> alt & 1) return make_alt(quality, extensions);   // Alt: the altered dominant, whatever the scale or genre
    if (!quality && !extensions) return make(scale_zone, key, root_class, none, flow, previous_root);
    // The genre stays under the held keys: its extension joins theirs and its suspension is the quality when none is held.
    const u32 g = genre_modifier(scale_zone, key, root_class, flow);
    if (g == sus2 || g == sus4) { if (!quality) quality = g; }
    else if (g == seventh || g == ninth || g == add9 || g == add6 || g == dom7) extensions |= 1u << g;
    if (!extensions) return make(scale_zone, key, root_class, quality, flow, previous_root);
    if (!quality && (extensions >> dom7 & 1)) quality = major;   // the dominant seventh is a dominant chord in any stack: C + dom7 + 9th is C9, not Cmaj9
    if (!quality) {   // no quality: the extensions stack on the key's own steps, so the chord stays in the scale
        if (extensions >> spice & 1) return make(scale_zone, key, root_class, spice, flow, previous_root);
        Chord c = {};
        for (u32 i = 1; i < 6; ++i)
            if (extensions >> order[i] & 1) {
                const Chord part = make(scale_zone, key, root_class, order[i]);
                for (u32 k = 0; k < part.count; ++k) put(c, part.above[k]);
            }
        settle(c);
        return c;
    }
    const Chord base = make(scale_zone, key, root_class, quality);
    if (base.count < 2) return base;
    const i32 third = base.above[0], fifth = base.above[1];
    const bool sus = third == 2 || third == 5;
    // The seventh is the key's own when the quality agrees with the key's third there; otherwise (or on a dominant seventh) a fixed one.
    const Chord diatonic = make(scale_zone, key, root_class, seventh);
    // An explicit Major asks for the major seventh (Bbmaj7 on the flat seven of C minor, Gmaj7 on the five of C major), not the key's own seventh there.
    const i32 seventh_note = (extensions >> dom7 & 1) ? 10 : quality == major ? 11 : diatonic.count >= 3 && diatonic.above[0] == third ? diatonic.above[2] : third != 4 ? 10 : 11;
    const bool full = (extensions >> spice & 1) != 0, nine = full || (extensions >> ninth & 1);
    const bool upper = !sus && fifth == 7 && ((third == 4 && (seventh_note == 10 || seventh_note == 11)) || third == 3);
    Chord c = {};
    put(c, third);
    if (!(full && upper)) put(c, fifth);
    if (nine || (extensions >> seventh & 1) || (extensions >> dom7 & 1)) put(c, seventh_note);
    if ((nine && fifth != 6) || (extensions >> add9 & 1)) put(c, 14);
    if (extensions >> add6 & 1) put(c, 9);
    if (full && upper) put(c, third == 4 ? 21 : 17);
    settle(c);
    return c;
}

// The notes a chord plays, as pitches: the root first, then the chord's notes, then Spread's and Smooth's changes.
struct Voicing { i32 note[8]; u32 count; };

static inline i32 distance(i32 a, i32 b) { return a < b ? b - a : a - b; }

// How far a set of notes (ascending) is from the last chord's, voice by voice when there are as many, otherwise each note to its
// nearest, plus a penalty for every pair of neighbours a semitone apart: a close maj7 such as C E F A is harsh, and Smooth should
// not choose one when it has a choice.
static inline i32 leading_cost(const i32* notes, u32 n, const i32* previous, u32 previous_count) {
    i32 cost = 0;
    for (u32 i = 1; i < n; ++i) if (notes[i] - notes[i - 1] == 1) cost += 8; else if (notes[i] - notes[i - 1] == 2) cost += 3;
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

static inline void sort_up(i32* tones, u32 n) {
    for (u32 i = 1; i < n; ++i)
        for (u32 j = i; j > 0 && tones[j - 1] > tones[j]; --j) { const i32 t = tones[j]; tones[j] = tones[j - 1]; tones[j - 1] = t; }
}

// Spread opens a chord. tones are ascending semitones above the root: the root, then the third (or its suspended stand-in), the fifth,
// and the extensions. Open lifts the third an octave (root, fifth, third: the voicing of a pianist's left hand and right hand), wide also
// lifts every extension and doubles a triad's fifth an octave up, so the gaps between neighbours stay within an octave; bass (3) is wide with the
// root an octave under the key pressed, added by the caller and never inverted. Returns how many tones.
static inline u32 spread_tones(i32* tones, u32 n, u32 spread) {
    if (n == 2) {   // a power chord, a root and a fifth: it opens by adding the root's octave and, wide, the fifth above it
        if (spread >= 1) tones[n++] = 12;
        if (spread >= 2) tones[n++] = tones[1] + 12;
        sort_up(tones, n);
        return n;
    }
    if (spread >= 1 && n >= 2) tones[1] += 12;
    if (spread >= 2) {
        for (u32 i = 3; i < n; ++i) tones[i] += 12;
        if (n == 3) tones[n++] = tones[2] + 12;
    }
    sort_up(tones, n);
    return n;
}

// root_note is the key's pitch. spread is as above. With smooth set, and a previous chord (its pitches, ascending), the inversions that
// leave the root, third or fifth lowest, each an octave either way, are tried and the one nearest the previous chord is played, voice by
// voice, so chords change by steps (with Spread at close, and over bass's fixed root; open and wide keep their shape). Each inversion costs four semitones of
// movement, enough to keep the root lowest on a tie but little enough that common tones hold (C to Am keeps C and E), and a candidate is allowed only if its centre of gravity is within nine semitones of the plain voicing's: Smooth follows the
// previous chord but never wanders from the key that was pressed. Pitches outside 0..127 are left out.
static inline Voicing voice(i32 root_note, const Chord& chord, u32 spread, bool smooth, const i32* previous, u32 previous_count) {
    i32 shaped[8];
    u32 n = 0;
    shaped[n++] = 0;
    const bool drop_fifth = smooth && (spread == 0 || spread == 3) && chord.count >= 4;   // five notes led close: the fifth goes, as a pianist drops it
    for (u32 i = 0; i < chord.count && n < 6; ++i) if (!(drop_fifth && chord.above[i] == 7)) shaped[n++] = chord.above[i];
    n = spread_tones(shaped, n, smooth && spread == 3 ? 0 : spread);   // bass with Smooth: a close chord led over the root an octave under (a pianist's left and right hand)
    const bool leading = smooth && previous_count && (spread == 0 || spread == 3);   // open and wide keep their shape (inverting would close them up); bass leads its upper notes over the fixed root
    i32 reference = 0;   // the plain voicing's sum, with its bass
    for (u32 i = 0; i < n; ++i) reference += shaped[i];
    if (spread >= 3) reference += shaped[0] - 12;
    i32 best[9];
    u32 best_count = 0;
    i32 best_cost = 1 << 30;
    const u32 inversions = drop_fifth ? 2 : 3;   // with the fifth dropped, the next note up is the seventh: it never goes in the bass
    for (u32 k = 0; k < (leading ? (n < inversions ? n : inversions) : 1); ++k)   // inversions stop at the fifth in the bass: a seventh or ninth down there sounds like another chord
        for (i32 shift = leading ? -12 : 0; shift <= (leading ? 12 : 0); shift += 12) {
            i32 tones[9];
            u32 m = n;
            for (u32 i = 0; i < n; ++i) tones[i] = shaped[i] + (i < k ? 12 : 0) + shift;
            sort_up(tones, m);
            if (spread >= 3) { for (u32 i = m; i > 0; --i) tones[i] = tones[i - 1]; tones[0] = -12; ++m; }
            i32 sum = 0;
            bool clean = true;
            for (u32 i = 0; i < m; ++i) { sum += tones[i]; if (i && tones[i] == tones[i - 1]) clean = false; }
            const i32 off = sum - reference;
            if (leading && (!clean || off > 9 * static_cast<i32>(m) || off < -9 * static_cast<i32>(m))) continue;
            i32 notes[9];
            u32 count = 0;
            for (u32 i = 0; i < m; ++i) if (root_note + tones[i] >= 0 && root_note + tones[i] <= 127) notes[count++] = root_note + tones[i];
            bool repeat = count == previous_count;   // the very chord just played, struck again: always the cheapest, so a key tapped twice sounds the same twice
            for (u32 i = 0; repeat && i < count; ++i) repeat = notes[i] == previous[i];
            const i32 cost = !leading ? 0 : repeat ? 0 : leading_cost(notes, count, previous, previous_count) + (k ? 4 : 0);
            if (cost < best_cost) {
                best_cost = cost;
                best_count = count;
                for (u32 i = 0; i < count; ++i) best[i] = notes[i];
            }
        }
    if (best_count == 0) {   // no candidate qualified: the plain voicing
        i32 tones[9];
        u32 m = n;
        for (u32 i = 0; i < n; ++i) tones[i] = shaped[i];
        if (spread >= 3) { for (u32 i = m; i > 0; --i) tones[i] = tones[i - 1]; tones[0] = -12; ++m; }
        for (u32 i = 0; i < m; ++i) if (root_note + tones[i] >= 0 && root_note + tones[i] <= 127) best[best_count++] = root_note + tones[i];
    }
    Voicing v = {};
    for (u32 i = 0; i < best_count && v.count < 8; ++i) v.note[v.count++] = best[i];
    return v;
}

// What the display is told of the last chord, in one word: the root's pitch class (4 bits), its notes as pitch classes above the root
// (12 bits, none before the first chord), its name (6 bits), the target track (4 bits, 0 for the same one, else 1-based), the left key
// held (4 bits: its position + 1, 0 for none), whether the root is spelled with a sharp (1 bit) and whether a right-hand key is down (1 bit).
struct Shown { u32 root_class, notes, name, target, held; bool sounding, sharp; };   // sharp: the root is spelled with a sharp, not a flat
static inline u32 pack(const Shown& s) {
    return (s.root_class & 0xf) | ((s.notes & 0xfff) << 4) | ((s.name & 0x3f) << 16) | ((s.target & 0xf) << 22) | ((s.held & 0xf) << 26) | (s.sharp ? 1u << 30 : 0u) |
           (s.sounding ? 1u << 31 : 0u);
}
static inline Shown unpack(u32 w) {
    Shown s;
    s.root_class = w & 0xf; s.notes = w >> 4 & 0xfff; s.name = w >> 16 & 0x3f; s.target = w >> 22 & 0xf; s.held = w >> 26 & 0xf;
    s.sharp = (w >> 30 & 1) != 0;
    s.sounding = (w >> 31 & 1) != 0;
    return s;
}

// Spelling: a note in a Key and Scale gets the letter its degree owns, so G major has F# and D minor has Bb. A seven-note scale gives each
// degree its own letter (the tonic spelled so that no note needs a double sharp or flat, and the fewest need any; Gb over F# on a tie);
// other scales take the major scale's spelling of the Key. A note outside the scale is spelled by its function (below).
struct Spelled { u32 letter; i32 accidental; };   // letter 0..6 is C D E F G A B; accidental -1, 0 or 1
static inline Spelled spell(u32 scale_zone, u32 key, u32 pc) {
    static const u32 natural[7] = {0, 2, 4, 5, 7, 9, 11};
    const Scale& s = scale_zone >= 1 && scale_zone <= scale_count && scales[scale_zone - 1].size == 7 ? scales[scale_zone - 1] : scales[major_scale];
    const u32 size = s.size == 7 ? 7 : scales[major_scale].size;
    bool found = false;
    u32 best_letter = 0, best_cost = 99;
    i32 best_lean = 0;
    for (i32 a = -1; a <= 1; ++a)
        for (u32 tonic = 0; tonic < 7; ++tonic) {
            if ((static_cast<i32>(natural[tonic]) + a + 12) % 12 != static_cast<i32>(key)) continue;
            u32 cost = 0;
            i32 lean = 0;
            bool ok = true;
            for (u32 d = 0; d < size && ok; ++d) {
                const u32 letter = (tonic + d) % 7;
                const i32 acc = static_cast<i32>((key + s.rows[d] + 12 - natural[letter] + 6) % 12) - 6;
                if (acc < -1 || acc > 1) ok = false;
                cost += acc < 0 ? static_cast<u32>(-acc) : static_cast<u32>(acc);
                lean += acc;
            }
            if (ok && cost < best_cost) { found = true; best_cost = cost; best_letter = tonic; best_lean = lean; }
        }
    if (found)
        for (u32 d = 0; d < size; ++d)
            if ((key + s.rows[d]) % 12 == pc) {
                const u32 letter = (best_letter + d) % 7;
                return Spelled{letter, static_cast<i32>((pc + 12 - natural[letter] + 6) % 12) - 6};
            }
    for (u32 letter = 0; letter < 7; ++letter)
        if (natural[letter] == pc) return Spelled{letter, 0};
    // Spelled by function: borrowed chords on the flat 2, 3, 6 and 7 are flats (Eb, Ab, Bb; the Neapolitan Db), passing and raised notes
    // sharps (C#dim, F#dim, G# in A minor). Anything else follows the Key's lean.
    const u32 rel = (pc + 12 - key) % 12;
    const Scale* chosen = scale_zone >= 1 && scale_zone <= scale_count ? &scales[scale_zone - 1] : nullptr;
    const bool minor_key = chosen && has_pitch(*chosen, 3) && !has_pitch(*chosen, 4);
    const bool sharp = rel == 4 || rel == 6 || rel == 9 || rel == 11 || (rel == 1 && !minor_key) ? true
                     : rel == 1 || rel == 3 || rel == 8 || rel == 10 ? false : found && best_lean > 0;
    const u32 neighbour = sharp ? (pc + 11) % 12 : (pc + 1) % 12;
    for (u32 letter = 0; letter < 7; ++letter)
        if (natural[letter] == neighbour) return Spelled{letter, sharp ? 1 : -1};
    return Spelled{0, 0};
}
static inline bool spelled_sharp(u32 scale_zone, u32 key, u32 pc) { return spell(scale_zone, key, pc).accidental > 0; }

// The Key control walks the circle of fifths: zone 0 is C, then G, D, A, E, B, F#, Db, Ab, Eb, Bb, F, so a step of the knob is a
// neighbouring key. Returns the key's pitch class.
static inline u32 key_of_zone(u32 zone) { return (zone % 12) * 7 % 12; }

// Lead mode's note for a white key: its place among the 14 (white_index), the Key (pitch class), the Scale zone (0 off plays the major
// scale) and the pitch of the first key's C (the 8th key). The white key on a C is degree 0 of the Key, nearest the C; the others follow
// in scale steps up and down, wrapping at the scale's size, whatever it is.
static inline i32 white_note(i32 white, u32 key, u32 scale_zone, i32 c_pitch) {
    const Scale& scale = scales[scale_zone >= 1 && scale_zone <= scale_count ? scale_zone - 1 : major_scale];
    const i32 size = static_cast<i32>(scale.size);
    const i32 n = white - 4;                         // steps from the C (white key 4 is the first C)
    i32 degree = n % size;
    if (degree < 0) degree += size;
    const i32 octave = (n - degree) / size;
    const i32 tonic = c_pitch + (key > 6 ? static_cast<i32>(key) - 12 : static_cast<i32>(key));
    return tonic + static_cast<i32>(scale.rows[degree]) + 12 * octave;
}

// Lead mode's pitch for any of the 24 keys: a white key's scale note, a black key the semitone over the white key below it.
static inline i32 lead_note(u32 position, u32 key, u32 scale_zone, i32 c_pitch) {
    const i32 white = white_index(position);
    if (white >= 0) return white_note(white, key, scale_zone, c_pitch);
    const i32 below = white_note(white_index(position - 1), key, scale_zone, c_pitch);
    const i32 above = white_note(white_index(position + 1), key, scale_zone, c_pitch);
    return below + 1 < above ? below + 1 : below;
}
}
