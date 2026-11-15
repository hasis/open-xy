#pragma once
#include "transport.hpp"
#include "types.hpp"

namespace opxy { namespace player {
// A note player transforms the notes a track receives, live or sequenced,
// before they reach its instrument:
//   struct State { ... };
//   bool press(State& state, const Controls& controls, u32 note, u32 velocity, Plan& plan);
//   bool release(State& state, u32 note);
// press either takes the key and describes what sounds (possibly nothing),
// or returns false to let the instrument play it unchanged. Every tone of a
// plan is released together when its key is. release returns true for a key
// press took without sounding (a held control), so nothing else is released.
// Calls are serialized; State starts zeroed and holds no resources.
const u32 max_tones = 8;
const unsigned state_bytes = 2048;
const unsigned state_alignment = 4;

// Delay counts player steps from the key press, 0 sounding on the next step.
struct Tone {
    u8 pitch;
    u8 velocity;
    u16 delay;
};

struct Plan {
    u32 count;
    Tone tones[max_tones];
};

// Optional update(State&, const Controls&, Update&) yields changes to roots
// already sounding after a press or release, and before every player step.
// At most eight updates are drained per event/step, on the sequencer role.
// Replace retriggers the chord; Add preserves existing/queued tones
// and appends pitches not already present, up to max_tones. Updates never start
// a released root. Optional reset(State&) clears held inputs on stock reset or
// all-notes-off; without it the SDK zeroes State.
enum UpdateMode { Replace, Add };
struct Update {
    u32 root;
    UpdateMode mode;
    Plan plan;
};

// The player page's four encoders, Q31 0..1. Declared enums with 2..255 choices
// move one choice per detent. Other mappings retain stock editing: encoder 1
// in 64 steps, encoder 2 in 4, encoder 3 continuously and encoder 4 off/on.
// A player whose press switches the page has four more, value[4..7], which
// edit continuously unless they are enums.
// lowest_key is the note the keyboard's lowest key (F) plays at the track's
// current octave, so note - lowest_key is a key's position: 0..11 the lower
// octave, 12..23 the upper. Sequenced notes keep the pitch they were recorded
// with, so their position follows the octave at playback.
// transport: the project's tempo in tenths of BPM (0 when unknown), the song position in 96ths of a quarter note, which
// advances only while playing, and whether the sequencer plays, as the SDK read them when the call began. A player can
// time what it does to the music: a held chord's re-strikes on the beat, for instance.
// peers: bit t is set when track t (0..7, never the player's own) plays this same player, and peer_value[t]
// holds that player's four controls, in the same Q31 words as value. A player can follow another by reading
// them, so a chord track and a bass track share a key without a second set of controls.
// step: set for the first update() call of the drain the SDK makes just before a stock player step, so a player can count steps
// to run its own clock (an arpeggio, say). Stock steps a player 240 times per quarter note (8 of the sequencer's 1920
// ticks), following the tempo and running while the sequencer is stopped; steps_per_quarter.
const u32 peer_tracks = 8;
const u32 steps_per_quarter = 240;
struct Controls {
    i32 value[8];
    u32 lowest_key;
    u32 peers;
    i32 peer_value[peer_tracks][4];
    Transport transport;
    bool step;
};

// A player with its own page draws it from State on the GUI side, once per
// frame, while the sequencer may be changing State:
//   void display(const State& state, const Controls& controls, Display& display);
// lit shows the artwork's dot k (<name>_dot_<k>, 0..23) when bit k is set;
// text replaces the artwork's <name>_text line; values are the encoder
// values under the definition's labels, of which the header shows the current
// page's four. Strings are terminated.
const u32 display_dots = 24;
const u32 display_words = 8;
struct Display {
    u32 lit;
    char text[32];
    char values[8][8];
    // Filled by the SDK after display(): emitted notes across all held chords,
    // including strum timing, voicing and spread. Four words cover MIDI 0..127.
    u32 played[4];
    u32 lowest_key;
    // Words the player's own drawing reads (resources.display, SDK 1.9): display() packs what the
    // page draws, whatever it wants, here. A page without a drawing ignores them.
    u32 words[display_words];
};
}}
