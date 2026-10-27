// Cherd, the chord machine: a live key on a track running kChordEngine plays a whole chord. The OP-XY's note keys run F to E
// twice with a notch between the two octaves. The left octave picks the chord's flavor and is not played. In the right
// octave each key is a chord root by the note it sounds. With no left key held, a root that is in the machine's Key and
// Scale gets that degree's diatonic chord, so the right hand alone plays the right chords; a root outside it gets a
// diminished or borrowed major chord. A left key always overrides.
// Stock's note start (8d593a70) and note end (8d593758) take (context, track, note) then stack arguments (nine and three words);
// every call site is redirected here, and the unchanged stock function runs once for the root and once for each added
// note, all on the target track (the Cherd track itself when the Target control is "here"), so the recorder stores the whole
// chord in one place. A note that is not a held key (a recorded step, MIDI) passes through.
#include <opxy/types.hpp>
#include "stock.hpp"

// Plain symbol names, without the toolchain's underscore, as the profile's hooks name them.
extern "C" {
opxy::u32 sdk_chord_note_start(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32,
                               opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_chord_note_start");
opxy::u32 sdk_chord_note_end(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_chord_note_end");
opxy::u32 sdk_chord_probe(opxy::u32) __asm__("sdk_chord_probe");
opxy::u32 sdk_chord_debug(opxy::u32) __asm__("sdk_chord_debug");
opxy::u32 sdk_chord_record(opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_chord_record");
opxy::u32 sdk_chord_step(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_chord_step");
}

namespace {
using opxy::u32;
using opxy::i32;
using namespace opxy::platform;
const u32 kChordEngine = 42;          // Cherd's engine number in its layout
const u32 kNoteStart = 0x8d593a70, kNoteEnd = 0x8d593758;
const u32 kRecordNote = 0x8d591fc4;
const u32 kStepEntry = 0x8d592e14;
const u32 kKeyHeld = 0x8d5b5ef4;      // (key code): nonzero while that key is down
const u32 kKeyPitch = 0x8d5b6b24;     // (key code, octave): the note that key plays
const u32 kOctave = 0x8d58da64;       // (track): the track's octave setting
const u32 kFirstKey = 26;             // key code of the keyboard's first key; 24 note keys follow
const u32 kParameterState = 0x86bd9f38, kParameter = 0x8d5aad0c;   // (state, track, index, 1): a control's live value

// Added notes above the played one, in semitones, by flavor (zero ends a row): major, minor, maj7, min7, dominant 7,
// add9, min9, maj9, sus2, sus4, dim, aug. The order is the display's (machines/wrenchord/display.cpp repeats it).
const u32 kFlavors[12][5] = {{4, 7}, {3, 7}, {4, 7, 11}, {3, 7, 10}, {4, 7, 10}, {4, 7, 14}, {3, 7, 10, 14}, {4, 7, 11, 14},
                             {2, 7}, {5, 7}, {3, 6}, {4, 8}};
// The flavor each left-octave key picks, by key position 0..11 (F F# G G# A A# B C C# D D# E): white keys take the common ones.
const u32 kLeftFlavor[12] = {0, 6, 1, 8, 2, 9, 3, 4, 10, 5, 11, 7};
// Scales as semitones above the tonic, 7 notes each; Scale control: 0 off, then these.
const u32 kScales[7][7] = {{0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 9, 10}, {0, 2, 4, 5, 7, 9, 10},
                           {0, 2, 4, 6, 7, 9, 11}, {0, 1, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 8, 11}};

typedef u32 NoteStart(u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32);
typedef u32 NoteEnd(u32, u32, u32, u32, u32, u32);

// What a played key or a swallowed flavor key left behind, so its release undoes exactly that.
struct Held { unsigned char kind, to, count, root; signed char offsets[5]; };   // kind 1: chord (root = the note that sounds); 2: left flavor key (offsets[0] its position)
volatile Held held[16][128];
volatile u32 last_flavor[16];   // 1 + position of the left key picked most recently and still down, 0 for none
volatile u32 flavor_down[16];   // bit per left key down
volatile u32 roots[16];         // last chord root note | 0x100, and its suffix: bits 9..12
volatile u32 masks[16];         // the last chord as pitch classes above its root, bit 0 the root
volatile u32 steps, records;
volatile u32 debug_word[16];    // the last note start on each Cherd track: note, key-0 pitch, octave, gate, count

i32 control(u32 track, u32 index) { return stock<i32(u32, u32, u32, u32)>(kParameter)(kParameterState, track, index, 1); }
u32 twelfths(i32 value) { return value < 0 ? 0 : ((static_cast<u32>(value) >> 16) * 12) >> 15; }
u32 eighths(i32 value) { return value < 0 ? 0 : static_cast<u32>(value) >> 28; }
bool chord_track(u32 track) { return track < 16 && track_engine(track) == kChordEngine; }

// Where the added notes go, from the Target control (slot 3): at the bottom of its range the same track, otherwise track
// 2..8 in eighths. A target that runs no engine stays on the same track.
u32 target(u32 track) {
    const u32 pick = eighths(control(track, 3));
    if (pick == 0 || pick >= kTracks || track_engine(pick) == kNoEngine) return track;
    return pick;
}

// The added notes for a root: the picked flavor, or else the chord the Key and Scale give that degree (a triad).
// Returns how many; sets suffix to the flavor index the display names it by.
u32 chord_for(u32 track, u32 degree, u32 relative, u32 flavor_position, unsigned char* offsets, u32& suffix) {
    u32 count = 0;
    if (flavor_position) {
        suffix = kLeftFlavor[flavor_position - 1];
        for (const u32* o = kFlavors[suffix]; *o; ++o) offsets[count++] = static_cast<unsigned char>(*o);
        return count;
    }
    suffix = 0;
    const u32 scale = eighths(control(track, 1));
    if (scale >= 1 && scale <= 7 && degree < 7) {   // a white key: the chord its degree makes in the key
        const u32* rows = kScales[scale - 1];
        const u32 here = rows[degree];
        const u32 third = rows[(degree + 2) % 7] + 12 * ((degree + 2) / 7);
        const u32 fifth = rows[(degree + 4) % 7] + 12 * ((degree + 4) / 7);
        offsets[0] = static_cast<unsigned char>(third - here);
        offsets[1] = static_cast<unsigned char>(fifth - here);
        const u32 a = offsets[0], b = offsets[1];
        suffix = a == 3 && b == 7 ? 1 : a == 3 && b == 6 ? 10 : a == 4 && b == 8 ? 11 : 0;
        return 2;
    }
    // A root outside the Scale: a diminished chord on the passing notes (a semitone and a tritone above the tonic, and the
    // leading tone), otherwise a major chord, the borrowed bIII, bVI and bVII in a major key. With the Scale off, all major.
    const bool passing = scale >= 1 && scale <= 7 && (relative == 1 || relative == 6 || relative == 11);
    offsets[0] = passing ? 3 : 4;
    offsets[1] = passing ? 6 : 7;
    suffix = passing ? 10 : 0;
    return 2;
}
}

extern "C" u32 sdk_chord_note_start(u32 context, u32 track, u32 note, u32 a3, u32 a4, u32 a5, u32 a6, u32 a7,
                                    u32 a8, u32 a9, u32 a10, u32 a11) {
    if (chord_track(track) && note < 128) {
        // Which key is this? Stock adds a key to its held list only after it has started the note, so that list cannot
        // say. The unit's first key plays kKeyPitch(first key, octave) and the 24 keys are consecutive pitches: a note
        // in that span is a key. TODO: a recorded step also lands here, so a chord's added notes expand again on playback.
        const u32 octave = stock<u32(u32)>(kOctave)(track);
        const u32 base = stock<u32(u32, u32)>(kKeyPitch)(kFirstKey, octave);
        const u32 key = note - base;
        const u32 gate = note < base || key >= 24 ? 1 : key < 12 ? 3 : 4;
        debug_word[track] = (note & 0xff) | (gate << 8) | ((a10 & 0xf) << 12) |
                            ((reinterpret_cast<u32>(__builtin_return_address(0)) & 0xffff) << 16);
        if (gate != 1) {
            if (key < 12) {   // the left octave picks a flavor and does not sound or record
                held[track][note].kind = 2;
                held[track][note].offsets[0] = static_cast<unsigned char>(key);
                flavor_down[track] |= 1u << key;
                last_flavor[track] = key + 1;
                return 0;
            }
            // The right octave plays the notes it sounds as chord roots. With a Scale set, a root in it finds its degree.
            const u32 root = note;
            u32 degree = 7;
            const u32 scale = eighths(control(track, 1));
            const u32 relative = (root + 12 - twelfths(control(track, 0))) % 12;   // semitones above the Key
            if (scale >= 1 && scale <= 7)
                for (u32 d = 0; d < 7; ++d)
                    if (kScales[scale - 1][d] == relative) degree = d;
            unsigned char offsets[4] = {};
            u32 suffix = 0;
            const u32 count = chord_for(track, degree, relative, last_flavor[track], offsets, suffix);
            const u32 to = target(track);
            // Spread opens the voicing: 1 lifts the fifth an octave, 2 also the third, 3 adds the root an octave below.
            i32 adds[5];
            u32 n = count;
            for (u32 i = 0; i < count; ++i) adds[i] = offsets[i];
            const u32 spread = eighths(control(track, 2)) >> 1;
            if (spread >= 1 && n >= 2) adds[1] += 12;
            if (spread >= 2 && n >= 1) adds[0] += 12;
            if (spread >= 3) adds[n++] = -12;
            // The whole chord, root included, goes to the target track, so it sounds and records in one place.
            const u32 result = stock<NoteStart>(kNoteStart)(context, to, root, a3, a4, a5, a6, a7, a8, a9, a10, a11);
            u32 mask = 1, kept = 0;
            held[track][note].to = static_cast<unsigned char>(to);
            held[track][note].root = static_cast<unsigned char>(root);
            for (u32 i = 0; i < n; ++i) {
                const i32 played = static_cast<i32>(root) + adds[i];
                if (played < 0 || played > 127) continue;
                mask |= 1u << (((adds[i] % 12) + 12) % 12);
                held[track][note].offsets[kept++] = static_cast<signed char>(adds[i]);
                stock<NoteStart>(kNoteStart)(context, to, static_cast<u32>(played), a3, a4, a5, a6, a7, a8, a9, a10, a11);
            }
            held[track][note].count = static_cast<unsigned char>(kept);
            roots[track] = root | 0x100 | suffix << 9;
            masks[track] = mask;
            held[track][note].kind = 1;
            return result;
        }
    }
    return stock<NoteStart>(kNoteStart)(context, track, note, a3, a4, a5, a6, a7, a8, a9, a10, a11);
}

extern "C" u32 sdk_chord_note_end(u32 context, u32 track, u32 note, u32 a3, u32 a4, u32 a5) {
    if (track < 16 && note < 128) {
        if (held[track][note].kind == 2) {   // a flavor key coming up: it was never played, so nothing to end
            const u32 key = held[track][note].offsets[0];
            held[track][note].kind = 0;
            flavor_down[track] &= ~(1u << key);
            if (last_flavor[track] == key + 1) {   // fall back to the highest left key still down
                u32 next = 0;
                for (u32 k = 0; k < 12; ++k)
                    if (flavor_down[track] >> k & 1) next = k + 1;
                last_flavor[track] = next;
            }
            return 0;
        }
        if (held[track][note].kind == 1) {   // end exactly the chord that started
            const u32 to = held[track][note].to, count = held[track][note].count;
            i32 offsets[5];
            for (u32 i = 0; i < 5; ++i) offsets[i] = held[track][note].offsets[i];
            held[track][note].kind = 0;
            const u32 root = held[track][note].root;
            const u32 result = stock<NoteEnd>(kNoteEnd)(context, to, root, a3, a4, a5);
            for (u32 i = 0; i < count; ++i) stock<NoteEnd>(kNoteEnd)(context, to, static_cast<u32>(static_cast<i32>(root) + offsets[i]), a3, a4, a5);
            return result;
        }
    }
    return stock<NoteEnd>(kNoteEnd)(context, track, note, a3, a4, a5);
}

// What the display reads in place of the stock note-start counter, so the screen shows what the hook uses: the Scale (4 bits)
// and Key (4 bits) controls, the gate the last note start took (4 bits: 1 not a key, 3 left key, 4 right key), its note
// (8 bits), the Spread zone (2 bits), whether the Target track picked is empty (1 bit) and the pick (3 bits).
extern "C" u32 sdk_chord_debug(u32 track) {
    if (!chord_track(track)) return 0;
    const u32 pick = eighths(control(track, 3));
    const u32 empty = pick != 0 && pick < kTracks && track_engine(pick) == kNoEngine;
    return eighths(control(track, 1)) | (twelfths(control(track, 0)) << 4) | (((debug_word[track] >> 8) & 0xf) << 8) |
           ((debug_word[track] & 0xff) << 12) | ((eighths(control(track, 2)) >> 1) << 20) | (empty << 22) | (pick << 23);
}

// What the Cherd display reads in place of the release serial: the last chord root note (7 bits), the chord's pitch classes
// above the root (12 bits, none before the first chord), its suffix (4 bits), the target track (4 bits, 0 for the same one,
// else 1-based) and the left key picked (5 bits: its position + 1, 0 for none).
extern "C" u32 sdk_chord_probe(u32 track) {
    if (!chord_track(track)) return 0;
    const u32 to = target(track) == track ? 0 : target(track) + 1;
    return (roots[track] & 0x7f) | ((masks[track] & 0xfff) << 7) | ((roots[track] >> 9 & 0xf) << 19) | ((to & 0xf) << 23) |
           ((last_flavor[track] & 0x1f) << 27);
}

// Stock's note start records the note through 8d591fc4 (context, note, track, argument) when recording is armed; this
// counts those calls on Cherd tracks and passes them on unchanged.
extern "C" u32 sdk_chord_record(u32 context, u32 note, u32 track, u32 a3) {
    if (chord_track(track)) ++records;
    return stock<u32(u32, u32, u32, u32)>(kRecordNote)(context, note, track, a3);
}

// Stock's note start hands a note typed onto a held step to 8d592e14 (context, track, argument, flag, 0) instead of the
// recorder. This counts those calls on Cherd tracks and passes them on unchanged.
extern "C" u32 sdk_chord_step(u32 context, u32 track, u32 a2, u32 flag, u32 zero) {
    if (chord_track(track)) ++steps;
    return stock<u32(u32, u32, u32, u32, u32)>(kStepEntry)(context, track, a2, flag, zero);
}
