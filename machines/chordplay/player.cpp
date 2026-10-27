#include <opxy/player.hpp>
#include "chord_logic.hpp"

// Chord Play: a key plays a whole chord in the chosen Key and Scale. On the OP-XY's two-octave F-to-E keyboard the lower octave holds
// modifiers (add6, dim, sus2, minor, sus4, major, add9, 9th, borrow, 7th, dom7, spice) that never sound, whatever octave the keyboard is
// shifted to, and the upper octave plays chord roots. With no modifier held a root gets the chord its degree makes in the Key and Scale
// (chord_logic.hpp has the rules). Notes outside the keyboard's two octaves (from the sequencer) are roots.
namespace chordplay {
using opxy::u8;
using opxy::u16;
using opxy::u32;
using opxy::i32;
using opxy::player::Controls;
using opxy::player::Display;
using opxy::player::Plan;

struct State {
    u16 down;            // bit per modifier key held
    u8 flavor;           // 1 + position of the modifier key pressed most recently and still down, 0 for none
    u8 root;             // the last root played, plus one; 0 before the first
    u8 name;             // that chord's name, plus one
    u8 notes[12];        // the note holding each modifier key, plus one; 0 when up
    u8 unused[6];
};

namespace {
const u32 kF = 5;                 // pitch class of the keyboard's first key
const u32 kStrumSteps = 4;        // the delay between chord tones when Strum is on, in player steps

// The chord name's suffix, indexed by chord_logic::Name.
const char* const kSuffix[20] = {"", "m", "maj7", "m7", "7", "add9", "m9", "maj9", "sus2", "sus4", "dim", "aug", "6", "m6", "9", "m7b5", "dim7", "mMaj7", "madd9", "7sus4"};
const char* const kNoteNames[12] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
const char* const kScaleNames[16] = {"off", "major", "minor", "dor", "mixo", "lyd", "phr", "loc", "harm", "mel", "phrD", "pent", "mpent", "blues", "whole", "dimin"};

// Q31 0..1 -> 0..count-1.
u32 steps(i32 value, u32 count) {
    const u32 v = value < 0 ? 0u : static_cast<u32>(value) >> 16;
    const u32 step = (v * count) >> 15;
    return step < count ? step : count - 1;
}

// The modifier key (0..11 from F) a note plays, or -1 for a root.
int modifier_key(u32 note, u32 lowest_key) { return note >= lowest_key && note < lowest_key + 12 ? static_cast<int>(note - lowest_key) : -1; }

// Bounded text: appends while there is room, always terminated.
struct Text {
    char* out;
    u32 size, length;
    Text& operator<<(const char* s) {
        while (*s && length + 1 < size) out[length++] = *s++;
        out[length] = 0;
        return *this;
    }
};
template <u32 N> Text text(char (&out)[N]) { out[0] = 0; return Text{out, N, 0}; }
}

// A modifier is released by the note that pressed it, so an octave shift while it is held cannot leave it stuck.
bool release(State& state, u32 note) {
    int key = -1;
    for (int k = 0; k < 12; ++k)
        if (state.notes[k] == note + 1) key = k;
    if (key < 0) return false;
    state.notes[key] = 0;
    state.down &= static_cast<u16>(~(1u << key));
    if (state.flavor == key + 1) {   // fall back to the highest modifier key still down
        state.flavor = 0;
        for (int k = 0; k < 12; ++k)
            if (state.down >> k & 1) state.flavor = static_cast<u8>(k + 1);
    }
    return true;
}

bool press(State& state, const Controls& controls, u32 note, u32 velocity, Plan& plan) {
    plan.count = 0;
    const int key = modifier_key(note, controls.lowest_key);
    if (key >= 0) {
        state.notes[key] = static_cast<u8>(note % 128 + 1);
        state.down |= static_cast<u16>(1u << key);
        state.flavor = static_cast<u8>(key + 1);
        return true;
    }
    const u32 key_pc = chord_logic::key_of_zone(steps(controls.value[0], 12));
    const u32 spread = steps(controls.value[1], 4);
    const u32 scale_zone = steps(controls.value[2], 16);
    const bool strum = steps(controls.value[3], 2) != 0;
    const chord_logic::Chord chord = chord_logic::make(scale_zone, key_pc, note % 12,
                                                       state.flavor ? chord_logic::left_modifier[state.flavor - 1] : static_cast<u32>(chord_logic::none));
    const chord_logic::Voicing v = chord_logic::voice(static_cast<i32>(note), chord, spread, false, nullptr, 0);
    state.root = static_cast<u8>(note % 12 + 1);
    state.name = static_cast<u8>(chord.name + 1);
    for (u32 i = 0; i < v.count && plan.count < opxy::player::max_tones; ++i) {
        opxy::player::Tone& tone = plan.tones[plan.count];
        tone.pitch = static_cast<u8>(v.note[i]);
        tone.velocity = static_cast<u8>(velocity);
        tone.delay = static_cast<u16>(strum ? plan.count * kStrumSteps : 0);
        ++plan.count;
    }
    return true;
}

// The page: a dot on every held modifier key (lower octave) and on the last root (upper octave), the chord, and the four encoder values.
void display(const State& state, const Controls& controls, Display& display) {
    display.lit = state.down;
    if (state.root) display.lit |= 1u << (12 + (state.root - 1 + 12 - kF) % 12);
    Text line = text(display.text);
    if (state.root && state.name) line << kNoteNames[state.root - 1] << kSuffix[state.name - 1];
    Text key = text(display.values[0]);
    key << kNoteNames[chord_logic::key_of_zone(steps(controls.value[0], 12))];
    static const char* const spreads[4] = {"close", "open", "wide", "bass"};
    Text spread = text(display.values[1]);
    spread << spreads[steps(controls.value[1], 4)];
    Text scale = text(display.values[2]);
    scale << kScaleNames[steps(controls.value[2], 16)];
    Text strum = text(display.values[3]);
    strum << (steps(controls.value[3], 2) ? "on" : "off");
}
}
