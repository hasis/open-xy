// Chord and scale theory checks for the chord logic Cherd Play plays: every Spice chord against the chord-scale rules, and every combination of left keys.
#include "../../../sdk/platform/opxy-1.2.1/chord_logic.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#define require(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::abort(); } } while (0)
using namespace chord_logic;
using opxy::i32;
using opxy::u32;
namespace {
u32 mask_of(const Chord& c) { u32 m = 1; for (u32 i = 0; i < c.count; ++i) m |= 1u << ((c.above[i] % 12 + 12) % 12); return m; }
u32 bits(std::initializer_list<u32> above) { u32 m = 1; for (u32 n : above) m |= 1u << (n % 12); return m; }
// The scale as pitch classes above one of its own notes.
u32 scale_from(const Scale& s, u32 degree) { u32 m = 0; for (u32 i = 0; i < s.size; ++i) m |= 1u << ((s.rows[i] + 12 - s.rows[degree]) % 12); return m; }

// Spice on a 7-note mode of the major scale is the textbook chord-scale choice for each degree: maj13, m11, m7 (no flat ninth: an avoid
// note), maj13, 13, m11, m7b5 (no ninth over the diminished fifth).
void major_modes_give_the_textbook_chords() {
    struct Row { u32 degree; u32 notes; };
    const Row major[7] = {{0, bits({4, 7 + 0, 11, 14, 21})}, {1, bits({3, 10, 14, 17})}, {2, bits({3, 7, 10})}, {3, bits({4, 7, 11, 14, 21})},
                          {4, bits({4, 10, 14, 21})}, {5, bits({3, 10, 14, 17})}, {6, bits({3, 6, 10})}};
    for (const Row& r : major) {
        const Chord c = make(1, 0, scales[0].rows[r.degree], spice, 0, 12);
        // the fifth is left out where the thirteenth or eleventh takes its place, so compare without it
        u32 got = mask_of(c), want = r.notes;
        if (c.count >= 4) { got &= ~(1u << 7); want &= ~(1u << 7); }
        require(got == want);
    }
}
// Modes are rotations of one scale, so the chord on a degree depends only on the notes above its root: Spice must agree across every mode,
// and across all twelve keys.
void spice_depends_only_on_the_notes_above_the_root() {
    for (u32 z = 1; z <= scale_count; ++z) {
        const Scale& s = scales[z - 1];
        for (u32 d = 0; d < s.size; ++d)
            for (u32 key = 0; key < 12; ++key) {
                const u32 root = (key + s.rows[d]) % 12;
                const Chord here = make(z, key, root, spice, 0, 12), base = make(z, 0, s.rows[d], spice, 0, 12);
                require(here.count == base.count && std::memcmp(here.above, base.above, sizeof(i32) * here.count) == 0 && here.name == base.name);
            }
    }
}
// Every tone of a Spice chord belongs to its scale, and no two sit a semitone apart: a chord that clashes with itself is the neatness this guards.
void spice_stays_in_the_scale_and_has_no_clusters() {
    for (u32 z = 1; z <= scale_count; ++z) {
        const Scale& s = scales[z - 1];
        const bool blues = &s == &scales[blues_scale];   // its chords are dominant on every degree, as in a twelve-bar blues: deliberately not its own notes
        for (u32 d = 0; d < s.size; ++d) {
            const Chord c = make(z, 0, s.rows[d], spice, 0, 12);
            const u32 in = scale_from(s, d);
            require(c.count >= 1 && c.count <= 5);
            for (u32 i = 0; i < c.count; ++i) {
                // Harmonic minor's i and III stack on the natural minor (Am, C), so their sevenths are the natural minor's.
                const bool natural = &s == &scales[harmonic_minor_scale] && (s.rows[d] == 0 || s.rows[d] == 3);
                require(blues || natural || (in >> (c.above[i] % 12) & 1));
                for (u32 j = i + 1; j < c.count; ++j) require(c.above[i] - c.above[j] != 1 && c.above[j] - c.above[i] != 1);
            }
        }
    }
}
// Where the scale gives a dominant the flat ninth (the fifth of harmonic minor, the one of Phrygian dominant) that is its colour: 7b9.
void minor_dominants_take_the_flat_nine() {
    const Chord v = make(8, 0, 7, spice, 0, 12);            // harmonic minor on G
    require(mask_of(v) == bits({4, 7, 10, 13}) && v.name == n_7b9);
    const Chord one = make(10, 0, 0, spice, 0, 12);         // Phrygian dominant on C
    require(mask_of(one) == bits({4, 7, 10, 13}) && one.name == n_7b9);
    const Chord major_v = make(1, 0, 7, spice, 0, 12);      // but over a major key's fifth it stays the 13th: the flat ninth is an avoid note there
    require(mask_of(major_v) == bits({4, 10, 14, 21}) && major_v.name == n_thirteen);
}
// A chord depends only on how its root sits in the key, never on the key itself: transposing the Key and the root together must give the
// same chord (shape and name), for every scale, genre, left-key combination and previous chord.
void transposing_the_key_changes_nothing() {
    for (u32 zone = 0; zone <= scale_count; ++zone)
        for (u32 flow = 0; flow < flow_zones; ++flow)
            for (u32 quality_key = 0; quality_key <= 12; quality_key += 4) {
                const u32 quality = quality_key ? left_modifier[quality_key - 1] : static_cast<u32>(none);
                for (u32 extension_key = 0; extension_key < 12; ++extension_key) {
                    const u32 extensions = is_quality(left_modifier[extension_key]) ? 0u : extensions_of(1u << extension_key);
                    for (u32 relative = 0; relative < 12; ++relative)
                        for (u32 previous = 0; previous <= 12; previous += 3) {
                            const Chord base = make_held(zone, 0, relative, quality, extensions, flow, previous);
                            for (u32 key = 1; key < 12; ++key) {
                                const Chord moved = make_held(zone, key, (relative + key) % 12, quality, extensions, flow, previous == 12 ? 12 : (previous + key) % 12);
                                require(moved.count == base.count && moved.name == base.name && std::memcmp(moved.above, base.above, sizeof(i32) * base.count) == 0);
                            }
                        }
                }
            }
}
// Standards, as chord changes from the lead sheets: Flow (with the left hand where a tune leaves the key) must give each chord's guide tones,
// its third and seventh, and not the opposite ones; extensions on top are fine. The Real Book writes sevenths, Flow jazz adds ninths.
struct Change { u32 root, quality, extensions; u32 want[3]; u32 want_count; u32 forbid[2]; };
void tune(u32 zone, u32 key, u32 flow, const Change* changes, u32 count) {
    u32 previous = 12, flow_from = 12;
    for (u32 i = 0; i < count; ++i) {
        const Change& ch = changes[i];
        if (previous == 12 || ch.root != previous) flow_from = previous;   // the player's rule
        const Chord c = make_held(zone, key, ch.root, ch.quality, ch.extensions, flow, flow_from);
        const auto show = [&](const char* what, u32 tone) {
            std::fprintf(stderr, "zone %u key %u flow %u change %u (root %u): %s %u in", zone, key, flow, i, ch.root, what, tone);
            for (u32 j = 0; j < c.count; ++j) std::fprintf(stderr, " %d", c.above[j]);
            std::fputc('\n', stderr);
        };
        for (u32 k = 0; k < ch.want_count; ++k) if (!has(c, static_cast<i32>(ch.want[k]))) { show("missing", ch.want[k]); std::abort(); }
        for (u32 f : ch.forbid) if (f && has(c, static_cast<i32>(f))) { show("unwanted", f); std::abort(); }
        previous = ch.root;
    }
}
void standards_follow_their_changes() {
    const u32 minor_key = left_modifier[3], dom = 1u << dom7, sev = 1u << seventh;   // the left keys: Minor, Dom7, 7th
    const u32 n = none;
    // Autumn Leaves, Bb major: Cm7 F7 Bbmaj7 Ebmaj7 Am7b5 D7b9 Gm7 (D7 is not in the key: Dom7 under the left thumb)
    const Change autumn[] = {{0, n, 0, {3, 10, 0}, 2, {4, 11}}, {5, n, 0, {4, 10, 0}, 2, {3, 11}}, {10, n, 0, {4, 11, 0}, 2, {3, 10}},
                             {3, n, 0, {4, 11, 0}, 2, {3, 10}}, {9, n, 0, {3, 6, 10}, 3, {4, 7}}, {2, n, dom, {4, 10, 0}, 2, {3, 11}}, {7, n, 0, {3, 10, 0}, 2, {4, 11}}};
    tune(1, 10, 2, autumn, 7);
    // Blue Bossa, C minor: Cm7 Fm7 Dm7b5 G7b9 Ebm7 Ab7 Dbmaj7 (the dominant, the borrowed minor, the secondary dominant and the Neapolitan)
    const Change bossa[] = {{0, n, 0, {3, 10, 0}, 2, {4, 11}}, {5, n, 0, {3, 10, 0}, 2, {4, 11}}, {2, n, 0, {3, 6, 10}, 3, {4, 7}}, {7, n, 0, {4, 10, 13}, 3, {3, 11}},
                            {3, minor_key, sev, {3, 10, 0}, 2, {4, 11}}, {8, n, dom, {4, 10, 0}, 2, {3, 11}}, {1, n, 0, {4, 11, 0}, 2, {3, 10}}};
    tune(2, 0, 2, bossa, 7);
    tune(8, 0, 2, bossa, 7);   // and the same in harmonic minor: the tonic is still a minor seventh, not minor-major
    // Fly Me to the Moon, A minor: Am7 Dm7 G7 Cmaj7 Fmaj7 Bm7b5 E7b9 Am
    const Change moon[] = {{9, n, 0, {3, 10, 0}, 2, {4, 11}}, {2, n, 0, {3, 10, 0}, 2, {4, 11}}, {7, n, dom, {4, 10, 0}, 2, {3, 11}}, {0, n, 0, {4, 11, 0}, 2, {3, 10}},
                           {5, n, 0, {4, 11, 0}, 2, {3, 10}}, {11, n, 0, {3, 6, 10}, 3, {4, 7}}, {4, n, 0, {4, 10, 13}, 3, {3, 11}}, {9, n, 0, {3, 0, 0}, 1, {4, 0}}};
    tune(2, 9, 2, moon, 8);
    // Satin Doll, C major: Dm7 G7 Em7 A7 Am7 D7 Abm7 Db7 Cmaj7 (A7, D7 and Db7 are dominants off the key; Abm7 is borrowed)
    const Change doll[] = {{2, n, 0, {3, 10, 0}, 2, {4, 11}}, {7, n, 0, {4, 10, 0}, 2, {3, 11}}, {4, n, 0, {3, 10, 0}, 2, {4, 11}}, {9, n, dom, {4, 10, 0}, 2, {3, 11}},
                           {9, n, 0, {3, 10, 0}, 2, {4, 11}}, {2, n, dom, {4, 10, 0}, 2, {3, 11}}, {8, minor_key, sev, {3, 10, 0}, 2, {4, 11}}, {1, n, dom, {4, 10, 0}, 2, {3, 11}},
                           {0, n, 0, {4, 11, 0}, 2, {3, 10}}};
    tune(1, 0, 2, doll, 9);
    // Take the A Train, C major: Cmaj7 D7 Dm7 G7
    const Change train[] = {{0, n, 0, {4, 11, 0}, 2, {3, 10}}, {2, n, dom, {4, 10, 0}, 2, {3, 11}}, {2, n, 0, {3, 10, 0}, 2, {4, 11}}, {7, n, 0, {4, 10, 0}, 2, {3, 11}}};
    tune(1, 0, 2, train, 4);
}
// Alt (the left key where Borrow was): a dominant seventh on any root, altered by what the other left keys name. The grammar, checked as a table:
// every row must hold in every scale, genre and key, since an altered dominant does not care what key it is in.
struct AltRow { u32 quality, extensions; u32 name; u32 notes[5]; u32 count; };
void alt_keys_make_the_altered_dominants() {
    const u32 A = 1u << alt;
    const u32 n = none;
    const AltRow rows[] = {
        {n, A, n_7b9, {4, 7, 10, 13, 0}, 4},                               // Alt alone: the flat nine
        {n, A | 1u << ninth, n_7b9, {4, 7, 10, 13, 0}, 4},                 // 9th: the flat nine, said out loud
        {n, A | 1u << add9, n_7s9, {4, 7, 10, 15, 0}, 4},                  // add9: the sharp nine
        {minor, A, n_7s9, {4, 7, 10, 15, 0}, 4},                           // Minor: its third is the sharp nine
        {n, A | 1u << add6, n_7s5, {4, 8, 10, 0, 0}, 3},                   // add6: the sharp five
        {dim, A, n_7b5, {4, 6, 10, 0, 0}, 3},                              // dim: the flat five
        {sus4, A, n_7s11, {4, 7, 10, 18, 0}, 4},                           // sus4: the sharp eleven
        {n, A | 1u << add9 | 1u << add6, n_7s5s9, {4, 8, 10, 15, 0}, 4},   // and they stack
        {n, A | 1u << ninth | 1u << add6, n_7s5b9, {4, 8, 10, 13, 0}, 4},
        {dim, A | 1u << add9, n_7b5s9, {4, 6, 10, 15, 0}, 4},
        {sus4, A | 1u << ninth, n_7b9s11, {4, 7, 10, 13, 18}, 5},
        {n, A | 1u << spice, n_7alt, {4, 10, 13, 15, 20}, 5},              // Spice: the full altered chord, no fifth
        {n, A | 1u << spice | 1u << add9, n_7alt, {4, 10, 13, 15, 20}, 5}, // and Spice says it all
        {n, A | 1u << seventh | 1u << dom7, n_7b9, {4, 7, 10, 13, 0}, 4}, // a dominant already: 7th and dom7 add nothing
        {major, A, n_7b9, {4, 7, 10, 13, 0}, 4}};
    for (const AltRow& row : rows)
        for (u32 zone = 0; zone <= scale_count; ++zone)
            for (u32 flow = 0; flow < flow_zones; ++flow)
                for (u32 root = 0; root < 12; root += 5) {
                    const Chord c = make_held(zone, root % 7, root, row.quality, row.extensions, flow, (root + 7) % 12);
                    require(c.name == row.name && c.count == row.count);
                    for (u32 i = 0; i < row.count; ++i) require(c.above[i] == static_cast<i32>(row.notes[i]));
                }
}
// The altered dominants of the charts, each as the keys that make it: the guide tones (third, seventh) and the alterations the symbol names.
void the_charts_altered_dominants_are_reachable() {
    const u32 A = 1u << alt;
    struct Symbol { const char* chart; u32 quality, extensions; u32 want[5]; u32 want_count; u32 forbid; };
    const Symbol symbols[] = {
        {"Blue Bossa G7#5(#9)", none, A | 1u << add9 | 1u << add6, {4, 8, 10, 3, 0}, 4, 1u << 7},
        {"Blue Bossa A7#9", none, A | 1u << add9, {4, 10, 3, 0, 0}, 3, 1u << 11},
        {"Black Orpheus E7b9", none, A, {4, 10, 1, 0, 0}, 3, 1u << 11},
        {"Footprints E7b5(#9)", dim, A | 1u << add9, {4, 6, 10, 3, 0}, 4, 1u << 7},
        {"Footprints F7#11", sus4, A, {4, 10, 6, 0, 0}, 3, 1u << 11},
        {"Beautiful Love A7#5", none, A | 1u << add6, {4, 8, 10, 0, 0}, 3, 1u << 7},
        {"Beautiful Love Bb7#11", sus4, A, {4, 10, 6, 0, 0}, 3, 1u << 11},
        {"Girl from Ipanema Gb7b5", dim, A, {4, 6, 10, 0, 0}, 3, 1u << 7},
        {"Girl from Ipanema D7b9(#11)", sus4, A | 1u << ninth, {4, 10, 1, 6, 0}, 4, 1u << 11},
        {"Black Diamond A7#5(b9)", none, A | 1u << ninth | 1u << add6, {4, 8, 10, 1, 0}, 4, 1u << 7}};
    for (const Symbol& sym : symbols) {
        const Chord c = make_held(1, 0, 7, sym.quality, sym.extensions, 2, 0);
        const u32 pcs = mask_of(c);
        for (u32 i = 0; i < sym.want_count; ++i) { if (!(pcs >> sym.want[i] & 1)) std::fprintf(stderr, "%s: missing %u\n", sym.chart, sym.want[i]); require(pcs >> sym.want[i] & 1); }
        require(!(pcs & sym.forbid));
    }
}
// Major held with 7th is the major seventh on every root in every scale: Major is an explicit ask, and the key's own seventh (a flat seven on a dominant
// degree) does not override it. Dom7 still gives the dominant seventh.
void major_with_seventh_is_always_major_seventh() {
    for (u32 zone = 0; zone <= scale_count; ++zone)
        for (u32 root = 0; root < 12; ++root) {
            const Chord m = make_held(zone, 0, root, major, 1u << seventh, 0, 12);
            require(has(m, 4) && has(m, 11) && !has(m, 10) && m.name == n_maj7);
            const Chord d = make_held(zone, 0, root, major, 1u << dom7, 0, 12);
            require(has(d, 4) && has(d, 10) && !has(d, 11));
        }
}
// Every combination of the twelve left keys, for every root, in several scales and genres: the chord and its four voicings stay sane.
void every_left_key_combination_makes_a_playable_chord() {
    const u32 scale_zones_tested[] = {0, 1, 2, 3, 4, 9, 11, 13, 19};
    const u32 flows[] = {0, 2, 4, 9};
    u32 chords = 0;
    for (u32 down = 0; down < 4096; ++down) {
        const u32 quality_key = quality_key_of(down);
        const u32 quality = quality_key ? left_modifier[quality_key - 1] : static_cast<u32>(none);
        const u32 extensions = extensions_of(down);
        for (u32 zone : scale_zones_tested)
            for (u32 flow : flows)
                for (u32 root = 0; root < 12; ++root) {
                    const Chord c = make_held(zone, root % 5, root, quality, extensions, flow, root == 0 ? 12 : (root + 5) % 12);
                    require(c.count <= 5 && c.name < 40);
                    for (u32 i = 0; i < c.count; ++i) {
                        require(c.above[i] > 0 && c.above[i] <= 24 && c.above[i] % 12 != 0);
                        for (u32 j = i + 1; j < c.count; ++j) require(c.above[i] % 12 != c.above[j] % 12);   // no tone twice
                    }
                    for (u32 spread = 0; spread < 4; ++spread) {
                        const Voicing v = voice(72 + static_cast<i32>(root), c, spread, false, nullptr, 0);
                        require(v.count >= 1 && v.count <= 8);
                        bool root_there = false;
                        for (u32 i = 0; i < v.count; ++i) {
                            require(v.note[i] >= 0 && v.note[i] <= 127);
                            if (i) require(v.note[i] >= v.note[i - 1]);                                 // ascending
                            for (u32 j = i + 1; j < v.count; ++j) require(v.note[i] != v.note[j]);       // no note twice
                            root_there = root_there || v.note[i] % 12 == (72 + root) % 12;
                        }
                        require(root_there);
                    }
                    ++chords;
                }
    }
    require(chords == 4096u * 9 * 4 * 12);
}
}
int main() {
    major_modes_give_the_textbook_chords();
    spice_depends_only_on_the_notes_above_the_root();
    spice_stays_in_the_scale_and_has_no_clusters();
    minor_dominants_take_the_flat_nine();
    major_with_seventh_is_always_major_seventh();
    alt_keys_make_the_altered_dominants();
    the_charts_altered_dominants_are_reachable();
    standards_follow_their_changes();
    transposing_the_key_changes_nothing();
    every_left_key_combination_makes_a_playable_chord();
    std::puts("Chord theory: the textbook modes, Spice across keys and scales, 7b9 dominants, transposition, and all 4096 left-key combinations");
}
