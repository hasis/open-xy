// Host check of the Cherd chord rules (sdk/platform/opxy-1.2.0/chord_logic.hpp): the chord every degree makes in C major,
// each modifier, the roots outside the scale, other scales and keys.
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include "chord_logic.hpp"

namespace {
using namespace chord_logic;
int failures = 0;

void expect(const char* what, u32 scale, u32 key, u32 root, u32 modifier, u32 name, std::initializer_list<int> above) {
    const Chord c = make(scale, key, root, modifier);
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
    // Borrow flips the third of the degree.
    expect("C borrowed", 1, 0, 0, borrow, n_minor, {3, 7});
    expect("D borrowed", 1, 0, 2, borrow, n_major, {4, 7});
    // Spice: seventh chords with the ninth where it is not a flat ninth.
    expect("Cmaj9 spice", 1, 0, 0, spice, n_maj9, {4, 7, 11, 14});
    expect("Dm9 spice", 1, 0, 2, spice, n_min9, {3, 7, 10, 14});
    expect("Em7 spice", 1, 0, 4, spice, n_min7, {3, 7, 10});
    expect("Fmaj9 spice", 1, 0, 5, spice, n_maj9, {4, 7, 11, 14});
    expect("G9 spice", 1, 0, 7, spice, n_nine, {4, 7, 10, 14});
    expect("Am9 spice", 1, 0, 9, spice, n_min9, {3, 7, 10, 14});
    expect("Bm7b5 spice", 1, 0, 11, spice, n_m7b5, {3, 6, 10});
    // Another key and scale: G major, D is the V; C minor, Eb is the III.
    expect("G major V", 1, 7, 2, none, n_major, {4, 7});
    expect("C minor i", 2, 0, 0, none, n_minor, {3, 7});
    expect("C minor III", 2, 0, 3, none, n_major, {4, 7});
    // A modifier on a root outside the scale stacks on a major scale from that root.
    expect("off Dmaj7", 0, 0, 2, seventh, n_maj7, {4, 7, 11});
    if (failures) return 1;
    std::puts("PASS: chord rules");
    return 0;
}
