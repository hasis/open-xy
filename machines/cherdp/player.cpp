#include <opxy/player.hpp>
#include "../../sdk/platform/opxy-1.2.1/chord_logic.hpp"

// Cherd as a note player: put it on any track and each key plays a whole chord on that track's own instrument. The two octaves of
// the OP-XY keyboard (F to E) split in two: the left octave picks the chord (silent keys: qualities and extensions, see
// chord_logic::left_modifier), the right octave plays roots. With no left key held a root gets the diatonic chord of the Key and
// Scale; Flow dresses it by genre. Notes outside the two octaves (from the sequencer) are roots. The logic is chord_logic.hpp, the
// same header as Cherd's, so both machines play the same chords.
// ponytail: no Smooth, no lead mode, no routing: a player has four controls and works on its own track.
namespace cherdp {
using opxy::u8;
using opxy::u16;
using opxy::u32;
using opxy::i32;
using opxy::player::Controls;
using opxy::player::Display;
using opxy::player::Plan;

struct State {
    u16 down;          // bit per left key down, by position from the F
    u8 quality;        // 1 + position of the latest quality key still down, 0 for none
    u8 has_previous;   // a chord has played, for Flow
    u8 previous_root;  // that chord's root pitch class
    u8 flow_from;      // the root before the current root's first hit, so a key struck twice is the same chord twice
    u8 shown;          // a chord has been played, for the page
    u8 root_class;     // the last chord's root pitch class and name
    u8 name;
    u8 roots_down;     // roots held, for the page
    u8 last_flavor;    // 1 + position of the left key picked most recently and still down, 0 for none
    u8 keys[12];       // the note holding each left key, plus one; 0 when up
    u16 notes;         // the last chord as pitch classes above its root, bit 0 the root
    u32 window;        // the last chord as the notes it sounds in a 32-semitone window starting on a C, one bit a semitone
};

namespace {
const u32 kF = 5;  // pitch class of the keyboard's first key
const char* const root_flat[12] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
const char* const root_sharp[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
// Fakebook symbols, in the order of chord_logic::Name: ^ major seventh, - minor, o diminished, O half-diminished, + augmented.
const char* const names[32] = {"", "-", "^7", "-7", "7", "ADD9", "-9", "^9", "SUS2", "SUS4", "o", "+", "6", "-6", "9",
                               "O7", "o7", "-^7", "-ADD9", "7SUS4", "^7+", "b5", "7b5", "2b5", "6SUS4", "13", "^13", "-11", "5", "69", "^#11", "7b9"};
const char* const scale_names[chord_logic::scale_zones] = {"off", "major", "minor", "dor", "mixo", "lyd", "phr", "loc", "harm", "mel", "phrD", "pent", "mpent", "blues", "whole", "dimin",
                                     "mblues", "hmaj", "lydD", "alt", "dimHW", "hung", "dharm", "hira", "insen", "iwato", "kumoi", "nikr", "bopD", "bopM", "bopDo", "lydA", "mixb6", "loc2", "dorb2"};
const char* const flow_names[chord_logic::flow_zones] = {"off", "color", "jazz", "pop", "soul", "gosp", "bossa", "amb", "blues", "rock", "monk"};
const char* const spread_names[4] = {"close", "open", "wide", "bass"};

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

bool press(State& state, const Controls& controls, u32 note, u32 velocity, Plan& plan) {
    plan.count = 0;
    if (note > 127 || velocity > 127) return true;
    const int key = left_key(note, controls.lowest_key);
    if (key >= 0) {   // a left key picks the chord and does not sound; ignore a repeat until this key is released
        if (state.keys[key]) return true;
        state.keys[key] = static_cast<u8>(note + 1);
        state.down |= static_cast<u16>(1u << key);
        state.last_flavor = static_cast<u8>(key + 1);
        if (chord_logic::is_quality(chord_logic::left_modifier[key])) state.quality = static_cast<u8>(key + 1);
        return true;
    }
    const u32 root = note % 12;
    if (!state.has_previous || root != state.previous_root) state.flow_from = state.has_previous ? state.previous_root : 12;
    const Settings now = settings(controls);
    const chord_logic::Chord chord = chord_logic::make_held(
        now.scale, now.key, root,
        state.quality ? chord_logic::left_modifier[state.quality - 1] : static_cast<u32>(chord_logic::none),
        chord_logic::extensions_of(state.down), now.flow, state.flow_from);
    const chord_logic::Voicing v = chord_logic::voice(static_cast<i32>(note), chord, steps(controls.value[2], 4), false, nullptr, 0);
    for (u32 i = 0; i < v.count && plan.count < opxy::player::max_tones; ++i) {
        if (v.note[i] < 0 || v.note[i] > 127) continue;
        opxy::player::Tone& tone = plan.tones[plan.count++];
        tone.pitch = static_cast<u8>(v.note[i]);
        tone.velocity = static_cast<u8>(velocity);
        tone.delay = 0;
    }
    if (!plan.count) return false;
    u32 mask = 0;
    for (u32 i = 0; i < v.count; ++i) mask |= 1u << ((static_cast<u32>(v.note[i]) + 12 - root) % 12);
    state.notes = static_cast<u16>(mask);
    {   // the window starts on a C: the one under the lowest note, or an octave or two higher when that shows more of a wide chord
        const u32 lowest = (static_cast<u32>(v.note[0]) / 12) * 12;
        u32 best_visible = 0;
        for (u32 candidate = lowest; candidate <= lowest + 24; candidate += 12) {
            u32 bits = 0, visible = 0;
            for (u32 i = 0; i < v.count; ++i) {
                const u32 n = static_cast<u32>(v.note[i]);
                if (n >= candidate && n < candidate + 32) { bits |= 1u << (n - candidate); ++visible; }
            }
            if (visible > best_visible) { best_visible = visible; state.window = bits; }
        }
    }
    ++state.roots_down;
    state.has_previous = 1;
    state.previous_root = static_cast<u8>(root);
    state.shown = 1;
    state.root_class = static_cast<u8>(root);
    state.name = static_cast<u8>(chord.name);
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
            return true;
        }
    if (state.roots_down) --state.roots_down;
    return false;   // a root: stock releases its chord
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
        line << (root_sharp_spelling ? root_sharp : root_flat)[state.root_class % 12] << names[state.name & 31];
    }
    chord_logic::Shown packed = {};   // what the drawn page reads (display.cpp)
    packed.root_class = state.root_class;
    packed.notes = state.shown ? state.notes : 0;
    packed.name = state.name;
    packed.held = state.last_flavor;
    packed.sharp = chord_logic::spelled_sharp(zone, key, state.root_class % 12);
    packed.sounding = state.roots_down != 0;
    display.words[0] = chord_logic::pack(packed);
    display.words[1] = state.shown ? state.window : 0;
    Text key_text = text(display.values[0]);   // a follower shows its leader's track and the key it has
    if (now.leader) { const char track[3] = {'T', static_cast<char>('0' + now.leader), 0}; key_text << track << " "; }
    key_text << (sharp ? root_sharp : root_flat)[key % 12];
    text(display.values[1]) << scale_names[zone < chord_logic::scale_zones ? zone : 0];
    text(display.values[2]) << spread_names[steps(controls.value[2], 4)];
    text(display.values[3]) << flow_names[now.flow < chord_logic::flow_zones ? now.flow : 0];
}
}
