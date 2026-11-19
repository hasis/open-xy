// Host check of the Cherd chord rules (sdk/platform/opxy-1.2.1/chord_logic.hpp): the chord every degree makes in C major,
// each modifier, the roots outside the scale, other scales and keys.
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include "chord_logic.hpp"

namespace {
using namespace chord_logic;
int failures = 0;

void expect(const char* what, u32 scale, u32 key, u32 root, u32 modifier, u32 name, std::initializer_list<int> above, u32 flow = 0,
            u32 previous_root = 12) {
    const Chord c = make(scale, key, root, modifier, flow, previous_root);
    bool ok = c.name == name && c.count == above.size();
    u32 i = 0;
    for (int note : above) ok = ok && i < c.count && c.above[i++] == note;
    if (!ok) {
        std::fprintf(stderr, "FAIL %s: name %u, notes", what, c.name);
        for (u32 k = 0; k < c.count; ++k) std::fprintf(stderr, " %d", c.above[k]);
        std::fprintf(stderr, "\n");
        ++failures;
    }
}
}

int main() {
    // Genres play by a root's job in the key, so any scale has them, and with Scale off they play in their own home scale.
    expect("rock with Scale off: C5", 0, 0, 0, none, n_power, {7}, 9);
    expect("rock with Scale off: G5", 0, 0, 7, none, n_power, {7}, 9);
    expect("rock with Scale off: Bb is a plain major triad (mixolydian)", 0, 0, 10, none, n_major, {4, 7}, 9);
    expect("Scale off without a genre stays chromatic: no genre on D", 0, 0, 2, none, n_major, {4, 7}, 1);
    expect("soul with Scale off: dorian Dm7 on the one", 0, 2, 2, none, n_min7, {3, 7, 10}, 4);
    expect("pop on a major pentatonic: C add9 (third and fifth by interval, then the ninth)", 11, 0, 0, none, n_add9, {4, 7, 14}, 3);
    expect("monk one: C 6/9", 1, 0, 0, none, n_six9, {4, 9, 14}, 10);
    expect("monk four: F maj7#11", 1, 0, 5, none, n_maj7s11, {4, 7, 11, 18}, 10);
    expect("monk five: G 7b9", 1, 0, 7, none, n_7b9, {4, 10, 13}, 10);
    expect("monk with Scale off plays in major", 0, 0, 7, none, n_7b9, {4, 10, 13}, 10);
    // Django, from Django's charts: Minor Swing in A minor, Lady Be Good in G major.
    expect("django minor one: Am6", 2, 9, 9, none, n_min6, {3, 9}, 11);
    expect("django minor four: Dm6", 2, 9, 2, none, n_min6, {3, 9}, 11);
    expect("django minor five: E7", 2, 9, 4, none, n_dom7, {4, 7, 10}, 11);
    expect("django minor flat two: Bb7, not the Neapolitan", 2, 9, 10, none, n_dom7, {4, 7, 10}, 11);
    expect("django major one: G 6/9", 1, 7, 7, none, n_six9, {4, 9, 14}, 11);
    expect("django major flat three: Bbdim7", 1, 7, 10, none, n_dim7, {3, 6, 9}, 11);
    expect("django major flat six: Eb7", 1, 7, 3, none, n_dom7, {4, 7, 10}, 11);
    expect("django major passing: C#dim7", 1, 7, 1, none, n_dim7, {3, 6, 9}, 11);
    {   // the genre stays under held keys
        auto is = [&](const char* what, Chord c, u32 name) { if (c.name != name) { std::fprintf(stderr, "FAIL %s: name %u\n", what, c.name); ++failures; } };
        is("soul with minor held: m7", make_held(1, 0, 0, minor, 0, 4), n_min7);
        is("gospel five with 7TH held: 7sus4", make_held(1, 0, 7, none, 1u << seventh, 5), n_sus4_7);
        is("pop one with 7TH held: maj9-ish add9 + 7", make_held(1, 0, 0, none, 1u << seventh, 3), n_maj9);
        is("rock with nothing held", make_held(1, 0, 0, none, 0, 9), n_power);
    }
    {   // accumulation: left keys add up
        auto held = [](u32 q, u32 e, u32 root) { return make_held(1, 0, root, q, e); };
        const u32 s7 = 1u << seventh, n9 = 1u << ninth, a6 = 1u << add6, a9 = 1u << add9;
        auto is = [&](const char* what, Chord c, u32 name) { if (c.name != name) { std::fprintf(stderr, "FAIL %s: name %u\n", what, c.name); ++failures; } };
        is("minor+7 = m7", held(minor, s7, 0), n_min7);
        is("dom7+9th on C = C9, not Cmaj9", held(none, 1u << dom7 | n9, 0), n_nine);
        is("dom7+9th on D = D9, not Dm9", held(none, 1u << dom7 | n9, 2), n_nine);
        is("dom7+spice on C = C13", held(none, 1u << dom7 | 1u << spice, 0), n_thirteen);
        is("major+7 = maj7", held(major, s7, 0), n_maj7);
        is("major+dom7+7 = 7", held(major, (1u << dom7) | s7, 0), n_dom7);
        is("sus4+7", held(sus4, s7, 0), n_sus4_7);
        is("dim+7 = m7b5", held(dim, s7, 0), n_m7b5);
        is("minor+9 = m9", held(minor, n9, 0), n_min9);
        is("7+9 on Dm stays in key", held(none, s7 | n9, 2), n_min9);
        is("7 + add6 on C", held(none, s7 | a6, 0), n_maj7);
        for (u32 root : {0u, 2u, 4u, 5u, 7u, 9u, 11u}) {   // a no-quality stack on a scale root never leaves C major
            const Chord c = held(none, s7 | a9 | a6, root);
            for (u32 k = 0; k < c.count; ++k)
                if (!((0xAB5u >> ((root + c.above[k]) % 12)) & 1)) { std::fprintf(stderr, "FAIL stack leaves key root %u\n", root); ++failures; }
        }
        is("none", held(none, 0, 0), n_major);
    }
    // The right hand alone, C major: C Dm Em F G Am Bdim.
    expect("C", 1, 0, 0, none, n_major, {4, 7});
    expect("Dm", 1, 0, 2, none, n_minor, {3, 7});
    expect("Em", 1, 0, 4, none, n_minor, {3, 7});
    expect("F", 1, 0, 5, none, n_major, {4, 7});
    expect("G", 1, 0, 7, none, n_major, {4, 7});
    expect("Am", 1, 0, 9, none, n_minor, {3, 7});
    expect("Bdim", 1, 0, 11, none, n_dim, {3, 6});
    // Outside the scale: diminished on the passing notes, a major chord on the borrowed ones.
    expect("C#dim", 1, 0, 1, none, n_dim, {3, 6});
    expect("Ebmajor", 1, 0, 3, none, n_major, {4, 7});
    expect("F#dim", 1, 0, 6, none, n_dim, {3, 6});
    expect("Abmajor", 1, 0, 8, none, n_major, {4, 7});
    expect("Bbmajor", 1, 0, 10, none, n_major, {4, 7});
    // Scale off: every root a major chord.
    expect("off D", 0, 0, 2, none, n_major, {4, 7});
    // Diatonic sevenths.
    expect("Cmaj7", 1, 0, 0, seventh, n_maj7, {4, 7, 11});
    expect("Dm7", 1, 0, 2, seventh, n_min7, {3, 7, 10});
    expect("G7", 1, 0, 7, seventh, n_dom7, {4, 7, 10});
    expect("Bm7b5", 1, 0, 11, seventh, n_m7b5, {3, 6, 10});
    // Ninths, add9, suspensions, add6.
    expect("Cmaj9", 1, 0, 0, ninth, n_maj9, {4, 7, 11, 14});
    expect("G9", 1, 0, 7, ninth, n_nine, {4, 7, 10, 14});
    expect("Cadd9", 1, 0, 0, add9, n_add9, {4, 7, 14});
    expect("Csus2", 1, 0, 0, sus2, n_sus2, {2, 7});
    expect("Csus4", 1, 0, 0, sus4, n_sus4, {5, 7});
    expect("C6", 1, 0, 0, add6, n_six, {4, 7, 9});
    expect("Dm6", 1, 0, 2, add6, n_min6, {3, 7, 9});
    // Overrides leave the key.
    expect("D major", 1, 0, 2, major, n_major, {4, 7});
    expect("C minor", 1, 0, 0, minor, n_minor, {3, 7});
    expect("E7", 1, 0, 4, dom7, n_dom7, {4, 7, 10});
    expect("Cdim", 1, 0, 0, dim, n_dim, {3, 6});
    // Alt alone is the dominant with its flat nine, on any root and in any scale (the full grammar is in Cherd Play's theory tests).
    expect("C alt", 1, 0, 0, alt, n_7b9, {4, 7, 10, 13});
    expect("D alt", 1, 0, 2, alt, n_7b9, {4, 7, 10, 13});
    // Spice: seventh chords with the ninth where it is not a flat ninth, and the thirteenth (major and dominant) or eleventh (minor) on top, without the fifth.
    expect("Cmaj13 spice", 1, 0, 0, spice, n_maj13, {4, 11, 14, 21});
    expect("Dm11 spice", 1, 0, 2, spice, n_min11, {3, 10, 14, 17});
    expect("Em7 spice", 1, 0, 4, spice, n_min7, {3, 7, 10});
    expect("Fmaj13 spice", 1, 0, 5, spice, n_maj13, {4, 11, 14, 21});
    expect("G7b9 spice in harmonic minor", 8, 0, 7, spice, n_7b9, {4, 7, 10, 13});   // where the scale gives a dominant its flat ninth, that is its colour
    expect("C7b9 spice in Phrygian dominant", 10, 0, 0, spice, n_7b9, {4, 7, 10, 13});
    expect("G13 spice", 1, 0, 7, spice, n_thirteen, {4, 10, 14, 21});
    expect("Am11 spice", 1, 0, 9, spice, n_min11, {3, 10, 14, 17});
    expect("Bm7b5 spice", 1, 0, 11, spice, n_m7b5, {3, 6, 10});
    // Spice with Flow on follows the chord's job: the fifth and a resolution get everything, the tonic and fourth a ninth chord,
    // the rest a seventh.
    expect("C spice jazz at rest is a triad", 1, 0, 0, spice, n_major, {4, 7}, 2);
    expect("F spice jazz", 1, 0, 5, spice, n_maj9, {4, 7, 11, 14}, 2);
    expect("G spice jazz", 1, 0, 7, spice, n_thirteen, {4, 10, 14, 21}, 2);
    expect("Dm spice jazz", 1, 0, 2, spice, n_min7, {3, 7, 10}, 2);
    expect("Em spice jazz is a triad", 1, 0, 4, spice, n_minor, {3, 7}, 2);
    expect("Am spice color", 1, 0, 9, spice, n_min7, {3, 7, 10}, 1);
    expect("Bdim spice color is a triad", 1, 0, 11, spice, n_dim, {3, 6}, 1);
    expect("C# spice jazz, outside the key, is a triad", 1, 0, 1, spice, n_dim, {3, 6}, 2);
    expect("C spice resolving from G", 1, 0, 0, spice, n_maj13, {4, 11, 14, 21}, 2, 7);
    expect("Dm spice resolving from A", 1, 0, 2, spice, n_min11, {3, 10, 14, 17}, 1, 9);
    // The genres (Flow 3 to 8) dress each degree of a seven-note scale with a flavour of their own; a left key still wins.
    expect("pop I", 1, 0, 0, none, n_add9, {4, 7, 14}, 3);
    expect("pop V", 1, 0, 7, none, n_major, {4, 7}, 3);
    expect("soul I", 1, 0, 0, none, n_maj7, {4, 7, 11}, 4);
    expect("soul V", 1, 0, 7, none, n_dom7, {4, 7, 10}, 4);
    expect("soul vii stays diminished", 1, 0, 11, none, n_dim, {3, 6}, 4);
    expect("gospel V is suspended", 1, 0, 7, none, n_sus4, {5, 7}, 5);
    expect("gospel ii", 1, 0, 2, none, n_min9, {3, 7, 10, 14}, 5);
    expect("gospel iii has no flat ninth", 1, 0, 4, none, n_min7, {3, 7, 10}, 5);
    expect("bossa I is a sixth", 1, 0, 0, none, n_six, {4, 7, 9}, 6);
    expect("bossa V is a ninth", 1, 0, 7, none, n_nine, {4, 7, 10, 14}, 6);
    expect("ambient ii", 1, 0, 2, none, n_sus2, {2, 7}, 7);
    expect("blues IV", 1, 0, 5, none, n_dom7, {4, 7, 10}, 8);
    expect("blues ii is plain", 1, 0, 2, none, n_minor, {3, 7}, 8);
    expect("rock I is a power chord", 1, 0, 0, none, n_power, {7}, 9);
    expect("rock IV is a power chord", 1, 0, 5, none, n_power, {7}, 9);
    expect("rock vi is a minor triad", 1, 0, 9, none, n_minor, {3, 7}, 9);
    expect("a left key beats the genre", 1, 0, 0, seventh, n_maj7, {4, 7, 11}, 8);
    expect("a genre plays on any scale: blues on the minor pentatonic", 12, 0, 0, none, n_dom7, {4, 7, 10}, 8);
    expect("minor pentatonic with Flow off", 12, 0, 0, none, n_minor, {3, 7}, 0);
    // Another key and scale: G major, D is the V; C minor, Eb is the III.
    expect("G major V", 1, 7, 2, none, n_major, {4, 7});
    expect("C minor i", 2, 0, 0, none, n_minor, {3, 7});
    expect("C minor III", 2, 0, 3, none, n_major, {4, 7});
    // A modifier on a root outside the scale stacks on a major scale from that root.
    expect("off Dmaj7", 0, 0, 2, seventh, n_maj7, {4, 7, 11});
    // The other scales (zones: 7 locrian, 8 harmonic minor, 9 melodic minor, 10 phrygian dominant, 11 major pentatonic, 12 minor
    // pentatonic, 13 blues, 14 whole tone, 15 diminished): eight notes stack steps; five and six take the third and fifth by interval.
    expect("pent C is C major", 11, 0, 0, none, n_major, {4, 7});
    expect("pent D is Dsus4 (no third in the scale)", 11, 0, 2, none, n_sus4, {5, 7});
    expect("minor pent C is C minor", 12, 0, 0, none, n_minor, {3, 7});
    expect("minor pent Eb is Eb major", 12, 0, 3, none, n_major, {4, 7});
    expect("harmonic minor: the tonic is minor, not minor-major", 8, 9, 9, seventh, n_min7, {3, 7, 10});
    expect("harmonic minor: III is C major, not Caug", 8, 9, 0, none, n_major, {4, 7});
    expect("harmonic minor: V is E major", 8, 9, 4, none, n_major, {4, 7});
    expect("A minor: raised third C# is a passing dim", 2, 9, 1, none, n_dim, {3, 6});
    expect("A minor: raised sixth F# with 7th is m7b5", 2, 9, 6, seventh, n_m7b5, {3, 6, 10});
    expect("A minor with Color: E is E7", 2, 9, 4, none, n_dom7, {4, 7, 10}, 1);
    expect("D dorian with Color: A stays minor", 3, 2, 9, none, n_minor, {3, 7}, 1);
    expect("blues C", 13, 0, 0, none, n_major, {4, 7});
    expect("blues C7", 13, 0, 0, seventh, n_dom7, {4, 7, 10});
    expect("blues F7", 13, 0, 5, seventh, n_dom7, {4, 7, 10});
    expect("blues C9", 13, 0, 0, ninth, n_nine, {4, 7, 10, 14});
    expect("whole tone Caug", 14, 0, 0, none, n_aug, {4, 8});
    expect("whole tone Daug", 14, 0, 2, none, n_aug, {4, 8});
    expect("diminished Cdim", 15, 0, 0, none, n_dim, {3, 6});
    expect("diminished Cdim7", 15, 0, 0, seventh, n_dim7, {3, 6, 9});
    expect("harmonic minor Cm", 8, 0, 0, none, n_minor, {3, 7});
    expect("harmonic minor G", 8, 0, 7, none, n_major, {4, 7});
    expect("harmonic minor Bdim", 8, 0, 11, none, n_dim, {3, 6});
    expect("melodic minor Adim", 9, 0, 9, none, n_dim, {3, 6});
    expect("phrygian dominant C", 10, 0, 0, none, n_major, {4, 7});
    expect("phrygian dominant Db", 10, 0, 1, none, n_major, {4, 7});
    expect("locrian Cdim", 7, 0, 0, none, n_dim, {3, 6});
    expect("locrian Cm7b5", 7, 0, 0, seventh, n_m7b5, {3, 6, 10});
    // The scales after the first sixteen zones: harmonic major (17), lydian dominant (18), altered (19), hungarian minor (21), hirajoshi (23).
    expect("hmaj Ddim", 17, 0, 2, none, n_dim, {3, 6});
    expect("hmaj Abaug", 17, 0, 8, none, n_aug, {4, 8});
    expect("hmaj Abmaj7#5", 17, 0, 8, seventh, n_maj7s5, {4, 8, 11});
    expect("lydian dominant Edim", 18, 0, 4, none, n_dim, {3, 6});
    expect("altered Eaug", 19, 0, 4, none, n_aug, {4, 8});
    expect("altered Dbm", 19, 0, 1, none, n_minor, {3, 7});
    expect("hungarian minor Cm", 21, 0, 0, none, n_minor, {3, 7});
    expect("hungarian minor D(b5)", 21, 0, 2, none, n_b5, {4, 6});
    expect("hirajoshi Gsus4", 23, 0, 7, none, n_sus4, {5, 7});
    // Flow 1: the fifth takes its flat seventh, a root a fifth under the last takes its seventh (a resolution).
    expect("flow1 G7", 1, 0, 7, none, n_dom7, {4, 7, 10}, 1, 0);
    expect("flow1 G7 without a previous chord", 1, 0, 7, none, n_dom7, {4, 7, 10}, 1, 12);
    expect("flow1 G to C", 1, 0, 0, none, n_maj7, {4, 7, 11}, 1, 7);
    expect("flow1 A to Dm7", 1, 0, 2, none, n_min7, {3, 7, 10}, 1, 9);
    expect("flow1 C to F", 1, 0, 5, none, n_maj7, {4, 7, 11}, 1, 0);
    expect("flow1 E plain", 1, 0, 4, none, n_minor, {3, 7}, 1, 0);
    expect("flow1 C plain", 1, 0, 0, none, n_major, {4, 7}, 1, 12);
    // Flow 2: seventh chords with ninths, diminished sevenths and dominant sevenths outside the scale.
    expect("flow2 Cmaj9", 1, 0, 0, none, n_maj9, {4, 7, 11, 14}, 2, 12);
    expect("flow2 Dm9", 1, 0, 2, none, n_min9, {3, 7, 10, 14}, 2, 12);
    expect("flow2 Em7", 1, 0, 4, none, n_min7, {3, 7, 10}, 2, 12);
    expect("flow2 G9", 1, 0, 7, none, n_nine, {4, 7, 10, 14}, 2, 12);
    expect("flow2 Bm7b5", 1, 0, 11, none, n_m7b5, {3, 6, 10}, 2, 12);
    expect("flow2 C#dim7", 1, 0, 1, none, n_dim7, {3, 6, 9}, 2, 12);
    expect("flow2 Ebmaj7", 1, 0, 3, none, n_maj7, {4, 7, 11}, 2, 12);
    expect("flow2 Bb7", 1, 0, 10, none, n_dom7, {4, 7, 10}, 2, 12);
    // A modifier overrides Flow.
    expect("modifier over flow", 1, 0, 0, add9, n_add9, {4, 7, 14}, 2, 7);
    // Voicing: close, Spread zones, and Smooth.
    {
        const Chord c = make(1, 0, 0, none);
        auto check = [&](const char* what, const Voicing& v, std::initializer_list<int> notes) {
            bool ok = v.count == notes.size();
            u32 i = 0;
            for (int n : notes) ok = ok && i < v.count && v.note[i++] == n;
            if (!ok) {
                std::fprintf(stderr, "FAIL %s:", what);
                for (u32 k = 0; k < v.count; ++k) std::fprintf(stderr, " %d", v.note[k]);
                std::fprintf(stderr, "\n");
                ++failures;
            }
        };
        check("close", voice(60, c, 0, false, nullptr, 0), {60, 64, 67});
        check("open", voice(60, c, 1, false, nullptr, 0), {60, 67, 76});
        check("wide", voice(60, c, 2, false, nullptr, 0), {60, 67, 76, 79});
        check("bass", voice(60, c, 3, false, nullptr, 0), {48, 60, 67, 76, 79});
        check("smooth without a previous chord", voice(60, c, 0, true, nullptr, 0), {60, 64, 67});
        // From C major (60 64 67) to F major: F A C an inversion lower, C F A.
        const i32 c_major[3] = {60, 64, 67};
        check("smooth C to F", voice(65, make(1, 0, 5, none), 0, true, c_major, 3), {60, 65, 69});
        // C to Am keeps C and E: an inversion is cheaper than moving every voice.
        check("smooth C to Am holds common tones", voice(69, make(1, 0, 9, none), 0, true, c_major, 3), {60, 64, 69});
        // Bass with Smooth: a close chord led over the root an octave under the key. E minor (pressed at E, 76) to F (65): the upper notes stay near, no octave leap.
        const i32 e_bass[4] = {64, 76, 79, 83};
        check("smooth bass Em to F", voice(65, make(1, 0, 5, none), 3, true, e_bass, 4), {53, 77, 81, 84});
        // Notes outside 0..127 are left out.
        check("clipped", voice(126, c, 0, false, nullptr, 0), {126});
    }
    // The word the display reads packs and unpacks every field.
    for (u32 root = 0; root < 12; ++root)
        for (u32 name = 0; name <= n_6sus4; ++name)
            for (u32 held = 0; held <= 12; held += 4) {
                Shown in = {};
                in.root_class = root; in.notes = 0x891; in.name = name; in.target = (root % 9); in.held = held; in.sounding = (name & 1) != 0;
                const Shown out = unpack(pack(in));
                if (out.root_class != in.root_class || out.notes != in.notes || out.name != in.name || out.target != in.target ||
                    out.held != in.held || out.sounding != in.sounding) {
                    std::fprintf(stderr, "FAIL pack: root %u name %u held %u\n", root, name, held);
                    ++failures;
                }
            }
    // Spelling: each degree of a seven-note scale takes its own letter; a note outside the scale follows the Key.
    {
        auto spelled = [&](const char* what, u32 scale, u32 key, u32 pc, u32 letter, int accidental) {
            const Spelled s = spell(scale, key, pc);
            if (s.letter != letter || s.accidental != accidental) {
                std::fprintf(stderr, "FAIL spelling %s: letter %u accidental %d\n", what, s.letter, s.accidental);
                ++failures;
            }
        };
        // Letters: C 0, D 1, E 2, F 3, G 4, A 5, B 6.
        spelled("G major F#", 1, 7, 6, 3, 1);
        spelled("F major Bb", 1, 5, 10, 6, -1);
        spelled("D minor Bb", 2, 2, 10, 6, -1);
        spelled("E major D#", 1, 4, 3, 1, 1);
        spelled("A harmonic minor G#", 8, 9, 8, 4, 1);
        spelled("A major G#", 1, 9, 8, 4, 1);
        spelled("Db major Gb", 1, 1, 6, 4, -1);
        spelled("C# minor tonic", 2, 1, 1, 0, 1);
        spelled("C major tritone (passing dim) is F#", 1, 0, 6, 3, 1);
        spelled("C major flat seven is Bb", 1, 0, 10, 6, -1);
        spelled("C lydian borrowed flat seven is Bb", 5, 0, 10, 6, -1);
        spelled("A minor leading tone is G#", 2, 9, 8, 4, 1);
        spelled("A minor Neapolitan is Bb", 2, 9, 10, 6, -1);
        spelled("C major passing C# dim", 1, 0, 1, 0, 1);
        spelled("G major outside the scale: F natural", 1, 7, 5, 3, 0);
        spelled("G pentatonic follows G major", 11, 7, 6, 3, 1);
        // Every seven-note scale in every key: each degree owns a letter once, and no note needs more than one accidental.
        for (u32 zone = 1; zone <= scale_count; ++zone) {
            if (scales[zone - 1].size != 7) continue;
            for (u32 key = 0; key < 12; ++key) {
                u32 seen = 0;
                for (u32 d = 0; d < 7; ++d) {
                    const u32 pc = (key + scales[zone - 1].rows[d]) % 12;
                    const Spelled s = spell(zone, key, pc);
                    static const u32 natural[7] = {0, 2, 4, 5, 7, 9, 11};
                    const bool right = (natural[s.letter] + 12 + s.accidental) % 12 == pc;
                    if (!right || s.accidental < -1 || s.accidental > 1) { std::fprintf(stderr, "FAIL spelling pitch: zone %u key %u pc %u\n", zone, key, pc); ++failures; }
                    seen |= 1u << s.letter;
                }
                // Hungarian minor on C#, double harmonic on Ab: seven letters would need a double sharp or flat, so they spell by the Key instead.
                if (seen != 0x7f && !((zone == 21 && key == 1) || (zone == 22 && key == 8))) { std::fprintf(stderr, "FAIL spelling letters repeat: zone %u key %u\n", zone, key); ++failures; }
            }
        }
        // Shown's sharp bit and the narrower held field round-trip.
        for (u32 held = 0; held <= 13; ++held)
            for (u32 sharp = 0; sharp < 2; ++sharp) {
                Shown in = {};
                in.root_class = 6; in.notes = 0x891; in.name = 24; in.target = 5; in.held = held; in.sharp = sharp != 0; in.sounding = true;
                const Shown out = unpack(pack(in));
                if (out.held != held || out.sharp != in.sharp || !out.sounding || out.name != 24) { std::fprintf(stderr, "FAIL shown sharp held %u\n", held); ++failures; }
            }
    }
    // The Key control walks the circle of fifths and reaches every key once.
    {
        const u32 expected[12] = {0, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10, 5};
        u32 seen = 0;
        for (u32 z = 0; z < 12; ++z) {
            if (key_of_zone(z) != expected[z]) { std::fprintf(stderr, "FAIL key zone %u\n", z); ++failures; }
            seen |= 1u << key_of_zone(z);
        }
        if (seen != 0xfff) { std::fprintf(stderr, "FAIL key zones miss a key\n"); ++failures; }
    }
    if (failures) return 1;
    std::puts("PASS: chord rules");
    return 0;
}
