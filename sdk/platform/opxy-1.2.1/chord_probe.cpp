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
const u32 kNoteStart = 0x8d595738, kNoteEnd = 0x8d595420;
const u32 kOctave = 0x8d58f65c;       // (track): the track's octave setting
const u32 kKeyPitch = 0x8d5b89ac;     // (key code, octave): the note that key plays
const u32 kFirstKey = 26;             // key code of the keyboard's first key; 24 note keys follow
const u32 kParameterState = 0x86bd027c, kParameter = 0x8d5ac9dc;   // (state, track, index, 1): a control's live value

// Cherd's controls, by slot: Key, Scale, Spread, Target on the four main knobs; Flow behind a click of Spread's and Smooth
// behind Scale's.
const u32 kKey = 0, kScale = 1, kSpread = 2, kTarget = 3, kMode = 4, kFlow = 5, kSmooth = 6;

typedef u32 NoteStart(u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32);
typedef u32 NoteEnd(u32, u32, u32, u32, u32, u32);

// What a played key or a swallowed modifier key left behind, so its release undoes exactly that. Keyed by the key's position on the
// keyboard, not its pitch, so changing the octave while a key is down cannot lose it.
struct Held { unsigned char kind, to, count, key; unsigned char play[8]; };   // kind 1: chord (the notes that sound), 2: modifier key
volatile Held held[16][24];
volatile u32 last_flavor[16];   // 1 + position of the left key picked most recently and still down, 0 for none
volatile u32 last_quality[16];   // 1 + position of the quality key (major, minor, dim, sus, borrow) picked most recently and still down
volatile u32 flavor_down[16];   // bit per left key down
volatile u32 root_class[16];    // the last chord's root pitch class and name, for the display
volatile u32 chord_name[16];
volatile u32 masks[16];         // the last chord as pitch classes above its root, bit 0 the root
volatile u32 voicing_window[16];   // the last chord as the notes it sounds in a 32-semitone window starting on a C, one bit a semitone
volatile u32 previous_notes[16][8];   // the last chord's pitches, ascending, for Smooth
volatile u32 previous_count[16];
volatile u32 previous_root[16];       // and its root's pitch class, 12 before the first chord, for Flow
volatile u32 flow_from[16];           // the root that came before the current root's first hit: Flow reads this, so a key struck twice is the same chord twice
volatile u32 debug_word[16];    // the last note start on each Cherd track: note and gate

