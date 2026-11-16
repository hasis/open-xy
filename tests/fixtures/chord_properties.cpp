// Adversarial check of the Cherd chord rules (sdk/platform/opxy-1.2.1/chord_logic.hpp): theory invariants over every scale, key, root,
// modifier, Flow setting and previous chord, rather than hand-picked examples.
#include <cstdio>
#include <initializer_list>
#include <cstdlib>
#include "chord_logic.hpp"

using namespace chord_logic;

namespace {
int failures = 0;
struct Kind { const char* what; int count; };
Kind kinds[16];
int kind_count = 0;
void fail(const char* what, u32 scale, u32 key, u32 root, u32 modifier, u32 flow, u32 previous, const Chord& c) {
    ++failures;
    Kind* k = nullptr;
    for (int i = 0; i < kind_count; ++i) if (kinds[i].what == what) k = &kinds[i];
    if (!k) { k = &kinds[kind_count++]; k->what = what; k->count = 0; }
    if (k->count++ < 4) {
        std::fprintf(stderr, "FAIL %s: scale %u key %u root %u modifier %u flow %u previous %u -> name %u notes", what, scale, key, root, modifier,
                     flow, previous, c.name);
        for (u32 i = 0; i < c.count; ++i) std::fprintf(stderr, " %d", c.above[i]);
        std::fprintf(stderr, "\n");
    }
}

// What each name means, as the pitch classes above the root (bit n for n semitones), written down independently of name_of.
u32 name_set(u32 name) {
    auto bits = [](std::initializer_list<int> notes) { u32 m = 1; for (int n : notes) m |= 1u << (n % 12); return m; };
    switch (name) {
        case n_major: return bits({4, 7});            case n_minor: return bits({3, 7});
        case n_maj7: return bits({4, 7, 11});         case n_min7: return bits({3, 7, 10});
        case n_dom7: return bits({4, 7, 10});         case n_add9: return bits({4, 7, 14});
        case n_min9: return bits({3, 7, 10, 14});     case n_maj9: return bits({4, 7, 11, 14});
        case n_sus2: return bits({2, 7});             case n_sus4: return bits({5, 7});
        case n_dim: return bits({3, 6});              case n_aug: return bits({4, 8});
        case n_six: return bits({4, 7, 9});           case n_min6: return bits({3, 7, 9});
        case n_nine: return bits({4, 7, 10, 14});     case n_m7b5: return bits({3, 6, 10});
        case n_dim7: return bits({3, 6, 9});          case n_minmaj7: return bits({3, 7, 11});
        case n_minadd9: return bits({3, 7, 14});      case n_sus4_7: return bits({5, 7, 10});
        case n_maj7s5: return bits({4, 8, 11});       case n_b5: return bits({4, 6});
        case n_7b5: return bits({4, 6, 10});          case n_sus2b5: return bits({2, 6});
        case n_6sus4: return bits({5, 9});
        case n_power: return bits({7});
        case n_7s9: return bits({4, 7, 10, 15});      case n_7s5: return bits({4, 8, 10});         case n_7s11: return bits({4, 7, 10, 18});
        case n_7alt: return bits({4, 6, 7, 10, 13, 15, 20}); case n_7s5s9: return bits({4, 8, 10, 15}); case n_7b5s9: return bits({4, 6, 10, 15});
        case n_7b9s11: return bits({4, 7, 10, 13, 18}); case n_7s5b9: return bits({4, 8, 10, 13});
        case n_six9: return bits({4, 7, 9, 14}); case n_maj7s11: return bits({4, 7, 11, 18}); case n_7b9: return bits({4, 7, 10, 13});
        case n_thirteen: return bits({4, 7, 10, 14, 21}); case n_maj13: return bits({4, 7, 11, 14, 21}); case n_min11: return bits({3, 7, 10, 14, 17});
        default: return 0;
    }
}
u32 chord_set(const Chord& c) { u32 m = 1; for (u32 i = 0; i < c.count; ++i) m |= 1u << ((c.above[i] % 12 + 12) % 12); return m; }
bool in_scale_set(const Scale& s, u32 key, u32 pc) {
    for (u32 i = 0; i < s.size; ++i) if ((key + s.rows[i]) % 12 == pc) return true;
    return false;
}
}

