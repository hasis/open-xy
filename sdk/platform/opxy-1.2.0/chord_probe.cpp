// Experiment: plays a chord from every note on tracks running kChordEngine (the added notes go to
// the next track when it runs another synth), and counts what
// stock's recorder sees, to learn whether a chord expanded at note start is recorded as one note or
// three. Stock's note start (8d593a70) and note end (8d593758) take (context, track, note) then
// stack arguments (nine and two words); every call site is redirected here, and the unchanged stock
// function runs once for the played note and once for each added one.
#include <opxy/types.hpp>
#include "stock.hpp"

// Plain symbol names, without the toolchain's underscore, as the profile's hooks name them.
extern "C" {
opxy::u32 sdk_chord_note_start(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32,
                               opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_chord_note_start");
opxy::u32 sdk_chord_note_end(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_chord_note_end");
opxy::u32 sdk_chord_probe(opxy::u32) __asm__("sdk_chord_probe");
opxy::u32 sdk_chord_record(opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_chord_record");
opxy::u32 sdk_chord_step(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_chord_step");
}

namespace {
using opxy::u32;
using opxy::i32;
using namespace opxy::platform;
const u32 kChordEngine = 42;          // the probe machine's engine number in its layout
const u32 kNoteStart = 0x8d593a70, kNoteEnd = 0x8d593758;
const u32 kRecordNote = 0x8d591fc4;
// The added notes above the played one, in semitones, by chord type (zero ends a row). The order is the knob's and the
// display's (machines/wrenchord/display.cpp repeats it): major, minor, maj7, min7, dominant 7, add9, min9, maj9, sus2, sus4,
// dim, aug. The Width control (slot 1) picks the type in twelfths of its range.
const u32 kChords[12][5] = {{4, 7}, {3, 7}, {4, 7, 11}, {3, 7, 10}, {4, 7, 10}, {4, 7, 14}, {3, 7, 10, 14}, {4, 7, 11, 14},
                            {2, 7}, {5, 7}, {3, 6}, {4, 8}};
const u32 kChordParameter = 1;
typedef u32 NoteStart(u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32);
typedef u32 NoteEnd(u32, u32, u32, u32, u32);
volatile u32 starts, records, steps, added, ends;
volatile unsigned char held[16][128];   // per played note: its chord type + 1 (low nibble) and target track (high nibble), until released
volatile u32 roots[16];   // the last note played on each Wrenchord track, plus 0x100 once there is one
bool chord(u32 track, u32 note) { return track < 16 && note + 14 < 128 && track_engine(track) == kChordEngine; }
u32 chord_type(u32 track) {
    const i32 value = stock<i32(u32, u32, u32, u32)>(0x8d5aad0c)(0x86bd9f38, track, kChordParameter, 1);
    return value < 0 ? 0 : ((static_cast<u32>(value) >> 16) * 12) >> 15;   // 0..11
}
// Where the added notes go, from the Wrenchord track's Hue control (its fourth parameter, slot 3): at the bottom
// of its range the same track, otherwise track 2..8 in eighths. A target that runs no engine stays on the same track.
// Stock's parameter getter (state, track, index, 1), which 8d4d7c60 calls for each slot; it reads the live value
// without taking a lock, unlike 8d4d7c60, which also rewrites a GUI-side vector.
const u32 kParameterState = 0x86bd9f38, kParameter = 0x8d5aad0c;
u32 target(u32 track) {
    const i32 hue = stock<i32(u32, u32, u32, u32)>(kParameter)(kParameterState, track, 3, 1);
    const u32 pick = hue < 0 ? 0 : static_cast<u32>(hue) >> 28;   // 0..7 in eighths of the range
    if (pick == 0 || pick >= kTracks || track_engine(pick) == kNoEngine) return track;
    return pick;
}
}

extern "C" u32 sdk_chord_note_start(u32 context, u32 track, u32 note, u32 a3, u32 a4, u32 a5, u32 a6, u32 a7,
                                    u32 a8, u32 a9, u32 a10, u32 a11) {
    if (track < 16 && track_engine(track) == kChordEngine) ++starts;
    const u32 result = stock<NoteStart>(kNoteStart)(context, track, note, a3, a4, a5, a6, a7, a8, a9, a10, a11);
    if (chord(track, note)) {
        // The release replays exactly this chord and target, even if the controls move while the key is down.
        const u32 type = chord_type(track), to = target(track);
        roots[track] = note | 0x100;
        held[track][note] = static_cast<unsigned char>((type + 1) | (to << 4));
        for (const u32* offset = kChords[type]; *offset; ++offset) {
            ++added;
            stock<NoteStart>(kNoteStart)(context, to, note + *offset, a3, a4, a5, a6, a7, a8, a9, a10, a11);
        }
    }
    return result;
}

extern "C" u32 sdk_chord_note_end(u32 context, u32 track, u32 note, u32 a3, u32 a4) {
    ++ends;
    const u32 result = stock<NoteEnd>(kNoteEnd)(context, track, note, a3, a4);
    if (track < 16 && note < 128 && held[track][note]) {
        const u32 memo = held[track][note];
        held[track][note] = 0;
        for (const u32* offset = kChords[(memo & 15) - 1]; *offset; ++offset)
            stock<NoteEnd>(kNoteEnd)(context, memo >> 4, note + *offset, a3, a4);
    }
    return result;
}

extern "C" u32 sdk_chord_probe(u32 track) {
    if (track >= 16 || track_engine(track) != kChordEngine) return 0;
    const u32 to = target(track) == track ? 0 : target(track) + 1;   // 1-based track, 0 for the same track
    const u32 root = roots[track];                                   // note | 0x100 once one has been played
    return (root & 0x7f) | ((root >> 8 & 1) << 7) | ((chord_type(track) & 0xf) << 8) | ((to & 0xf) << 12);
}

// Stock's note start records the note through 8d591fc4 (context, note, track, argument) when recording is armed;
// this counts those calls on Wrenchord tracks and passes them on unchanged.
extern "C" u32 sdk_chord_record(u32 context, u32 note, u32 track, u32 a3) {
    if (track < 16 && track_engine(track) == kChordEngine) ++records;
    return stock<u32(u32, u32, u32, u32)>(kRecordNote)(context, note, track, a3);
}

// Stock's note start hands a note typed onto a held step to 8d592e14 (context, track, argument, flag, 0) instead of
// the recorder. This counts those calls on Wrenchord tracks and passes them on unchanged.
extern "C" u32 sdk_chord_step(u32 context, u32 track, u32 a2, u32 flag, u32 zero) {
    if (track < 16 && track_engine(track) == kChordEngine) ++steps;
    return stock<u32(u32, u32, u32, u32, u32)>(0x8d592e14)(context, track, a2, flag, zero);
}
