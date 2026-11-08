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

// A held root: the key, how hard it was struck, the chord's Flow context and the settings it was built from, so a change to the
// modifiers or the controls can rebuild it (update()).
struct Root {
    u8 note, velocity;             // note + 1, zero for an empty slot; velocity
    u8 flow_from;                  // the root before this one's first hit
    u8 key, scale, flow, spread;   // the settings the sounding chord was built with
    u16 modifiers;                 // the left keys down and the quality picked when it was built
    u8 dirty;                      // the left keys changed since
    u8 descending;                 // this chord strums from the top (alternate flips it per new root; a rebuild keeps it)
    u32 step;                      // comp: the sixteenth of the song this root last looked at, none when stopped
    u8 count, pitch[opxy::player::max_tones];   // the tones it sounds
    u8 resound;                    // another root's release stopped one of those tones: strike them again
};

struct State {
    u16 down;          // bit per left key down, by position from the F
    u8 quality;        // 1 + position of the latest quality key still down, 0 for none
    u8 has_previous;   // a chord has played, for Flow
    u8 previous_root;  // that chord's root pitch class
    u8 alternate;      // the next alternate strum's direction
    u8 shown;          // a chord has been played, for the page
    u8 root_class;     // the last chord's root pitch class and name
    u8 name;
    u8 last_flavor;    // 1 + position of the left key picked most recently and still down, 0 for none
    u8 keys[12];       // the note holding each left key, plus one; 0 when up
    u16 notes;         // the last chord as pitch classes above its root, bit 0 the root
    u32 window;        // the last chord as the notes it sounds in a 32-semitone window starting on a C, one bit a semitone
    Root roots[8];     // roots held: the stock player holds at most eight
};