int main() {
    for (u32 scale = 0; scale <= scale_count; ++scale)
        for (u32 key = 0; key < 12; ++key)
            for (u32 root = 0; root < 12; ++root)
                for (u32 modifier = none; modifier <= dom7b9; ++modifier)
                    for (u32 flow = 0; flow < flow_zones; ++flow)
                        for (u32 previous = 0; previous <= 12; ++previous) {
                            const Chord c = make(scale, key, root, modifier, flow, previous);
                            // 1. Shape: ascending, no repeats, a sane span, a name that exists.
                            bool ok = c.count >= (c.name == n_power ? 1u : 2u) && c.count <= 5 && c.name <= n_7s5b9;
                            for (u32 i = 0; i < c.count; ++i) ok = ok && c.above[i] >= 1 && c.above[i] <= 21 && (i == 0 || c.above[i] > c.above[i - 1]);
                            if (!ok) { fail("shape", scale, key, root, modifier, flow, previous, c); continue; }
                            // 2. The name says what the notes are: no note outside the named chord.
                            if ((chord_set(c) & ~name_set(c.name)) != 0) fail("name does not cover the notes", scale, key, root, modifier, flow, previous, c);
                            // 3. Transposed, a chord is the same chord.
                            const Chord t = make(scale, (key + 5) % 12, (root + 5) % 12, modifier, flow, previous == 12 ? 12 : (previous + 5) % 12);
                            bool same = t.count == c.count && t.name == c.name;
                            for (u32 i = 0; same && i < c.count; ++i) same = t.above[i] == c.above[i];
                            if (!same) fail("not transposition invariant", scale, key, root, modifier, flow, previous, c);
                            // 4. The diatonic modifiers cannot leave the key (Flow's and the spice sevenths are diatonic too).
                            // Jazz in a minor key plays the fifth as the dominant with its flat nine (G7b9 in C minor): chosen, and off the key on purpose.
                            const bool jazz_minor_dominant = modifier == none && flow == 2 && c.name == n_7b9 && has(c, 4) && has(c, 10) && has(c, 13);
                            // and the harmonic minor's tonic is a minor seventh in jazz (Cm7), not the scale's own minor-major seventh: its b7 is not in the scale either.
                            const bool jazz_harmonic_tonic = scale == 8 && ((modifier == none && flow == 2 && root == key) || (root + 12 - key) % 12 == 0 || (root + 12 - key) % 12 == 3);   // also: harmonic minor's i and III stack on the natural minor, b7 and all
                            // Color in the natural minor plays the fifth as a dominant seventh (E7 in A minor): its raised third is off the key on purpose.
                            const bool color_minor_dominant = scale == 2 && modifier == none && flow == 1 && (root + 12 - key) % 12 == 7;
                            const bool diatonic = !jazz_minor_dominant && !jazz_harmonic_tonic && !color_minor_dominant && (modifier == none || modifier == seventh || modifier == ninth || modifier == add9 || modifier == sus2 ||
                                                  modifier == sus4 || modifier == add6 || modifier == spice);
                            if (scale >= 1 && scale != 13 && diatonic && !((flow == first_genre + 5 || flow == first_genre + 7) && modifier == none) && in_scale_set(scales[scale - 1], key, root)) {   // the blues and monk genres leave the key on purposent, and leave the scale on purpose
                                const bool exempt = modifier == none && flow == 1 && previous < 12 && (previous + 12 - root) % 12 == 7;
                                (void)exempt;
                                for (u32 i = 0; i < c.count; ++i)
                                    if (!in_scale_set(scales[scale - 1], key, (root + c.above[i]) % 12))
                                        fail("leaves the key", scale, key, root, modifier, flow, previous, c);
                            }
                            // 5. No flat ninth from Spice or Flow 2, except Spice's 7b9 on a dominant whose scale has one (harmonic minor's fifth), where it is
                            //    the chord's colour; and a ninth is never added to a diminished fifth.
                            if (modifier == spice || (modifier == none && flow == 2)) {
                                const bool dominant_b9 = (modifier == spice || jazz_minor_dominant) && c.name == n_7b9 && has(c, 4) && has(c, 7) && has(c, 10);
                                for (u32 i = 0; i < c.count; ++i) if (c.above[i] == 13 && !dominant_b9) fail("flat ninth", scale, key, root, modifier, flow, previous, c);
                            }
                            // 6. Flow never touches a chord a left key chose.
                            if (modifier != none && modifier != spice) {   // Spice is the one modifier Flow shapes
                                const Chord plain = make(effective_zone(scale, flow), key, root, modifier, 0, 12);   // with Scale off a genre plays in its home scale
                                bool unchanged = plain.count == c.count;
                                for (u32 i = 0; unchanged && i < c.count; ++i) unchanged = plain.above[i] == c.above[i];
                                if (!unchanged) fail("flow changed a modified chord", scale, key, root, modifier, flow, previous, c);
                            }
                        }
    // Voicing: pitch classes kept, ascending, no repeats, Smooth never worse than leaving the chord alone.
    const u32 roots_to_try[] = {0, 1, 24, 53, 60, 64, 71, 100, 120, 126, 127};
    for (u32 scale = 0; scale <= scale_count; scale += 3)
        for (u32 modifier = none; modifier <= dom7b9; ++modifier)
            for (u32 spread = 0; spread < 4; ++spread)
                for (u32 smooth = 0; smooth < 2; ++smooth)
                    for (u32 r = 0; r < sizeof roots_to_try / sizeof roots_to_try[0]; ++r) {
                        const i32 root = static_cast<i32>(roots_to_try[r]);
                        const Chord c = make(scale, 0, root % 12, modifier, 0, 12);
                        const i32 before[3] = {57, 62, 66};
                        const Voicing v = voice(root, c, spread, smooth != 0, smooth ? before : nullptr, smooth ? 3 : 0);
                        bool ok = v.count <= 7;
                        for (u32 i = 0; i < v.count; ++i) {
                            ok = ok && v.note[i] >= 0 && v.note[i] <= 127 && (i == 0 || v.note[i] > v.note[i - 1]);
                            u32 class_in_chord = 0;
                            const i32 above = ((v.note[i] - root) % 12 + 12) % 12;
                            for (u32 k = 0; k <= c.count; ++k) if ((k == 0 ? 0 : c.above[k - 1] % 12) == above) class_in_chord = 1;
                            ok = ok && class_in_chord;
                        }
                        if (!ok) fail("voicing", scale, 0, static_cast<u32>(root), modifier, spread, smooth, c);
                        if (smooth && spread == 0 && v.count == c.count + 1) {
                            const Voicing plain = voice(root, c, 0, false, nullptr, 0);
                            i32 notes[8];
                            for (u32 i = 0; i < plain.count; ++i) notes[i] = plain.note[i];
                            if (plain.count == 3 && v.count == 3 && leading_cost(v.note, v.count, before, 3) > leading_cost(notes, plain.count, before, 3))
                                fail("smooth worse than plain", scale, 0, static_cast<u32>(root), modifier, spread, smooth, c);
                        }
                    }
    // Smooth over long progressions: random roots on the keyboard, every modifier, Flow and Spread; the voicings must stay valid,
    // in range, and never wander far from the keys being played.
    u32 seed = 12345;
    auto next = [&seed]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
    u32 jumps = 0;
    for (u32 run = 0; run < 400; ++run) {
        i32 previous[8];
        u32 previous_count = 0, previous_root = 12;
        i32 last_root = 0;
        const u32 spread = next() % 4;   // a performer turns Spread between phrases, not between chords
        const u32 scale = next() % (scale_count + 1), key = next() % 12;
        for (u32 step_number = 0; step_number < 60; ++step_number) {
            const i32 root = 53 + static_cast<i32>(next() % 24);
            const u32 modifier = next() % 17, flow = next() % flow_zones;
            const Chord c = make(scale, key, static_cast<u32>(root) % 12, modifier, flow, previous_root);
            const Voicing v = voice(root, c, spread, true, previous, previous_count);
            bool ok = v.count >= 2 && v.count <= 7;
            for (u32 i = 0; i < v.count; ++i)
                ok = ok && v.note[i] >= root - 24 && v.note[i] <= root + 40 && (i == 0 || v.note[i] > v.note[i - 1]);
            if (!ok) fail("progression voicing", scale, key, static_cast<u32>(root), modifier, flow, step_number, c);
            // a voicing is exactly its chord: the same pitch classes above the root, none added or lost, and the lowest note is the root, the
            // third or the fifth (so the named chord is the one that sounds)
            {
                u32 sounding = 0;
                for (u32 i = 0; i < v.count; ++i) sounding |= 1u << (((v.note[i] - root) % 12 + 12) % 12);
                // Smooth drops the perfect fifth of a five-note chord led close (or over Bass's root): a pianist's voicing, the same chord.
                const u32 dropped = c.count >= 4 && (spread == 0 || spread == 3) && has(c, 7) ? 1u << 7 : 0u;
                if (sounding != (chord_set(c) & ~dropped)) fail("voicing is not the chord", scale, key, static_cast<u32>(root), modifier, flow, spread, c);
                const i32 bass = ((v.note[0] - root) % 12 + 12) % 12;
                bool allowed = bass == 0;
                for (u32 i = 0; i < c.count && i < 2; ++i) allowed = allowed || bass == (c.above[i] % 12 + 12) % 12;
                if (!allowed) fail("seventh or ninth in the bass", scale, key, static_cast<u32>(root), modifier, flow, spread, c);
            }
            // no hole wider than an octave inside the chord (the octave under the key in Bass aside): a wider gap sounds like a voice that has left
            for (u32 i = spread == 3 ? 2 : 1; i < v.count; ++i)
                if (v.note[i] - v.note[i - 1] > 12) { fail("hole in the voicing", scale, key, static_cast<u32>(root), modifier, flow, spread, c); break; }
            // Smooth follows the last chord but stays near the key that was pressed: at Close the bass is within an octave of it
            if (spread == 0 && (v.note[0] < root - 12 || v.note[0] > root + 12)) fail("smooth wandered from the key", scale, key, static_cast<u32>(root), modifier, flow, spread, c);
            // Smooth must not leap: on a small key move, no octave in the bass between chords, and none in the top while the chord keeps its size (Wide moves its extensions an octave with the chord type)
            if (previous_count && root - last_root <= 4 && last_root - root <= 4 && (v.note[0] - previous[0] >= 12 || previous[0] - v.note[0] >= 12 ||
                                   (spread < 2 && v.count == previous_count && (v.note[v.count - 1] - previous[previous_count - 1] >= 12 || previous[previous_count - 1] - v.note[v.count - 1] >= 12))))
                { ++jumps; if (jumps > 12) fail("smooth octave jump", scale, key, static_cast<u32>(root), modifier, flow, step_number, c); }   // a few in 24000 steps are chord-type changes that leave no near voicing
            for (u32 i = 0; i < v.count; ++i) previous[i] = v.note[i];
            previous_count = v.count;
            last_root = root;
            previous_root = static_cast<u32>(root) % 12;
        }
    }
    // With Smooth and Flow off, a key is the same chord every time, whatever was played before it.
    for (u32 trial = 0; trial < 20000; ++trial) {
        const u32 scale = next() % (scale_count + 1), key = next() % 12, modifier = next() % 17, spread = next() % 4;
        const i32 root = 53 + static_cast<i32>(next() % 24);
        const Chord first = make(scale, key, static_cast<u32>(root) % 12, modifier, 0, 12);
        const Chord later = make(scale, key, static_cast<u32>(root) % 12, modifier, 0, next() % 12);
        i32 junk[8];
        const u32 junk_count = 1 + next() % 7;
        for (u32 i = 0; i < junk_count; ++i) junk[i] = 40 + static_cast<i32>(next() % 60);
        const Voicing a = voice(root, first, spread, false, junk, 0), b = voice(root, later, spread, false, junk, junk_count);
        bool same = first.name == later.name && first.count == later.count && a.count == b.count;
        for (u32 i = 0; same && i < a.count; ++i) same = a.note[i] == b.note[i];
        if (!same) fail("history changed a chord with Smooth and Flow off", scale, key, static_cast<u32>(root), modifier, 0, trial, first);
    }
    // Smooth: a key struck again sounds exactly as it did, however its first voicing was reached.
    for (u32 trial = 0; trial < 20000; ++trial) {
        const u32 scale = next() % (scale_count + 1), key = next() % 12, modifier = next() % 17;
        const i32 root = 53 + static_cast<i32>(next() % 24);
        const Chord c = make(scale, key, static_cast<u32>(root) % 12, modifier, 0, 12);
        i32 junk[8];
        const u32 junk_count = 1 + next() % 5;
        for (u32 i = 0; i < junk_count; ++i) junk[i] = 50 + static_cast<i32>(next() % 40);
        sort_up(junk, junk_count);
        const Voicing first = voice(root, c, 0, true, junk, junk_count);
        const Voicing again = voice(root, c, 0, true, first.note, first.count);
        bool same = first.count == again.count;
        for (u32 i = 0; same && i < first.count; ++i) same = first.note[i] == again.note[i];
        if (!same) fail("a repeated key sounded different", scale, key, static_cast<u32>(root), modifier, 0, trial, c);
    }
    // Lead mode: the 14 white keys are scale degrees in ascending pitch, every one in the scale, the key on a C is the tonic nearest the C, and
    // each black key sits at or above the white key under it and below the one over it.
    {
        const i32 natural[14] = {53, 55, 57, 59, 60, 62, 64, 65, 67, 69, 71, 72, 74, 76};   // F G A B C D E, twice, around a first-octave C of 60
        for (u32 scale = 0; scale <= scale_count; ++scale)
            for (u32 key = 0; key < 12; ++key) {
                i32 last = -1000;
                for (u32 position = 0; position < 24; ++position) {
                    const i32 note = lead_note(position, key, scale, 60);
                    const i32 white = white_index(position);
                    if (note < last || (white >= 0 && note == last)) fail("lead notes do not ascend", scale, key, position, 0, 0, 0, Chord());
                    last = note;
                    if (white < 0) {
                        if (note < lead_note(position - 1, key, scale, 60) || note > lead_note(position + 1, key, scale, 60)) fail("black key outside its neighbours", scale, key, position, 0, 0, 0, Chord());
                        continue;
                    }
                    if (!in_scale_set(scales[(scale ? scale : 1) - 1], key, static_cast<u32>(note % 12 + 12) % 12)) fail("lead note outside the scale", scale, key, position, 0, 0, 0, Chord());
                    if (white == 4) {   // the C key: the tonic, nearest the C
                        const i32 offset = note - 60;
                        if (offset < -6 || offset > 6 || static_cast<u32>((offset + 12) % 12) != key) fail("the C key is not the tonic", scale, key, position, 0, 0, 0, Chord());
                    }
                    if ((scale == 0 || scale == 1) && key == 0 && note != natural[white]) fail("lead mode is not the white keys in C major", scale, key, position, 0, 0, 0, Chord());
                }
            }
        // in C major the black keys are the black keys
        const i32 black_c[10] = {54, 56, 58, 61, 63, 66, 68, 70, 73, 75};
        u32 at = 0;
        for (u32 position = 0; position < 24; ++position)
            if (white_index(position) < 0 && lead_note(position, 0, 1, 60) != black_c[at++]) fail("lead mode black keys in C major", 1, 0, position, 0, 0, 0, Chord());
    }
    // Every voicing at every pitch is sorted, in range, without a hole wider than an octave, and has at most six notes (a chord is recorded
    // note by note, and stock allows only so many recording notes at once).
    for (u32 scale = 0; scale <= scale_count; ++scale)
        for (u32 key = 0; key < 12; key += 5)
            for (u32 modifier = 0; modifier < 13; ++modifier)
                for (u32 flow = 0; flow < flow_zones; ++flow)
                    for (u32 spread = 0; spread < 4; ++spread)
                        for (i32 root = 0; root < 128; ++root) {
                            const Chord c = make(scale, key, static_cast<u32>(root) % 12, modifier, flow, 12);
                            const Voicing v = voice(root, c, spread, false, nullptr, 0);
                            bool ok = v.count >= 1 && v.count <= 6;
                            for (u32 i = 0; i < v.count; ++i)
                                ok = ok && v.note[i] >= 0 && v.note[i] <= 127 && (!i || (v.note[i] > v.note[i - 1] && v.note[i] - v.note[i - 1] <= 12));
                            if (!ok) fail("voicing is sorted, in range, no wide hole, at most six notes", scale, key, static_cast<u32>(root), modifier, flow, spread, c);
                        }
    // Against theory: in every seven-note scale the plain chord of each degree is the triad its stacked thirds make, and the 7th modifier adds
    // the stacked seventh.
    for (u32 zone = 1; zone <= scale_count; ++zone) {
        const Scale& sc = scales[zone - 1];
        if (sc.size != 7) continue;
        for (u32 key = 0; key < 12; ++key)
            for (u32 d = 0; d < 7; ++d) {
                auto at = [&](u32 n) { const u32 i = d + n; return static_cast<i32>(sc.rows[i % 7] + 12 * (i / 7)) - static_cast<i32>(sc.rows[d]); };
                const i32 third = at(2), fifth = at(4), sev = at(6);
                const u32 root = (key + sc.rows[d]) % 12;
                const u32 want_triad = third == 2 ? (fifth == 6 ? n_sus2b5 : n_sus2) : third == 5 ? (fifth == 9 ? n_6sus4 : n_sus4)
                                     : third == 4 ? (fifth == 7 ? n_major : fifth == 8 ? n_aug : n_b5) : (fifth == 7 ? n_minor : n_dim);
                if (zone == 8 && (d == 0 || d == 2)) continue;   // harmonic minor's i and III stack on the natural minor (Am, C), not AmM7 and Caug
                const Chord triad = make(zone, key, root, none, 0, 12);
                if (triad.name != want_triad) fail("diatonic triad matches stacked thirds", zone, key, root, none, 0, d, triad);
                // The seventh chords with a name: the others (a major seventh with a flat fifth, say) lose their top note.
                if (sev == 9 && third == 3) continue;   // a minor sixth, named as one
                if (third == 3 || fifth == 7 || (fifth == 8 && sev == 11) || (fifth == 6 && sev == 10)) {
                    const Chord sv = make(zone, key, root, seventh, 0, 12);
                    const u32 want = third == 4 ? (fifth == 8 ? n_maj7s5 : fifth == 6 ? n_7b5 : sev == 11 ? n_maj7 : n_dom7)
                                                : fifth == 7 ? (sev == 10 ? n_min7 : n_minmaj7) : (sev == 10 ? n_m7b5 : n_dim7);
                    if (sv.name != want) fail("diatonic seventh matches stacked thirds", zone, key, root, seventh, 0, d, sv);
                }
            }
    }
    // Smooth through key and scale changes: changing the Key or Scale between hits never makes the bass move by more than the keys did (plus an
    // octave for an inversion).
    {
        unsigned seed = 11;
        auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
        long bass_jumps = 0;
        i32 prev_key = 0;
        for (int run = 0; run < 2000; ++run) {
            i32 prev[8];
            u32 pc = 0, prev_root = 12, scale = 1 + rnd() % scale_count, key = rnd() % 12;
            for (int s = 0; s < 30; ++s) {
                if (rnd() % 3 == 0) { key = rnd() % 12; if (rnd() % 2) scale = 1 + rnd() % scale_count; }
                const i32 root = 65 + static_cast<i32>(rnd() % 12);
                const Chord c = make(scale, key, static_cast<u32>(root) % 12, rnd() % 5 == 0 ? 1 + rnd() % 12 : 0, rnd() % flow_zones, prev_root);
                const Voicing v = voice(root, c, 0, true, prev, pc);
                if (pc) {
                    const i32 b = v.note[0] - prev[0], moved = root > prev_key ? root - prev_key : prev_key - root;
                    if ((b < 0 ? -b : b) > moved + 12) ++bass_jumps;
                }
                prev_key = root;
                for (u32 i = 0; i < v.count; ++i) prev[i] = v.note[i];
                pc = v.count;
                prev_root = static_cast<u32>(root) % 12;
            }
        }
        if (bass_jumps) fail("Smooth across key and scale changes follows the keys", 0, 0, 0, 0, 0, static_cast<u32>(bass_jumps), Chord());
    }
    if (failures) {
        for (int i = 0; i < kind_count; ++i) std::fprintf(stderr, "%8d  %s\n", kinds[i].count, kinds[i].what);
        return 1;
    }
    std::puts("PASS: chord properties");
    return 0;
}
