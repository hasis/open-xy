#include <opxy/player.hpp>
#include "../../sdk/platform/opxy-1.2.1/chord_logic.hpp"

// Cherd as a note player: put it on any track and each key plays a whole chord on that track's own instrument. The two octaves of
// the OP-XY keyboard (F to E) split in two: the left octave picks the chord (silent keys: qualities and extensions, see
// chord_logic::left_modifier), the right octave plays roots. With no left key held a root gets the diatonic chord of the Key and
// Scale; Flow dresses it by genre. Notes outside the two octaves (from the sequencer) are roots. The logic is chord_logic.hpp, the
// same header as Cherd's, so both machines play the same chords.
// A press switches to the second page: Rhythm plays a held chord as a comp pattern or an arpeggio, at Rate, with Swing and Human feel.
namespace cherdp {
using opxy::u8;
using opxy::u16;
using opxy::u32;
using opxy::i32;
using opxy::player::Controls;
using opxy::player::Display;
using opxy::player::Plan;

// A held root: the key, how hard it was struck, the chord's Flow context and the settings it was built from, so a change to the
// modifiers or the controls can rebuild it (update()), and where its rhythm is.
struct Root {
    u8 note, velocity;             // note + 1, zero for an empty slot; velocity
    u8 flow_from;                  // the root before this one's first hit
    u8 key, scale, flow, spread;   // the settings the sounding chord was built with
    u8 rhythm;                     // and the rhythm it plays
    u16 modifiers;                 // the left keys down and the quality picked when it was built
    u16 latch;                     // the left keys down and the quality when it was struck: they stay with it until its key-up
    u8 dirty;                      // the left keys changed since
    u8 descending;                 // this chord strums from the top (alternate flips it per new root; a rebuild keeps it)
    u8 count, pitch[opxy::player::max_tones];   // the chord's tones, low to high
    u8 resound;                    // another root's release stopped one of those tones: strike them again
    u8 hit;                        // comp: 1 + the pattern hit due on this step, 0 for none
    u8 restrike;                   // comp: the sequencer stopped, so the chord sounds held again
    u8 index, falling, parity;     // arpeggio: the tone sounding, the direction of up-down, the swing pair's half
    u8 gated;                      // a gate is pending: at `off` the root rests until its next note
    u32 next, off;                 // steps of the player clock: the next arpeggio note, the gate's end
};

struct State {
    u16 down;          // bit per left key down, by position from the F
    u8 quality;        // 1 + position of the latest quality key still down, 0 for none
    u8 has_previous;   // a chord has played, for Flow
    u8 previous_root;  // that chord's root pitch class
    u8 previous_from;  // the Flow context it was struck with: a repeat of the same root keeps its colour (C G C C: Cmaj7 twice)
    u8 alternate;      // the next alternate strum's direction
    u8 shown;          // a chord has been played, for the page
    u8 root_class;     // the last chord's root pitch class and name
    u8 name;
    u8 last_flavor;    // 1 + position of the left key picked most recently and still down, 0 for none
    u8 keys[12];       // the note holding each left key, plus one; 0 when up
    u16 notes;         // the last chord as pitch classes above its root, bit 0 the root
    u32 window;        // the last chord as the notes it sounds in a 32-semitone window starting on a C, one bit a semitone
    u32 now;           // the player clock: stock player steps counted, 240 a quarter note
    u32 random;        // Human's scatter and the random arpeggio
    u32 bar;           // comp: where the song was in its bar (96ths of a quarter, 0..383) on the last step
    u8 playing;        // comp: the sequencer played on the last step
    u8 previous_count; // Smooth: the last chord struck, low to high
    i32 previous[8];
    Root roots[8];     // roots held: the stock player holds at most eight
};

namespace {
const u32 kF = 5;  // pitch class of the keyboard's first key
const char* const root_flat[12] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
const char* const root_sharp[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
// Fakebook symbols, in the order of chord_logic::Name: ^ major seventh, - minor, o diminished, O half-diminished, + augmented.
const char* const names[40] = {"", "-", "^7", "-7", "7", "ADD9", "-9", "^9", "SUS2", "SUS4", "o", "+", "6", "-6", "9",
                               "O7", "o7", "-^7", "-ADD9", "7SUS4", "^7+", "Mb5", "7b5", "2b5", "6SUS4", "13", "^13", "-11", "5", "69", "^#11", "7b9", "7#9", "7#5", "7#11", "7ALT", "7#5#9", "7b5#9", "7b9#11", "7#5b9"};
const char* const scale_names[chord_logic::scale_zones] = {"off", "major", "minor", "dor", "mixo", "lyd", "phr", "loc", "harm", "mel", "phrD", "pent", "mpent", "blues", "whole", "dimin",
                                     "mblue", "hmaj", "lydD", "alt", "dimHW", "hung", "dharm", "hira", "insen", "iwato", "kumoi", "nikr", "bopD", "bopM", "bopDo", "lydA", "mixb6", "loc2", "dorb2"};
const char* const flow_names[chord_logic::flow_zones] = {"off", "color", "jazz", "pop", "soul", "gosp", "bossa", "amb", "blues", "rock", "monk", "djang"};
// A header value has about 60 px, five letters: a marked voicing (strum up, down or alternate) shortens its shape so the mark fits.
const char* const spread_names[5] = {"close", "open", "wide", "bass", "smth"};
const char* const spread_marked[5] = {"clos", "open", "wide", "bass", "smth"};

u32 steps(i32 value, u32 count) {  // Q31 0..1 -> 0..count-1
    const u32 v = value < 0 ? 0u : static_cast<u32>(value) >> 16;
    const u32 step = (v * count) >> 15;
    return step < count ? step : count - 1;
}
// The Key control has 20 choices: the 12 keys round the circle of fifths, then "follow track 1" to "follow track 8". Following takes
// the Key, Scale and Flow of that track's Cherd Play (one level: a leader that itself follows is read as its own controls' fallback).
const u32 kKeys = 12, kKeyChoices = 20;
struct Settings { u32 key, scale, flow, leader; };   // leader: 1 + the track followed, 0 for none
Settings settings(const Controls& c) {
    const u32 pick = steps(c.value[0], kKeyChoices);
    Settings s = {chord_logic::key_of_zone(pick < kKeys ? pick : 0), chord_logic::scale_zone_of(c.value[1]), chord_logic::flow_zone_of(c.value[3]), 0};
    if (pick >= kKeys) {
        const u32 track = pick - kKeys;
        s.leader = track + 1;
        const i32* leader = c.peer_value[track];
        if ((c.peers >> track & 1) && steps(leader[0], kKeyChoices) < kKeys) {   // a leader that is itself following keeps this one on its own settings
            s.key = chord_logic::key_of_zone(steps(leader[0], kKeyChoices));
            s.scale = chord_logic::scale_zone_of(leader[1]);
            s.flow = chord_logic::flow_zone_of(leader[3]);
        }
    }
    return s;
}

// The Voicing control has 21 choices: the shape (close, open, wide, bass, smooth) and, within each, the strum (off, up, down,
// alternate), then lead: every key plays one note locked to the Key and Scale (the 14 white keys are scale degrees, the key under C
// always the tonic). Smooth is close, led from the last chord to the nearest inversion (chord_logic::voice).
const u32 kVoicings = 21, kLead = 20, kSmooth = 4;
u32 voicing_of(const Controls& c) { return steps(c.value[2], kVoicings); }

// Rhythm, the second page's first control: off; four comp patterns and la pompe, each striking a held chord again on the bar while
// the sequencer plays (stopped, the chord is struck once); or an arpeggio of the held chord, up, down, up and down, or at random, on
// its own clock (the stock player steps, which follow the tempo whether the sequencer plays or not), over one, two or three octaves:
// the chord again 12 and 24 semitones up, as Cherd's ARP OCTAVES on the OP-1 Field.
const u32 kRhythms = 18, kPompe = 5, kArp = 6;
const u32 kArpUp = 0, kArpDown = 1, kArpUpDown = 2, kArpRandom = 3;   // arp_mode()
const char* const rhythm_names[kRhythms] = {"off", "stab", "chrl", "pump", "sync", "pompe", "up", "up2", "up3", "down", "down2", "down3",
                                            "updn", "updn2", "updn3", "rand", "rand2", "rand3"};
u32 rhythm_of(const Controls& c) { return steps(c.value[4], kRhythms); }
bool is_comp(u32 rhythm) { return rhythm >= 1 && rhythm < kArp; }
bool is_arp(u32 rhythm) { return rhythm >= kArp; }
u32 arp_mode(u32 rhythm) { const u32 r = rhythm - kArp; return r >= 9 ? 3 : r >= 6 ? 2 : r >= 3 ? 1 : 0; }
u32 arp_octaves(u32 rhythm) { return rhythm - kArp - 3 * arp_mode(rhythm) + 1; }
// Rate: the arpeggio's note length in player steps (240 a quarter note): a quarter, an eighth, an eighth triplet, a sixteenth, a
// sixteenth triplet, a thirty-second.
const u32 kRates = 6;
const u16 rate_steps[kRates] = {240, 120, 80, 60, 40, 30};
const char* const rate_names[kRates] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
const char* const swing_names[3] = {"even", "swing", "trip"};
const char* const human_names[3] = {"tight", "loose", "drunk"};
u32 swing_of(const Controls& c) { return steps(c.value[6], 3); }
// Gate, the Shift row's one control (Shift + the 1st knob): how much of an arpeggio note sounds, a quarter, a half, three quarters or all
// of it (legato). Shift values are not saved with the project: it comes back at three quarters.
const u32 kGates = 4, kLegato = 3;
const char* const gate_names[kGates] = {"g1/4", "g1/2", "g3/4", "leg"};
u32 gate_of(const Controls& c) { return opxy::player::choice(c.shift_value[0], kGates); }
u32 human_of(const Controls& c) { return steps(c.value[7], 3); }

// Comp patterns, after Cherd on the OP-1 Field. A hit: `at` = 96ths of a quarter note within the bar (384 a bar), sounded `early` ms
// before it (a grace stroke); accent in %; gate in ms (0 = held to the next hit); the pick-hand direction (0 = the Voicing's strum,
// kDown low to high, kUp high to low); bass = only the two lowest tones; rake = ms per string (0 = the strum control's).
const u8 kTogether = 0, kDown = 1, kUp = 2;
struct Hit { u16 at; u8 early, accent; u16 gate; u8 dir, bass, rake; };
const Hit kStab[] = {{48, 0, 100, 120, 0, 0, 0}, {144, 0, 100, 120, 0, 0, 0}, {240, 0, 100, 120, 0, 0, 0}, {336, 0, 100, 120, 0, 0, 0}};   // "and" of every beat
const Hit kCharleston[] = {{0, 0, 100, 300, 0, 0, 0}, {144, 0, 100, 200, 0, 0, 0}};                                                     // 1, "and" of 2
const Hit kPump[] = {{0, 0, 100, 300, 0, 0, 0}, {96, 0, 100, 300, 0, 0, 0}, {192, 0, 100, 300, 0, 0, 0}, {288, 0, 100, 300, 0, 0, 0}};    // four on the floor
const Hit kSync[] = {{0, 0, 100, 250, 0, 0, 0}, {72, 0, 100, 250, 0, 0, 0}, {144, 0, 100, 250, 0, 0, 0}, {240, 0, 100, 250, 0, 0, 0}};    // 1, a-of-1, and-of-2, and-of-3
// La pompe, measured on the Field from Nousche Rosenberg's "La Pompe Lesson" (~168 BPM): on 1 and 3 a quick bass upstroke ~35 ms
// before the beat, then a full downstroke raked ~15 ms per string ringing ~110 ms; on 2 and 4 the damped "chick", ~60 ms.
const Hit kPompeHits[] = {{0, 35, 55, 25, kUp, 1, 6}, {0, 0, 95, 110, kDown, 0, 15}, {96, 0, 100, 60, kDown, 0, 8},
                          {192, 35, 55, 25, kUp, 1, 6}, {192, 0, 95, 110, kDown, 0, 15}, {288, 0, 100, 60, kDown, 0, 8}};
struct Pattern { const Hit* hits; u32 count; };
const Pattern kPatterns[kArp] = {{nullptr, 0}, {kStab, 4}, {kCharleston, 2}, {kPump, 4}, {kSync, 4}, {kPompeHits, 6}};
const u32 kBar = 384;

// Strum speed follows how hard the key was struck (on a square-root curve): the player steps between the notes of a strummed chord run from
// kStrumSlow at velocity 0 to kStrumFast at 127. A step is about 2 ms at 120 BPM (measured on the device from the MIDI out: 6 steps came out
// 12 ms apart), so the soft end is about 56 ms between notes and the hard end about 16 ms. The calibration knobs, tuned on the device.
const u32 kStrumSlow = 28, kStrumFast = 8;
// The square root of velocity / 127, scaled to 0..127: a soft strike (most keys land at 7 to 12) still sits well apart from a medium one.
u32 velocity_curve(u32 velocity) {
    const u32 target = (velocity > 127 ? 127 : velocity) * 127;
    u32 low = 0, high = 127;
    while (low < high) { const u32 mid = (low + high + 1) / 2; if (mid * mid <= target) low = mid; else high = mid - 1; }
    return low;
}
u32 strum_step(u32 velocity) { return kStrumSlow - (kStrumSlow - kStrumFast) * velocity_curve(velocity) / 127; }

// Milliseconds as player steps and as 96ths of a quarter note at the tempo, with 32-bit products only: the firmware links no divide.
// ms * bpm_x10 / 2500 and / 6250, by reciprocals; ms <= 300 and bpm_x10 <= 3000 keep the products below 2^31.
u32 tempo_x10(const Controls& c) { const u32 t = c.transport.bpm_x10; return t >= 200 && t <= 3000 ? t : 1200; }
u32 ms_steps(const Controls& c, u32 ms) { if (!ms) return 0; const u32 s = (ms * tempo_x10(c) * 1677u) >> 22; return s ? s : 1; }
u32 ms_ticks(const Controls& c, u32 ms) { return (ms * tempo_x10(c) * 671u) >> 22; }
u32 mod_bar(u32 ticks) {   // ticks % 384 by shifted subtraction
    for (int shift = 20; shift >= 0; --shift) if (ticks >= kBar << shift) ticks -= kBar << shift;
    return ticks;
}
u32 below(u32 value, u32 limit) { while (value >= limit) value -= limit; return value; }   // value % limit for small quotients
bool reached(u32 now, u32 at) { return static_cast<i32>(now - at) >= 0; }

// Human: a little scatter of velocity and timing per string, and the whole hand a touch late (tight, loose, drunk).
u32 next_random(State& s) { s.random = s.random * 1103515245u + 12345u; return s.random >> 16; }
i32 scatter(State& s, u32 range) { return range ? static_cast<i32>((next_random(s) * (2 * range + 1)) >> 16) - static_cast<i32>(range) : 0; }
const u8 human_velocity[3] = {0, 8, 18}, human_steps[3] = {0, 2, 7};
u8 humanize(State& s, u32 velocity, u32 human) {
    const i32 v = static_cast<i32>(velocity) + scatter(s, human_velocity[human]);
    return static_cast<u8>(v < 1 ? 1 : v > 127 ? 127 : v);
}

// Swing moves off-beats late: eighth off-beats by the full amount (swing about 58%, triplet two thirds), sixteenth off-beats by half.
// La pompe has no off-beats: there swing lays the chick (2 and 4) back a little.
u32 hit_at(const Hit& hit, u32 rhythm, u32 swing) {
    static const u8 amount[3] = {0, 8, 16};
    const u32 shift = amount[swing];
    if (rhythm == kPompe) return below(hit.at, 192) == 96 ? hit.at + shift / 4 : hit.at;
    if (below(hit.at, 96) == 48) return hit.at + shift;
    if (below(hit.at, 48) == 24) return hit.at + shift / 2;
    return hit.at;
}
// An arpeggio note's length: a swung pair shares two notes' time, the first half long. long = R * (1, 1.16, 1.34).
u32 arp_length(u32 rate, u32 swing, bool second) {
    static const u8 amount[3] = {0, 5, 11};
    const u32 first = rate + ((rate * amount[swing]) >> 5);
    return second ? 2 * rate - first : first;
}

struct Text {  // bounded, always terminated
    char* out;
    u32 size, length;
    Text& operator<<(const char* s) {
        while (*s && length + 1 < size) out[length++] = *s++;
        out[length] = 0;
        return *this;
    }
};
template <u32 N> Text text(char (&out)[N]) { out[0] = 0; return Text{out, N, 0}; }

int left_key(u32 note, u32 lowest_key) {
    return note >= lowest_key && note < lowest_key + 12 ? static_cast<int>(note - lowest_key) : -1;
}
}

namespace {
// What a root sounds under the current modifiers and controls.
struct Built { chord_logic::Chord chord; chord_logic::Voicing voicing; Settings now; u32 choice; bool lead; };
Built build(const State& state, const Controls& controls, u32 note, u32 flow_from, u16 latch) {
    Built b = {};
    b.now = settings(controls);
    b.choice = voicing_of(controls);
    b.lead = b.choice == kLead;
    if (b.lead) {   // one scale note for the key, as the Cherd synth's lead mode: a white key its degree, a black key the semitone above the white below
        const i32 pitch = chord_logic::lead_note(note - controls.lowest_key, b.now.key, b.now.scale, static_cast<i32>(controls.lowest_key) + 7);
        if (pitch >= 0 && pitch <= 127) b.voicing.note[b.voicing.count++] = pitch;
        return b;
    }
    // Flavours down at the strike stay with the root (latch); ones pressed after are momentary and win while down.
    const u32 quality = state.quality ? state.quality : static_cast<u32>(latch >> 12);
    b.chord = chord_logic::make_held(
        b.now.scale, b.now.key, note % 12,
        quality ? chord_logic::left_modifier[quality - 1] : static_cast<u32>(chord_logic::none),
        chord_logic::extensions_of(state.down | (latch & 0xfff)), b.now.flow, flow_from);
    const u32 shape = b.choice / 4;
    const bool smooth = shape == kSmooth;
    // Chords sound an octave under the key pressed: the right octave's own register is thin, and an octave down the bass shape's
    // root lands on a real bass (as on the Field).
    b.voicing = chord_logic::voice(static_cast<i32>(note) - 12, b.chord, smooth ? 0 : shape, smooth, state.previous, state.previous_count);
    return b;
}
// The arpeggio's tones: the chord, then again an octave or two up (each copy whole, kept within MIDI), low to high.
u32 arp_size(const Root& root) {
    if (!is_arp(root.rhythm) || !root.count) return root.count;
    u32 octaves = arp_octaves(root.rhythm);
    while (octaves > 1 && root.pitch[root.count - 1] + 12u * (octaves - 1) > 127u) --octaves;
    return root.count * octaves;
}
u8 arp_pitch(const Root& root, u32 index) {
    u32 up = 0;
    while (index >= root.count) { index -= root.count; up += 12; }
    return static_cast<u8>(root.pitch[index] + up);
}
// The chord's tones, low to high, kept in the root for its rhythm and rebuilds.
void keep(Root& root, const Built& b) {
    root.count = 0;
    for (u32 i = 0; i < b.voicing.count && root.count < opxy::player::max_tones; ++i)
        if (b.voicing.note[i] >= 0 && b.voicing.note[i] <= 127) root.pitch[root.count++] = static_cast<u8>(b.voicing.note[i]);
    for (u32 i = 1; i < root.count; ++i)   // low to high
        for (u32 j = i; j > 0 && root.pitch[j - 1] > root.pitch[j]; --j) { const u8 t = root.pitch[j]; root.pitch[j] = root.pitch[j - 1]; root.pitch[j - 1] = t; }
    if (root.index >= arp_size(root)) root.index = 0;
}
// A flavour over a held chord led by Smooth keeps its shape: tones still in the chord stay where they sound, gone ones go, and a new
// one lands above the lowest kept tone where the leading rule (leading_cost) likes it best, so the chord does not jump to another
// inversion and back when the key is let go (C F A + 7th is C F A E). `fresh` gives the pitch classes; the result replaces it.
void keep_shape(const Root& sounding, Root& fresh) {
    u32 want = 0, got = 0;
    for (u32 i = 0; i < fresh.count; ++i) want |= 1u << (fresh.pitch[i] % 12);
    i32 current[8], out[8];
    u32 m = 0;
    for (u32 i = 0; i < sounding.count; ++i) {
        current[i] = sounding.pitch[i];
        if (want >> (current[i] % 12) & 1) { out[m++] = current[i]; got |= 1u << (current[i] % 12); }
    }
    if (!m) return;
    const i32 low = out[0], high = current[sounding.count - 1];
    for (u32 i = 0; i < fresh.count && m < 8; ++i) {
        const u32 pc = fresh.pitch[i] % 12;
        if (got >> pc & 1) continue;
        got |= 1u << pc;
        i32 best = -1, best_cost = 1 << 30;
        for (i32 p = low + 1; p <= high + 12 && p < 128; ++p) {
            if (static_cast<u32>(p) % 12 != pc) continue;
            i32 trial[8];
            for (u32 k = 0; k < m; ++k) trial[k] = out[k];
            trial[m] = p;
            chord_logic::sort_up(trial, m + 1);
            const i32 cost = chord_logic::leading_cost(trial, m + 1, current, sounding.count);
            if (cost < best_cost) { best_cost = cost; best = p; }
        }
        if (best >= 0) { out[m++] = best; chord_logic::sort_up(out, m); }
    }
    fresh.count = static_cast<u8>(m);
    for (u32 i = 0; i < m; ++i) fresh.pitch[i] = static_cast<u8>(out[i]);
}
// The whole chord, each tone delayed by its place in the strum: off sounds them together, up from the lowest, down from the highest.
void strike(State& state, const Root& root, u32 style, u32 velocity, u32 human, Plan& plan) {
    plan.count = 0;
    const bool down = style == 2 || (style == 3 && root.descending);
    const u32 lag = human_steps[human] ? (next_random(state) * (human_steps[human] + 1u)) >> 16 : 0;
    for (u32 i = 0; i < root.count; ++i) {
        opxy::player::Tone& tone = plan.tones[plan.count++];
        tone.pitch = root.pitch[i];
        tone.velocity = human ? humanize(state, velocity, human) : static_cast<u8>(velocity);
        const i32 at = static_cast<i32>(style == 0 ? 0 : (down ? root.count - 1 - i : i) * strum_step(velocity) + lag) + (i ? scatter(state, human_steps[human]) : 0);
        tone.delay = static_cast<u16>(at < 0 ? 0 : at);
    }
}
// A comp pattern's hit: the whole chord, or its two lowest strings, raked in the hit's direction or the Voicing's strum.
void comp_strike(State& state, const Controls& controls, const Root& root, const Hit& hit, Plan& plan) {
    const u32 human = human_of(controls), style = voicing_of(controls) % 4;
    u32 velocity = root.velocity * hit.accent / 100u;
    velocity = velocity < 1 ? 1 : velocity > 127 ? 127 : velocity;
    plan.count = 0;
    const u32 count = hit.bass && root.count > 2 ? 2 : root.count;
    const bool down = hit.dir ? hit.dir == kUp : style == 2 || (style == 3 && root.descending);
    const u32 gap = hit.dir ? ms_steps(controls, hit.rake) : style ? strum_step(velocity) : 0;
    const u32 lag = human_steps[human] ? (next_random(state) * (human_steps[human] + 1u)) >> 16 : 0;
    for (u32 i = 0; i < count; ++i) {
        opxy::player::Tone& tone = plan.tones[plan.count++];
        tone.pitch = root.pitch[down ? count - 1 - i : i];
        tone.velocity = humanize(state, velocity, human);
        const i32 at = static_cast<i32>(i * gap + lag) + (i ? scatter(state, human_steps[human]) : 0);
        tone.delay = static_cast<u16>(at < 0 ? 0 : at);
    }
}
// The arpeggio's first tone for a fresh press, and the one after `index`.
u32 arp_first(State& state, const Root& root, u32 rhythm) {
    const u32 mode = arp_mode(rhythm), n = arp_size(root);
    if (mode == kArpDown) return n - 1;
    if (mode == kArpRandom) return (next_random(state) * n) >> 16;
    return 0;
}
void arp_advance(State& state, Root& root, u32 rhythm) {
    const u32 n = arp_size(root), mode = arp_mode(rhythm);
    if (n < 2) { root.index = 0; return; }
    if (root.index >= n) root.index = static_cast<u8>(n - 1);   // a re-voiced chord with fewer tones
    if (mode == kArpUp) root.index = static_cast<u8>(root.index + 1u < n ? root.index + 1u : 0u);
    else if (mode == kArpDown) root.index = static_cast<u8>(root.index ? root.index - 1 : n - 1);
    else if (mode == kArpUpDown) {   // bounce, without playing the top or bottom twice
        if (root.falling) { if (root.index) --root.index; else { root.falling = 0; root.index = 1; } }
        else if (root.index + 1u < n) ++root.index;
        else { root.falling = 1; root.index = static_cast<u8>(n - 2); }
    } else {   // random, never the same tone twice in a row
        const u32 pick = (next_random(state) * (n - 1)) >> 16;
        root.index = static_cast<u8>(pick >= root.index ? pick + 1 : pick);
    }
}
// Sound the arpeggio's current tone and schedule the next one and the gate's end (Gate, three quarters unless set).
void arp_note(State& state, const Controls& controls, Root& root, Plan& plan) {
    const u32 human = human_of(controls);
    const u32 length = arp_length(rate_steps[steps(controls.value[5], kRates)], swing_of(controls), root.parity != 0);
    root.parity = static_cast<u8>(!root.parity);
    plan.count = 1;
    plan.tones[0].pitch = arp_pitch(root, root.index);
    plan.tones[0].velocity = humanize(state, root.velocity, human);
    const u32 lag = human_steps[human] ? (next_random(state) * (human_steps[human] + 1u)) >> 16 : 0;
    plan.tones[0].delay = static_cast<u16>(lag);
    root.next = state.now + length;
    const u32 gate = gate_of(controls);
    root.off = state.now + lag + ((length * (gate + 1)) >> 2);
    root.gated = gate != kLegato;
}
// A rest that keeps the root held: the SDK releases a root whose plan is empty, so the gate's end replaces its tones with a silent
// one far in the future, and the next note or hit replaces that.
// ponytail: a held chord whose rest is never replaced (rhythm stopped) would sound its root after 65535 steps (about 2 minutes at
// 120 BPM); the transport stopping re-strikes comp chords, so only a gate left pending forever could reach it.
void rest(const Root& root, Plan& plan) {
    plan.count = 1;
    plan.tones[0] = {static_cast<u8>(root.note - 1), 1, 0xffff};
}
u16 modifiers_of(const State& state) { return static_cast<u16>(state.down | (state.quality << 12)); }
// What the page shows for the chord that has just been made.
void show(State& state, const Built& b, u32 note) {
    u32 mask = 0;
    for (u32 i = 0; i < b.voicing.count; ++i) mask |= 1u << ((static_cast<u32>(b.voicing.note[i]) + 12 - note % 12) % 12);
    state.notes = static_cast<u16>(mask);
    // the window starts on a C: the one under the lowest note, or an octave or two higher when that shows more of a wide chord
    const u32 lowest = (static_cast<u32>(b.voicing.note[0]) / 12) * 12;
    u32 best_visible = 0;
    for (u32 candidate = lowest; candidate <= lowest + 24; candidate += 12) {
        u32 bits = 0, visible = 0;
        for (u32 i = 0; i < b.voicing.count; ++i) {
            const u32 n = static_cast<u32>(b.voicing.note[i]);
            if (n >= candidate && n < candidate + 32) { bits |= 1u << (n - candidate); ++visible; }
        }
        if (visible > best_visible) { best_visible = visible; state.window = bits; }
    }
    state.shown = 1;
    state.root_class = static_cast<u8>(note % 12);
    state.name = static_cast<u8>(b.chord.name);
}
void lead_from(State& state, const Root& root) {   // Smooth leads the next chord from this one
    state.previous_count = root.count;
    for (u32 i = 0; i < root.count; ++i) state.previous[i] = root.pitch[i];
}
bool share_pitch(const Root& a, const Root& b) {
    for (u32 i = 0; i < a.count; ++i)
        for (u32 j = 0; j < b.count; ++j)
            if (a.pitch[i] == b.pitch[j]) return true;
    return false;
}
void modifiers_changed(State& state) {
    for (Root& root : state.roots) if (root.note) root.dirty = 1;
}
// The first update of each player step: advance the clock and mark the comp hits the song has just reached, or the chords to sound
// held again when the sequencer stops.
void step(State& state, const Controls& controls) {
    ++state.now;
    const u32 rhythm = rhythm_of(controls);
    const bool playing = controls.transport.playing;
    if (playing) {
        const u32 bar = mod_bar(controls.transport.ticks96);
        const u32 last = state.playing ? state.bar : bar ? bar - 1 : kBar - 1;
        if (is_comp(rhythm) && bar != last) {
            const Pattern& p = kPatterns[rhythm];
            const u32 swing = swing_of(controls);
            for (u32 k = 0; k < p.count; ++k) {
                const u32 at = mod_bar(hit_at(p.hits[k], rhythm, swing) + kBar - ms_ticks(controls, p.hits[k].early));
                const bool crossed = last < bar ? at > last && at <= bar : at > last || at <= bar;
                if (crossed)
                    for (Root& root : state.roots) if (root.note && root.spread != kLead) root.hit = static_cast<u8>(k + 1);
            }
        }
        state.bar = bar;
    } else if (state.playing) {
        for (Root& root : state.roots) if (root.note && is_comp(root.rhythm)) root.restrike = 1;
    }
    state.playing = playing;
}
}

bool press(State& state, const Controls& controls, u32 note, u32 velocity, Plan& plan) {
    plan.count = 0;
    if (note > 127 || velocity > 127) return true;
    const bool lead = voicing_of(controls) == kLead;
    if (lead && (note < controls.lowest_key || note >= controls.lowest_key + 24)) return false;   // outside the keyboard: the note plays as it is
    const int key = lead ? -1 : left_key(note, controls.lowest_key);
    if (key >= 0) {   // a left key picks the chord and does not sound; ignore a repeat until this key is released
        if (state.keys[key]) return true;
        state.keys[key] = static_cast<u8>(note + 1);
        state.down |= static_cast<u16>(1u << key);
        state.last_flavor = static_cast<u8>(key + 1);
        if (chord_logic::is_quality(chord_logic::left_modifier[key])) state.quality = static_cast<u8>(key + 1);
        modifiers_changed(state);
        return true;
    }
    Root* slot = nullptr;   // a root struck again keeps its slot; a new one takes a free one
    for (Root& root : state.roots) if (root.note == note + 1) slot = &root;
    if (!slot) for (Root& root : state.roots) if (!root.note) { slot = &root; break; }
    if (!slot) return true;   // eight roots are already held
    const u32 root_class = note % 12;
    const u32 flow_from = !state.has_previous ? 12 : root_class != state.previous_root ? state.previous_root : state.previous_from;
    const u16 latch = modifiers_of(state);
    const Built b = build(state, controls, note, flow_from, latch);
    Root root = {};
    root.note = static_cast<u8>(note + 1);
    keep(root, b);
    if (!root.count) return false;   // every tone fell outside MIDI: the key plays as it is
    const u32 rhythm = b.lead ? 0 : rhythm_of(controls);
    root.descending = state.alternate != 0;
    root.velocity = static_cast<u8>(velocity);
    root.flow_from = static_cast<u8>(flow_from);
    root.key = static_cast<u8>(b.now.key); root.scale = static_cast<u8>(b.now.scale); root.flow = static_cast<u8>(b.now.flow);
    root.spread = static_cast<u8>(b.choice);
    root.rhythm = static_cast<u8>(rhythm);
    root.modifiers = latch;
    root.latch = latch;
    if (is_arp(rhythm)) {   // the arpeggio's first note now, the rest on the player clock
        root.index = static_cast<u8>(arp_first(state, root, rhythm));
        arp_note(state, controls, root, plan);
    } else if (is_comp(rhythm)) {   // comp: the press is the pattern's hit on the one (or its first hit), short, not a held chord
        const Pattern& p = kPatterns[rhythm];
        const Hit* first = &p.hits[0];
        for (u32 k = 0; k < p.count; ++k) if (p.hits[k].at == 0 && !p.hits[k].early) { first = &p.hits[k]; break; }
        comp_strike(state, controls, root, *first, plan);
        u32 last = 0;
        for (u32 i = 0; i < plan.count; ++i) if (plan.tones[i].delay > last) last = plan.tones[i].delay;
        root.gated = first->gate != 0;
        root.off = state.now + last + ms_steps(controls, first->gate);
    } else {
        strike(state, root, b.choice % 4, velocity, human_of(controls), plan);
    }
    state.alternate = static_cast<u8>(!state.alternate);
    *slot = root;
    if (b.lead) { state.shown = 0; return true; }   // a lead note is no chord: the page keeps the notes lit, with no name
    state.has_previous = 1;
    state.previous_root = static_cast<u8>(root_class);
    state.previous_from = static_cast<u8>(flow_from);
    lead_from(state, root);
    show(state, b, note);
    return true;
}

bool release(State& state, u32 note) {
    for (u32 key = 0; key < 12; ++key)
        if (state.keys[key] == note + 1) {
            state.keys[key] = 0;
            state.down &= static_cast<u16>(~(1u << key));
            if (state.quality == key + 1) state.quality = static_cast<u8>(chord_logic::quality_key_of(state.down));
            if (state.last_flavor == key + 1) {   // fall back to the highest left key still down
                u32 next = 0;
                for (u32 k = 0; k < 12; ++k)
                    if (state.down >> k & 1) next = k + 1;
                state.last_flavor = static_cast<u8>(next);
            }
            modifiers_changed(state);
            return true;
        }
    for (Root& root : state.roots) {
        if (root.note != note + 1) continue;
        const Root gone = root;
        root = Root{};
        // Stock stops the released pitches outright, so a held chord sharing one is struck again on the next update. An arpeggio
        // sounds its next note anyway.
        for (Root& other : state.roots) if (other.note && !is_arp(other.rhythm) && share_pitch(other, gone)) other.resound = 1;
    }
    return false;   // a root: stock releases its chord
}

// The SDK calls update after each input event and before every player step (Controls.step on the first call of a step), draining
// changes until it returns false. A modifier pressed or released, or a control turned (or a leader's), rebuilds every held root; then
// each root's rhythm: a comp hit, the end of a gate, the next arpeggio note.
bool update(State& state, const Controls& controls, opxy::player::Update& change) {
    if (controls.step) step(state, controls);
    const Settings now = settings(controls);
    const u32 spread = voicing_of(controls);
    const u32 rhythm = spread == kLead ? 0 : rhythm_of(controls);
    for (Root& root : state.roots) {
        if (!root.note) continue;
        const u32 note = root.note - 1u;
        change.root = note;
        change.mode = opxy::player::Replace;
        if (root.resound && !root.dirty) {   // the same tones at once, no strum: only the ones cut need to come back
            root.resound = 0;
            change.plan.count = root.count;
            for (u32 i = 0; i < root.count; ++i) change.plan.tones[i] = {root.pitch[i], root.velocity, 0};
            if (root.count) return true;
            continue;
        }
        root.resound = 0;   // a rebuild below strikes the whole chord anyway
        const bool same = root.key == now.key && root.scale == now.scale && root.flow == now.flow && root.spread == spread;
        if (!same || root.dirty || root.rhythm != rhythm) {
            const bool restart = root.rhythm != rhythm;
            const bool flavour_only = same && root.dirty && root.rhythm == rhythm;
            const Built b = build(state, controls, note, root.flow_from, root.latch);
            Root rebuilt = root;
            keep(rebuilt, b);
            if (flavour_only && spread / 4 == kSmooth && rebuilt.count) keep_shape(root, rebuilt);
            root.dirty = 0;   // retried only when something changes again
            root.key = static_cast<u8>(now.key); root.scale = static_cast<u8>(now.scale); root.flow = static_cast<u8>(now.flow);
            root.spread = static_cast<u8>(spread);
            root.rhythm = static_cast<u8>(rhythm);
            root.modifiers = modifiers_of(state);
            if (!rebuilt.count) continue;   // a rebuild wholly outside MIDI keeps the chord that sounds
            root.count = rebuilt.count; root.index = rebuilt.index;
            for (u32 i = 0; i < root.count; ++i) root.pitch[i] = rebuilt.pitch[i];
            if (!b.lead && state.shown && state.root_class == note % 12) show(state, b, note);
            if (is_arp(rhythm) && !restart) continue;   // the next arpeggio note plays the new chord
            if (is_arp(rhythm)) {
                root.index = static_cast<u8>(arp_first(state, root, rhythm));
                root.falling = root.parity = 0;
                arp_note(state, controls, root, change.plan);
            } else {
                root.gated = 0;
                strike(state, root, spread == kLead ? 0 : spread % 4, root.velocity, human_of(controls), change.plan);
            }
            return true;
        }
        if (root.restrike) {   // the sequencer stopped: the chord sounds held
            root.restrike = 0; root.hit = 0; root.gated = 0;
            strike(state, root, 0, root.velocity, 0, change.plan);
            return true;
        }
        if (root.hit) {
            const u32 k = root.hit - 1u;
            root.hit = 0;
            if (!is_comp(rhythm) || k >= kPatterns[rhythm].count) continue;
            const Hit& hit = kPatterns[rhythm].hits[k];
            comp_strike(state, controls, root, hit, change.plan);
            u32 last = 0;
            for (u32 i = 0; i < change.plan.count; ++i) if (change.plan.tones[i].delay > last) last = change.plan.tones[i].delay;
            root.gated = hit.gate != 0;
            root.off = state.now + last + ms_steps(controls, hit.gate);
            if (change.plan.count) return true;
            continue;
        }
        if (is_arp(rhythm) && reached(state.now, root.next)) {
            arp_advance(state, root, rhythm);
            arp_note(state, controls, root, change.plan);
            return true;
        }
        if (root.gated && reached(state.now, root.off)) {
            root.gated = 0;
            rest(root, change.plan);
            return true;
        }
    }
    return false;
}

void reset(State& state) { state = State{}; }

// Dots 0..11 are the right octave (the root's key), 12..23 the left (the modifiers down). The text is the last chord, root spelled in
// the Key and Scale.
void display(const State& state, const Controls& controls, Display& display) {
    display.lit = static_cast<u32>(state.down) << 12;
    if (state.shown) display.lit |= 1u << ((state.root_class + 12 - kF) % 12);
    const Settings now = settings(controls);
    const u32 zone = now.scale, key = now.key;
    const bool sharp = chord_logic::spelled_sharp(zone, key, key);
    Text line = text(display.text);
    if (state.shown) {
        const bool root_sharp_spelling = chord_logic::spelled_sharp(zone, key, state.root_class);
        line << (root_sharp_spelling ? root_sharp : root_flat)[state.root_class % 12] << names[state.name < 40 ? state.name : 0];
    }
    chord_logic::Shown packed = {};   // what the drawn page reads (display.cpp)
    packed.root_class = state.root_class;
    packed.notes = state.shown ? state.notes : 0;
    packed.name = state.name;
    packed.held = state.last_flavor;
    packed.sharp = chord_logic::spelled_sharp(zone, key, state.root_class % 12);
    bool any = false;
    for (const Root& root : state.roots) any = any || root.note;
    packed.sounding = any;
    display.words[0] = chord_logic::pack(packed);
    display.words[1] = state.shown ? state.window : 0;
    Text key_text = text(display.values[0]);   // a follower shows its leader's track and the key it has
    if (now.leader) { const char track[3] = {'T', static_cast<char>('0' + now.leader), 0}; key_text << track << " "; }
    key_text << (sharp ? root_sharp : root_flat)[key % 12];
    text(display.values[1]) << scale_names[zone < chord_logic::scale_zones ? zone : 0];
    const u32 voicing = voicing_of(controls);
    Text voicing_text = text(display.values[2]);   // the shape, then ^ for a strum up, v for down, ~ for alternate
    if (voicing == kLead) voicing_text << "lead";
    else if (voicing % 4) { const char mark[2] = {"?^v~"[voicing % 4], 0}; voicing_text << spread_marked[voicing / 4] << mark; }
    else voicing_text << spread_names[voicing / 4];
    text(display.values[3]) << flow_names[now.flow < chord_logic::flow_zones ? now.flow : 0];
    text(display.values[4]) << rhythm_names[rhythm_of(controls)];
    text(display.values[5]) << rate_names[steps(controls.value[5], kRates)];
    text(display.values[6]) << swing_names[swing_of(controls)];
    text(display.values[7]) << human_names[human_of(controls)];
    if (controls.shift) text(display.values[0]) << gate_names[gate_of(controls)];   // Shift held: the 1st knob is Gate
}
}