i32 control(u32 track, u32 index) { return stock<i32(u32, u32, u32, u32)>(kParameter)(kParameterState, track, index, 1); }
u32 twelfths(i32 value) { return value < 0 ? 0 : ((static_cast<u32>(value) >> 16) * 12) >> 15; }
u32 eighths(i32 value) { return value < 0 ? 0 : static_cast<u32>(value) >> 28; }
// Lead mode (the Mode control at or past half): the keyboard plays single notes locked to the scale instead of chords.
bool lead_mode(u32 track) { return control(track, kMode) >= 0x40000000; }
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
        const bool locked = lead_mode(track);
        const u32 gate = note < base || key >= 24 ? 1 : locked ? 4 : key < 12 ? 3 : 4;
        debug_word[track] = (note & 0xff) | (gate << 8);
        if (gate == 3) {   // the left octave picks a modifier and does not sound or record
            held[track][key].kind = 2;
            held[track][key].key = static_cast<unsigned char>(key);
            flavor_down[track] |= 1u << key;
            last_flavor[track] = key + 1;
            if (chord_logic::is_quality(chord_logic::left_modifier[key])) last_quality[track] = key + 1;
            return 0;
        }
        if (gate == 4) {
            // The right octave plays the notes it sounds as chord roots. The held left key picks the modifier, none held leaves the chord the
            // Key and Scale give that degree. In lead mode every key plays its one note, locked to the scale, and nothing about chords applies.
            const u32 scale_zone = chord_logic::scale_zone_of(control(track, kScale)), key_pc = chord_logic::key_of_zone(twelfths(control(track, kKey)));
            chord_logic::Chord chord = {};
            chord_logic::Voicing v = {};
            i32 root_pitch = static_cast<i32>(note);
            if (locked) {
                root_pitch = chord_logic::lead_note(key, key_pc, scale_zone, static_cast<i32>(base) + 7);
                if (root_pitch < 0 || root_pitch > 127) return 0;
                v.note[v.count++] = root_pitch;
            } else {
                const u32 flow = chord_logic::flow_zone_of(control(track, kFlow));
                const u32 last_root = previous_count[track] ? previous_root[track] : 12;
                if (static_cast<u32>(root_pitch) % 12 != last_root) flow_from[track] = last_root;
                chord = chord_logic::make_held(scale_zone, key_pc, static_cast<u32>(root_pitch) % 12,
                                               last_quality[track] ? chord_logic::left_modifier[last_quality[track] - 1] : static_cast<u32>(chord_logic::none),
                                               chord_logic::extensions_of(flavor_down[track]), flow, flow_from[track]);
                i32 before[8];
                for (u32 i = 0; i < 8; ++i) before[i] = static_cast<i32>(previous_notes[track][i]);
                v = chord_logic::voice(root_pitch, chord, eighths(control(track, kSpread)) >> 1, control(track, kSmooth) >= 0x40000000, before,
                                       previous_count[track]);
            }
            const u32 root_pc = static_cast<u32>(root_pitch) % 12;
            const u32 to = target(track);
            u32 result = 0, mask = 0;
            held[track][key].to = static_cast<unsigned char>(to);
            held[track][key].count = static_cast<unsigned char>(v.count);
            for (u32 i = 0; i < v.count; ++i) {
                const u32 played = static_cast<u32>(v.note[i]);
                held[track][key].play[i] = static_cast<unsigned char>(played);
                mask |= 1u << ((played + 12 - root_pc) % 12);
                const u32 r = stock<NoteStart>(kNoteStart)(context, to, played, a3, a4, a5, a6, a7, a8, a9, a10, a11);
                if (i == 0) result = r;
            }
            if (!locked) {   // Smooth and Flow follow the chords, not the lead notes
                for (u32 i = 0; i < v.count; ++i) previous_notes[track][i] = static_cast<u32>(v.note[i]);
                previous_count[track] = v.count;
                previous_root[track] = root_pc;
            }
            if (v.count) {   // the window starts on a C: the one under the lowest note, or an octave or two higher when that shows more of a wide chord
                const u32 lowest = (static_cast<u32>(v.note[0]) / 12) * 12;
                u32 best_visible = 0, window = 0;
                for (u32 candidate = lowest; candidate <= lowest + 24; candidate += 12) {
                    u32 bits = 0, visible = 0;
                    for (u32 i = 0; i < v.count; ++i) {
                        const u32 n = static_cast<u32>(v.note[i]);
                        if (n >= candidate && n < candidate + 32) { bits |= 1u << (n - candidate); ++visible; }
                    }
                    if (visible > best_visible) { best_visible = visible; window = bits; }
                }
                voicing_window[track] = window;
            }
            root_class[track] = root_pc;
            chord_name[track] = chord.name;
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
                if (last_quality[track] == key + 1) last_quality[track] = chord_logic::quality_key_of(flavor_down[track]);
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

// What the Cherd display reads in place of the release serial: chord_logic::Shown, packed.
extern "C" u32 sdk_chord_probe(u32 track) {
    if (!chord_track(track)) return 0;
    chord_logic::Shown shown = {};
    shown.root_class = root_class[track];
    shown.notes = masks[track];
    shown.name = chord_name[track];
    shown.target = target(track) == track ? 0 : target(track) + 1;
    shown.held = last_flavor[track];
    shown.sharp = chord_logic::spelled_sharp(chord_logic::scale_zone_of(control(track, kScale)), chord_logic::key_of_zone(twelfths(control(track, kKey))), root_class[track] % 12);
    for (u32 n = 0; n < 24 && !shown.sounding; ++n) shown.sounding = held[track][n].kind == 1;   // a right-hand key is down
    return chord_logic::pack(shown);
}

// What the display reads in place of the stock note-start counter, so the screen shows what the hook uses: the Scale (6 bits: five below the top, the sixth in the lowest bit) and
// Key (4 bits) controls, and in the top bit whether the Key is spelled with a sharp, the gate the last note start took (4 bits: 1 not a key, 3 left key, 4 right key), its note (8 bits),
// the Spread zone (2 bits), whether Smooth is on (1 bit), the Flow zone (4 bits: two below the lead bit, two in bits 1 and 2) and whether lead mode is on (1 bit).
extern "C" u32 sdk_chord_debug(u32 track) {
    if (!chord_track(track)) return 0;
    const u32 flow = chord_logic::flow_zone_of(control(track, kFlow));
    // With Scale off a genre plays in its own scale, and the header shows that one (lead mode ignores genres).
    const u32 scale = lead_mode(track) ? chord_logic::scale_zone_of(control(track, kScale)) : chord_logic::effective_zone(chord_logic::scale_zone_of(control(track, kScale)), flow);
    return ((scale & 0x1f) << 26) | (scale >> 5) | (chord_logic::key_of_zone(twelfths(control(track, kKey))) << 4) | (((debug_word[track] >> 8) & 0xf) << 8) |
           ((debug_word[track] & 0xff) << 12) | ((eighths(control(track, kSpread)) >> 1) << 20) |
           ((control(track, kSmooth) >= 0x40000000 ? 1u : 0u) << 22) | ((chord_logic::flow_zone_of(control(track, kFlow)) & 3) << 23) | ((chord_logic::flow_zone_of(control(track, kFlow)) >> 2) << 1) | (lead_mode(track) ? 1u << 25 : 0u) |
           (chord_logic::spelled_sharp(chord_logic::scale_zone_of(control(track, kScale)), chord_logic::key_of_zone(twelfths(control(track, kKey))), chord_logic::key_of_zone(twelfths(control(track, kKey)))) ? 1u << 31 : 0u);
}

// The notes the last chord sounds, for the display's keyboard: one bit a semitone from a C, 32 semitones. 0 before the first chord.
extern "C" u32 sdk_chord_voicing(u32 track) { return chord_track(track) ? voicing_window[track] : 0; }
