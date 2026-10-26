// Experiment: plays a major triad from every note on tracks running kChordEngine (the added notes go to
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
}

namespace {
using opxy::u32;
using namespace opxy::platform;
const u32 kChordEngine = 42;          // the probe machine's engine number in its layout
const u32 kNoteStart = 0x8d593a70, kNoteEnd = 0x8d593758;
const u32 kRecordingNotes = 0x860c9120;   // recorder.cpp: count of notes being recorded (limit 20)
const u32 kRecordQueue = 0x860c9010;      // recorder.cpp: pending events, +4 first, +8 end, 0x2c bytes each
const u32 kOffsets[2] = {4, 7};
typedef u32 NoteStart(u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32);
typedef u32 NoteEnd(u32, u32, u32, u32, u32);
volatile u32 starts, added, ends;
bool chord(u32 track, u32 note) { return track < 16 && note + 7 < 128 && track_engine(track) == kChordEngine; }
// Where the added notes go: the next track when it runs another synth, else the same track.
u32 target(u32 track) {
    const u32 next = track + 1;
    if (next >= kTracks) return track;
    const u32 engine = track_engine(next);
    return engine == kNoEngine || engine == kChordEngine ? track : next;
}
}

extern "C" u32 sdk_chord_note_start(u32 context, u32 track, u32 note, u32 a3, u32 a4, u32 a5, u32 a6, u32 a7,
                                    u32 a8, u32 a9, u32 a10, u32 a11) {
    ++starts;
    const u32 result = stock<NoteStart>(kNoteStart)(context, track, note, a3, a4, a5, a6, a7, a8, a9, a10, a11);
    if (chord(track, note))
        for (u32 offset : kOffsets) {
            ++added;
            stock<NoteStart>(kNoteStart)(context, target(track), note + offset, a3, a4, a5, a6, a7, a8, a9, a10, a11);
        }
    return result;
}

extern "C" u32 sdk_chord_note_end(u32 context, u32 track, u32 note, u32 a3, u32 a4) {
    ++ends;
    const u32 result = stock<NoteEnd>(kNoteEnd)(context, track, note, a3, a4);
    if (chord(track, note))
        for (u32 offset : kOffsets) stock<NoteEnd>(kNoteEnd)(context, target(track), note + offset, a3, a4);
    return result;
}

// What the probe's display reads in place of the release serial: recording notes, queued recorder events,
// note starts and added notes, a byte each.
extern "C" u32 sdk_chord_probe(u32 track) {
    if (track >= 16 || track_engine(track) != kChordEngine) return 0;
    const u32 queued = (word(kRecordQueue + 8) - word(kRecordQueue + 4)) / 0x2c;
    return (byte(kRecordingNotes) & 0xff) | (queued & 0xff) << 8 | (starts & 0xff) << 16 | (added & 0xff) << 24;
}