namespace {
const u32 kF = 5;  // pitch class of the keyboard's first key
const char* const root_flat[12] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
const char* const root_sharp[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
// Fakebook symbols, in the order of chord_logic::Name: ^ major seventh, - minor, o diminished, O half-diminished, + augmented.
const char* const names[40] = {"", "-", "^7", "-7", "7", "ADD9", "-9", "^9", "SUS2", "SUS4", "o", "+", "6", "-6", "9",
                               "O7", "o7", "-^7", "-ADD9", "7SUS4", "^7+", "b5", "7b5", "2b5", "6SUS4", "13", "^13", "-11", "5", "69", "^#11", "7b9", "7#9", "7#5", "7#11", "7ALT", "7#5#9", "7b5#9", "7b9#11", "7#5b9"};
const char* const scale_names[chord_logic::scale_zones] = {"off", "major", "minor", "dor", "mixo", "lyd", "phr", "loc", "harm", "mel", "phrD", "pent", "mpent", "blues", "whole", "dimin",
                                     "mblue", "hmaj", "lydD", "alt", "dimHW", "hung", "dharm", "hira", "insen", "iwato", "kumoi", "nikr", "bopD", "bopM", "bopDo", "lydA", "mixb6", "loc2", "dorb2"};
const char* const flow_names[chord_logic::flow_zones] = {"off", "color", "jazz", "pop", "soul", "gosp", "bossa", "amb", "blues", "rock", "monk"};
const char* const spread_names[4] = {"close", "open", "wide", "bass"};
// A header value has about 60 px, five letters: a marked voicing (strum up, down or alternate) shortens its shape so the mark fits.
const char* const spread_marked[4] = {"clos", "open", "wide", "bass"};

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

// The Voicing control has 17 choices: the spread shape (close, open, wide, bass) and, within each, the strum (off, up, down, alternate),
// then lead: every key plays one note locked to the Key and Scale (the 14 white keys are scale degrees, the key under C always the tonic).
const u32 kVoicings = 21, kLead = 16, kComp = 17, kPatterns = 4;
// Comp: a held chord is struck again on the steps of a one-bar pattern, 16 sixteenth notes, bit s set for step s; the press itself
// is the first strike. The steps come from the song position, so the pattern sits on the beat at any tempo and replays the same. It
// needs the sequencer to play: stopped, the chord is struck once. Offbeat stabs, a charleston, four on the floor, a syncopation.
const u16 kPatternSteps[kPatterns] = {0x4444, 0x0041, 0x1111, 0x0449};
const char* const comp_names[kPatterns] = {"stab", "chrl", "pump", "sync"};
// The sixteenth of the song, (ticks / 24) with 32-bit products only: the firmware links no divide.
u32 song_step(const opxy::Transport& t) { return ((t.ticks96 >> 3) * 43691u) >> 17; }
const u32 kNoStep = 0xffffffffu;
u32 step_now(const opxy::Transport& t) { return t.playing ? song_step(t) : kNoStep; }
u32 voicing_of(const Controls& c) { return steps(c.value[2], kVoicings); }
// Strum speed follows how hard the key was struck (on a square-root curve): the player steps between the notes of a strummed chord run from
// kStrumSlow at velocity 0 to kStrumFast at 127. A step is about 2 ms (measured on the device from the MIDI out: 6 steps came out 12 ms apart), so the soft end is
// about 56 ms between notes and the hard end about 16 ms. The calibration knobs, tuned on the device.
const u32 kStrumSlow = 28, kStrumFast = 8;
// The square root of velocity / 127, scaled to 0..127: a soft strike (most keys land at 7 to 12) still sits well apart from a medium one.
u32 velocity_curve(u32 velocity) {
    const u32 target = (velocity > 127 ? 127 : velocity) * 127;
    u32 low = 0, high = 127;
    while (low < high) { const u32 mid = (low + high + 1) / 2; if (mid * mid <= target) low = mid; else high = mid - 1; }
    return low;
}
u32 strum_step(u32 velocity) { return kStrumSlow - (kStrumSlow - kStrumFast) * velocity_curve(velocity) / 127; }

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
Built build(const State& state, const Controls& controls, u32 note, u32 flow_from) {
    Built b = {};
    b.now = settings(controls);
    b.choice = voicing_of(controls);
    b.lead = b.choice == kLead;
    if (b.lead) {   // one scale note for the key, as the Cherd synth's lead mode: a white key its degree, a black key the semitone above the white below
        const i32 pitch = chord_logic::lead_note(note - controls.lowest_key, b.now.key, b.now.scale, static_cast<i32>(controls.lowest_key) + 7);
        if (pitch >= 0 && pitch <= 127) b.voicing.note[b.voicing.count++] = pitch;
        return b;
    }
    b.chord = chord_logic::make_held(
        b.now.scale, b.now.key, note % 12,
        state.quality ? chord_logic::left_modifier[state.quality - 1] : static_cast<u32>(chord_logic::none),
        chord_logic::extensions_of(state.down), b.now.flow, flow_from);
    b.voicing = chord_logic::voice(static_cast<i32>(note), b.chord, b.choice >= kComp ? 1 : b.choice / 4, false, nullptr, 0);
    return b;
}
// The tones of a chord, each delayed by its place in the strum: off sounds them together, up from the lowest, down from the highest.
void fill(const Built& b, u32 velocity, bool descending, Plan& plan) {
    plan.count = 0;
    const u32 style = b.choice >= kComp ? 0 : b.choice % 4;   // a comp chord sounds together
    for (u32 i = 0; i < b.voicing.count && plan.count < opxy::player::max_tones; ++i) {
        if (b.voicing.note[i] < 0 || b.voicing.note[i] > 127) continue;
        const bool down = style == 2 || (style == 3 && descending);
        opxy::player::Tone& tone = plan.tones[plan.count++];
        tone.pitch = static_cast<u8>(b.voicing.note[i]);
        tone.velocity = static_cast<u8>(velocity);
        tone.delay = style == 0 ? 0 : static_cast<opxy::u16>((down ? b.voicing.count - 1 - i : i) * strum_step(velocity));
    }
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
void remember(Root& root, const Plan& plan) {
    root.count = static_cast<u8>(plan.count);
    for (u32 i = 0; i < plan.count; ++i) root.pitch[i] = plan.tones[i].pitch;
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
    const u32 flow_from = !state.has_previous ? 12 : root_class != state.previous_root ? state.previous_root : slot->note ? slot->flow_from : 12;
    const Built b = build(state, controls, note, flow_from);
    const bool descending = state.alternate != 0;
    fill(b, velocity, descending, plan);
    if (!plan.count) return false;   // every tone fell outside MIDI: the key plays as it is
    state.alternate = static_cast<u8>(!state.alternate);
    slot->descending = descending;
    slot->note = static_cast<u8>(note + 1);
    slot->velocity = static_cast<u8>(velocity);
    slot->flow_from = static_cast<u8>(flow_from);
    slot->key = static_cast<u8>(b.now.key); slot->scale = static_cast<u8>(b.now.scale); slot->flow = static_cast<u8>(b.now.flow);
    slot->spread = static_cast<u8>(b.choice);
    slot->modifiers = modifiers_of(state);
    slot->dirty = 0;
    slot->step = step_now(controls.transport);
    slot->resound = 0;
    remember(*slot, plan);
    if (b.lead) { state.shown = 0; return true; }   // a lead note is no chord: the page keeps the notes lit, with no name
    state.has_previous = 1;
    state.previous_root = static_cast<u8>(root_class);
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
        // Stock stops the released pitches outright, so a held root sharing one is struck again on the next update.
        for (Root& other : state.roots) if (other.note && share_pitch(other, gone)) other.resound = 1;
    }
    return false;   // a root: stock releases its chord
}

// A modifier pressed or released, or a control turned (or a leader's), rebuilds every root that is held: the SDK drains the replacements
// after each input event and before the next stock step. A rebuild that falls wholly outside MIDI keeps the chord that sounds.
bool update(State& state, const Controls& controls, opxy::player::Update& change) {
    const Settings now = settings(controls);
    const u32 spread = voicing_of(controls);
    for (Root& root : state.roots) {
        if (!root.note) continue;
        if (root.resound && !root.dirty) {   // the same tones at once, no strum: only the ones cut need to come back
            root.resound = 0;
            change.root = root.note - 1u;
            change.mode = opxy::player::Replace;
            change.plan.count = root.count;
            for (u32 i = 0; i < root.count; ++i) change.plan.tones[i] = {root.pitch[i], root.velocity, 0};
            if (root.count) return true;
            continue;
        }
        root.resound = 0;   // a rebuild below strikes the whole chord anyway
        const bool same = root.key == now.key && root.scale == now.scale && root.flow == now.flow && root.spread == spread;
        u32 velocity = root.velocity;
        if (same && !root.dirty) {
            if (spread < kComp) continue;
            const u32 step = step_now(controls.transport);   // comp: strike again on this pattern's steps, the downbeats hardest
            if (step == root.step) continue;
            root.step = step;
            if (step == kNoStep || !(kPatternSteps[spread - kComp] >> (step & 15) & 1)) continue;
            if (step & 3) velocity -= velocity / 5;
        }
        const u32 note = root.note - 1;
        const Built b = build(state, controls, note, root.flow_from);
        change.root = note;
        change.mode = opxy::player::Replace;
        fill(b, velocity, root.descending != 0, change.plan);
        root.dirty = 0;   // retried only when something changes again
        root.step = step_now(controls.transport);
        root.key = static_cast<u8>(now.key); root.scale = static_cast<u8>(now.scale); root.flow = static_cast<u8>(now.flow);
        root.spread = static_cast<u8>(spread);
        root.modifiers = modifiers_of(state);
        if (!change.plan.count) continue;
        remember(root, change.plan);
        if (!b.lead && state.shown && state.root_class == note % 12) show(state, b, note);
        return true;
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
    else if (voicing >= kComp) voicing_text << comp_names[voicing - kComp < kPatterns ? voicing - kComp : 0];
    else if (voicing % 4) { const char mark[2] = {"?^v~"[voicing % 4], 0}; voicing_text << spread_marked[voicing / 4] << mark; }
    else voicing_text << spread_names[voicing / 4];
    text(display.values[3]) << flow_names[now.flow < chord_logic::flow_zones ? now.flow : 0];
}
}
