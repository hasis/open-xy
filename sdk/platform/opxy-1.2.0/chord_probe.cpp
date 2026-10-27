// Cherd, the chord machine: a live key on a track running kChordEngine plays a whole chord. The OP-XY's note keys run F to E
// twice with a notch between the two octaves. The left octave picks a modifier (7th, 9th, add9, sus, Spice, ...) and is not
// played; the right octave plays chords whose roots are the notes the keys sound. With no left key held a root in the machine's
// Key and Scale gets that degree's diatonic chord, so the right hand alone plays the right chords (chord_logic.hpp).
// Stock's note start (8d593a70) and note end (8d593758) take (context, track, note) then stack arguments (nine and three words);
// every call site is redirected here, and the unchanged stock function runs once for each note of the chord, all on the target
// track (the Cherd track itself when the Target control is "here"), so the recorder stores the whole chord in one place.
// A note that is not a key (a recorded step, MIDI) passes through.
#include <opxy/types.hpp>
#include "stock.hpp"
#include "chord_logic.hpp"

// Plain symbol names, without the toolchain's underscore, as the profile's hooks name them.
extern "C" {
opxy::u32 sdk_chord_note_start(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32,
                               opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_chord_note_start");
opxy::u32 sdk_chord_note_end(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_chord_note_end");
opxy::u32 sdk_chord_probe(opxy::u32) __asm__("sdk_chord_probe");
opxy::u32 sdk_chord_debug(opxy::u32) __asm__("sdk_chord_debug");
opxy::u32 sdk_chord_voicing(opxy::u32) __asm__("sdk_chord_voicing");
}

namespace {
using opxy::u32;
using opxy::i32;
using namespace opxy::platform;
const u32 kChordEngine = 42;          // Cherd's engine number in its layout
const u32 kNoteStart = 0x8d593a70, kNoteEnd = 0x8d593758;
const u32 kOctave = 0x8d58da64;       // (track): the track's octave setting
const u32 kKeyPitch = 0x8d5b6b24;     // (key code, octave): the note that key plays
const u32 kFirstKey = 26;             // key code of the keyboard's first key; 24 note keys follow
const u32 kParameterState = 0x86bd9f38, kParameter = 0x8d5aad0c;   // (state, track, index, 1): a control's live value

// Cherd's controls, by slot: Key, Scale, Spread, Target on the four main knobs; Flow behind a click of Spread's and Smooth
// behind Scale's.
const u32 kKey = 0, kScale = 1, kSpread = 2, kTarget = 3, kFlow = 5, kSmooth = 6;

typedef u32 NoteStart(u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32);
typedef u32 NoteEnd(u32, u32, u32, u32, u32, u32);

// What a played key or a swallowed modifier key left behind, so its release undoes exactly that. Keyed by the key's position on the
// keyboard, not its pitch, so changing the octave while a key is down cannot lose it.
struct Held { unsigned char kind, to, count, key; unsigned char play[8]; };   // kind 1: chord (the notes that sound), 2: modifier key
volatile Held held[16][24];
volatile u32 last_flavor[16];   // 1 + position of the left key picked most recently and still down, 0 for none
volatile u32 flavor_down[16];   // bit per left key down
volatile u32 roots[16];         // the last chord's root note, 0x100 once there is one, and its name in bits 9..13
volatile u32 masks[16];         // the last chord as pitch classes above its root, bit 0 the root
volatile u32 voicing_window[16];   // the last chord as the notes it sounds in a 32-semitone window starting on a C, one bit a semitone
volatile u32 previous_notes[16][8];   // the last chord's pitches, ascending, for Smooth
volatile u32 previous_count[16];
volatile u32 previous_root[16];       // and its root's pitch class, 12 before the first chord, for Flow
volatile u32 debug_word[16];    // the last note start on each Cherd track: note and gate

i32 control(u32 track, u32 index) { return stock<i32(u32, u32, u32, u32)>(kParameter)(kParameterState, track, index, 1); }
u32 twelfths(i32 value) { return value < 0 ? 0 : ((static_cast<u32>(value) >> 16) * 12) >> 15; }
u32 eighths(i32 value) { return value < 0 ? 0 : static_cast<u32>(value) >> 28; }
u32 sixteenths(i32 value) { return value < 0 ? 0 : static_cast<u32>(value) >> 27; }
u32 thirds(i32 value) { return value < 0 ? 0 : ((static_cast<u32>(value) >> 16) * 3) >> 15; }
bool chord_track(u32 track) { return track < 16 && track_engine(track) == kChordEngine; }

// Where the chord goes, from the Target control: its range is shared out between "here" and each track that holds an
// instrument other than Cherd, so every step of the knob is a track that makes sound.
u32 target(u32 track) {
    u32 eligible[8], n = 0;
    for (u32 t = 0; t < kTracks; ++t)
        if (t != track) {
            const u32 engine = track_engine(t);
            if (engine != kNoEngine && engine != kChordEngine) eligible[n++] = t;
        }
    const i32 value = control(track, kTarget);
    const u32 zone = value < 0 ? 0 : ((static_cast<u32>(value) >> 16) * (n + 1)) >> 15;
    return zone == 0 || zone > n ? track : eligible[zone - 1];
}
}

extern "C" u32 sdk_chord_note_start(u32 context, u32 track, u32 note, u32 a3, u32 a4, u32 a5, u32 a6, u32 a7,
                                    u32 a8, u32 a9, u32 a10, u32 a11) {
    if (chord_track(track) && note < 128) {
        // Which key is this? Stock adds a key to its held list only after it has started the note, so that list cannot
        // say. The unit's first key plays kKeyPitch(first key, octave) and the 24 keys are consecutive pitches: a note
        // in that span is a key. A recorded step lands here too; on a Cherd track that is silent and harmless.
        const u32 base = stock<u32(u32, u32)>(kKeyPitch)(kFirstKey, stock<u32(u32)>(kOctave)(track));
        const u32 key = note - base;
        const u32 gate = note < base || key >= 24 ? 1 : key < 12 ? 3 : 4;
        debug_word[track] = (note & 0xff) | (gate << 8);
        if (gate == 3) {   // the left octave picks a modifier and does not sound or record
            held[track][key].kind = 2;
            held[track][key].key = static_cast<unsigned char>(key);
            flavor_down[track] |= 1u << key;
            last_flavor[track] = key + 1;
            return 0;
        }
        if (gate == 4) {
            // The right octave plays the notes it sounds as chord roots. The held left key picks the modifier, none held
            // leaves the chord the Key and Scale give that degree.
            const u32 flow = thirds(control(track, kFlow));
            const chord_logic::Chord chord = chord_logic::make(
                sixteenths(control(track, kScale)), twelfths(control(track, kKey)), note % 12,
                last_flavor[track] ? chord_logic::left_modifier[last_flavor[track] - 1] : static_cast<u32>(chord_logic::none), flow,
                previous_count[track] ? previous_root[track] : 12);
            i32 before[8];
            for (u32 i = 0; i < 8; ++i) before[i] = static_cast<i32>(previous_notes[track][i]);
            const chord_logic::Voicing v = chord_logic::voice(static_cast<i32>(note), chord, eighths(control(track, kSpread)) >> 1,
                                                              control(track, kSmooth) >= 0x40000000, before, previous_count[track]);
            const u32 to = target(track);
            u32 result = 0, mask = 0;
            held[track][key].to = static_cast<unsigned char>(to);
            held[track][key].count = static_cast<unsigned char>(v.count);
            for (u32 i = 0; i < v.count; ++i) {
                const u32 played = static_cast<u32>(v.note[i]);
                held[track][key].play[i] = static_cast<unsigned char>(played);
                mask |= 1u << ((played + 12 - note % 12) % 12);
                const u32 r = stock<NoteStart>(kNoteStart)(context, to, played, a3, a4, a5, a6, a7, a8, a9, a10, a11);
                if (i == 0) result = r;
            }
            for (u32 i = 0; i < v.count; ++i) previous_notes[track][i] = static_cast<u32>(v.note[i]);
            previous_count[track] = v.count;
            previous_root[track] = note % 12;
            if (v.count) {   // the window starts on the C under the lowest note, or higher when the chord is wider than it
                u32 start = (static_cast<u32>(v.note[0]) / 12) * 12;
                const u32 top = static_cast<u32>(v.note[v.count - 1]);
                if (top > start + 31) start += 12 * ((top - start - 31 + 11) / 12);
                if (start > static_cast<u32>(v.note[0])) start = (static_cast<u32>(v.note[0]) / 12) * 12;
                u32 window = 0;
                for (u32 i = 0; i < v.count; ++i) {
                    const u32 n = static_cast<u32>(v.note[i]);
                    if (n >= start && n < start + 32) window |= 1u << (n - start);
                }
                voicing_window[track] = window;
            }
            roots[track] = note | 0x100 | chord.name << 9;
            masks[track] = mask;
            held[track][key].kind = 1;
            return result;
        }
    }
    return stock<NoteStart>(kNoteStart)(context, track, note, a3, a4, a5, a6, a7, a8, a9, a10, a11);
}

extern "C" u32 sdk_chord_note_end(u32 context, u32 track, u32 note, u32 a3, u32 a4, u32 a5) {
    if (chord_track(track) && note < 128) {
        const u32 base = stock<u32(u32, u32)>(kKeyPitch)(kFirstKey, stock<u32(u32)>(kOctave)(track));
        const u32 key = note - base;
        if (note >= base && key < 24) {
            if (held[track][key].kind == 2) {   // a modifier key coming up: it was never played, so nothing to end
                held[track][key].kind = 0;
                flavor_down[track] &= ~(1u << key);
                if (last_flavor[track] == key + 1) {   // fall back to the highest left key still down
                    u32 next = 0;
                    for (u32 k = 0; k < 12; ++k)
                        if (flavor_down[track] >> k & 1) next = k + 1;
                    last_flavor[track] = next;
                }
                return 0;
            }
            if (held[track][key].kind == 1) {   // end exactly the chord that started
                const u32 to = held[track][key].to, count = held[track][key].count;
                u32 play[8];
                for (u32 i = 0; i < 8; ++i) play[i] = held[track][key].play[i];
                held[track][key].kind = 0;
                u32 result = 0;
                for (u32 i = 0; i < count; ++i) {
                    const u32 r = stock<NoteEnd>(kNoteEnd)(context, to, play[i], a3, a4, a5);
                    if (i == 0) result = r;
                }
                return result;
            }
        }
    }
    return stock<NoteEnd>(kNoteEnd)(context, track, note, a3, a4, a5);
}

// What the Cherd display reads in place of the release serial: the last chord's root pitch class (4 bits), its notes as pitch
// classes above the root (12 bits, none before the first chord), its name (5 bits), the target track (4 bits, 0 for the same
// one, else 1-based), the left key held (5 bits: its position + 1, 0 for none) and whether a right-hand key is down (1 bit).
extern "C" u32 sdk_chord_probe(u32 track) {
    if (!chord_track(track)) return 0;
    const u32 to = target(track) == track ? 0 : target(track) + 1;
    u32 sounding = 0;   // a right-hand key is down: the chord on screen is the one being played
    for (u32 n = 0; n < 24 && !sounding; ++n) sounding = held[track][n].kind == 1;
    return ((roots[track] % 12) & 0xf) | ((masks[track] & 0xfff) << 4) | (((roots[track] >> 9) & 0x1f) << 16) | ((to & 0xf) << 21) |
           ((last_flavor[track] & 0x1f) << 25) | (sounding << 30);
}

// What the display reads in place of the stock note-start counter, so the screen shows what the hook uses: the Scale (4 bits) and
// Key (4 bits) controls, the gate the last note start took (4 bits: 1 not a key, 3 left key, 4 right key), its note (8 bits),
// the Spread zone (2 bits), whether Smooth is on (1 bit) and the Flow zone (2 bits).
extern "C" u32 sdk_chord_debug(u32 track) {
    if (!chord_track(track)) return 0;
    return sixteenths(control(track, kScale)) | (twelfths(control(track, kKey)) << 4) | (((debug_word[track] >> 8) & 0xf) << 8) |
           ((debug_word[track] & 0xff) << 12) | ((eighths(control(track, kSpread)) >> 1) << 20) |
           ((control(track, kSmooth) >= 0x40000000 ? 1u : 0u) << 22) | (thirds(control(track, kFlow)) << 23);
}

// The notes the last chord sounds, for the display's keyboard: one bit a semitone from a C, 32 semitones. 0 before the first chord.
extern "C" u32 sdk_chord_voicing(u32 track) { return chord_track(track) ? voicing_window[track] : 0; }
