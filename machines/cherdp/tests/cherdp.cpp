#include "../player.cpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#define require(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::abort(); } } while (0)
using namespace opxy;
using namespace opxy::player;
namespace {
const u32 lowest = 53, C4 = 72;   // the keyboard's F, and a root in its right octave
const u32 Minor = lowest + 3, Major = lowest + 5, Seventh = lowest + 9;   // left keys by position from the F
struct Rig {
    cherdp::State state = {};
    Controls controls = {{0, 0, 0, 0}, lowest};   // Key C, Scale off, Spread close, Flow off
    Plan plan = {};
    bool on(u32 note, u32 velocity = 90) { return cherdp::press(state, controls, note, velocity, plan); }
    bool off(u32 note) { return cherdp::release(state, note); }
    bool update(Update& u) { return cherdp::update(state, controls, u); }
    bool sounding() const { Display d = {}; cherdp::display(state, controls, d); return d.words[0] >> 31 & 1; }
    u32 classes() const { u32 m = 0; for (u32 i = 0; i < plan.count; ++i) m |= 1u << (plan.tones[i].pitch % 12); return m; }
    bool has(u32 pitch) const { for (u32 i = 0; i < plan.count; ++i) if (plan.tones[i].pitch == pitch) return true; return false; }
};
void left_keys_are_silent_and_pick_the_chord() {
    Rig r;
    require(r.on(Minor) && r.plan.count == 0);
    require(r.on(C4) && r.plan.count == 3 && r.has(C4) && r.has(C4 + 3) && r.has(C4 + 7));
    for (u32 i = 0; i < r.plan.count; ++i) require(r.plan.tones[i].velocity == 90 && r.plan.tones[i].delay == 0);
    require(!r.off(C4));          // a root: stock releases its chord
    require(r.off(Minor));        // a left key: nothing to release
    require(r.on(C4) && r.has(C4 + 4) && !r.has(C4 + 3));   // the quality is gone: C major again
    require(!r.off(C4));
}
void extensions_stack_and_the_latest_quality_wins() {
    Rig r;
    r.on(Minor); r.on(Major);
    r.on(C4); require(r.has(C4 + 4) && !r.has(C4 + 3));   // major was pressed last
    r.off(C4);
    r.off(Major);                                         // minor takes over again
    r.on(C4); require(r.has(C4 + 3)); r.off(C4);
    r.on(Seventh);
    r.on(C4); require(r.plan.count == 4 && r.has(C4 + 3) && r.has(C4 + 10)); r.off(C4);
}
void repeats_are_identical_and_repeat_left_presses_are_ignored() {
    Rig r;
    r.on(Major); require(r.on(Major) && r.plan.count == 0);   // key repeat while down
    r.on(C4); Plan first = r.plan; r.off(C4);
    r.on(C4 + 2); r.off(C4 + 2);
    r.on(C4); require(std::memcmp(&first, &r.plan, sizeof first) == 0);
}
void notes_stay_in_midi_and_state_resets() {
    Rig r;
    r.on(Major); r.on(127);
    for (u32 i = 0; i < r.plan.count; ++i) require(r.plan.tones[i].pitch <= 127);
    cherdp::reset(r.state);
    r.on(C4); require(r.has(C4 + 4));   // the held Major key was forgotten
    require(r.on(200) && r.plan.count == 0);
}
void the_page_names_the_chord() {
    Rig r; Display d = {};
    cherdp::display(r.state, r.controls, d);
    require(d.lit == 0 && d.text[0] == 0 && !std::strcmp(d.values[0], "C") && !std::strcmp(d.values[1], "off") && !std::strcmp(d.values[2], "close"));
    r.on(Minor); r.on(C4);
    cherdp::display(r.state, r.controls, d);
    require(!std::strcmp(d.text, "C-"));
    require((d.lit >> 12 & 0xfff) == 1u << 3);       // the minor key
    require((d.lit & 0xfff) == 1u << ((0 + 12 - 5) % 12));   // the C key in the right octave
}
u32 centre(u32 choice, u32 choices) { const u32 width = 0x7fffffffu / choices; return choice * width + width / 2; }
void a_follower_takes_its_leaders_key_scale_and_flow() {
    const i32 leader[4] = {static_cast<i32>(centre(1, 20)), static_cast<i32>(centre(1, 35)), 0, static_cast<i32>(centre(3, 11))};   // G major, pop
    Rig own, follower;
    own.controls.value[0] = leader[0]; own.controls.value[1] = leader[1]; own.controls.value[3] = leader[3];
    follower.controls.value[0] = static_cast<i32>(centre(12 + 2, 20));   // follow track 3
    follower.controls.value[1] = static_cast<i32>(centre(5, 35));        // its own scale, ignored while the leader is there
    follower.controls.peers = 1u << 2;
    for (u32 i = 0; i < 4; ++i) follower.controls.peer_value[2][i] = leader[i];
    for (u32 root = C4; root < C4 + 12; ++root) {
        own.on(root); follower.on(root);
        require(own.plan.count == follower.plan.count && std::memcmp(&own.plan, &follower.plan, sizeof own.plan) == 0);
        own.off(root); follower.off(root);
    }
    Display d = {};
    follower.on(C4);
    cherdp::display(follower.state, follower.controls, d);
    require(!std::strcmp(d.values[0], "T3 G") && !std::strcmp(d.values[1], "major") && !std::strcmp(d.values[3], "pop"));
    // The leader is gone: the follower plays on its own scale in C. One that follows another is not a leader.
    follower.off(C4);
    follower.controls.peers = 0;
    cherdp::display(follower.state, follower.controls, d);
    require(!std::strcmp(d.values[0], "T3 C") && !std::strcmp(d.values[1], "lyd"));
    follower.controls.peers = 1u << 2;
    follower.controls.peer_value[2][0] = static_cast<i32>(centre(13, 20));
    cherdp::display(follower.state, follower.controls, d);
    require(!std::strcmp(d.values[0], "T3 C") && !std::strcmp(d.values[1], "lyd"));
}

u32 pcs(std::initializer_list<u32> pitch_classes) { u32 m = 0; for (u32 c : pitch_classes) m |= 1u << c; return m; }
void roots_are_tracked_by_note_not_counted() {
    Rig r;
    r.on(C4); require(r.sounding());
    r.off(C4 + 20);                 // a note that was never held does not end the sounding root
    require(r.sounding());
    r.on(C4); r.off(C4);            // a root struck again holds one slot, so one release ends it
    require(!r.sounding());
}
void eight_roots_at_most() {
    Rig r;
    for (u32 n = C4; n < C4 + 8; ++n) { require(r.on(n) && r.plan.count > 0); }
    require(r.on(C4 + 8) && r.plan.count == 0);   // a ninth is swallowed
    r.off(C4);
    require(r.on(C4 + 8) && r.plan.count > 0);    // a freed slot takes it
}
void keys_and_scales_give_diatonic_chords() {
    Rig d;   // D major
    d.controls.value[0] = static_cast<i32>(centre(2, 20)); d.controls.value[1] = static_cast<i32>(centre(1, 35));
    const u32 d_major[7][3] = {{2, 6, 9}, {4, 7, 11}, {6, 9, 1}, {7, 11, 2}, {9, 1, 4}, {11, 2, 6}, {1, 4, 7}};
    const u32 roots[7] = {62, 64, 66, 67, 69, 71, 73};
    for (u32 i = 0; i < 7; ++i) {
        d.on(roots[i] + 12);
        require(d.plan.count == 3 && d.plan.tones[0].pitch == roots[i] + 12 && d.classes() == pcs({d_major[i][0], d_major[i][1], d_major[i][2]}));
        d.off(roots[i] + 12);
    }
    Rig a;   // A natural minor
    a.controls.value[0] = static_cast<i32>(centre(3, 20)); a.controls.value[1] = static_cast<i32>(centre(2, 35));
    const u32 a_minor[7][3] = {{9, 0, 4}, {11, 2, 5}, {0, 4, 7}, {2, 5, 9}, {4, 7, 11}, {5, 9, 0}, {7, 11, 2}};
    const u32 aroots[7] = {69, 71, 72, 74, 76, 77, 79};
    for (u32 i = 0; i < 7; ++i) {
        a.on(aroots[i]);
        require(a.plan.count == 3 && a.classes() == pcs({a_minor[i][0], a_minor[i][1], a_minor[i][2]}));
        a.off(aroots[i]);
    }
}
void flow_dresses_the_degrees() {
    Rig r;   // C major with Soul: a seventh on every degree but the seventh
    r.controls.value[1] = static_cast<i32>(centre(1, 35)); r.controls.value[3] = static_cast<i32>(centre(4, 11));
    r.on(C4); require(r.plan.count == 4 && r.classes() == pcs({0, 4, 7, 11})); r.off(C4);
    r.on(C4 + 2); require(r.plan.count == 4 && r.classes() == pcs({2, 5, 9, 0})); r.off(C4 + 2);
    r.on(C4 + 11); require(r.plan.count == 3); r.off(C4 + 11);
    r.controls.value[3] = 0;   // off again: plain triads
    r.on(C4); require(r.plan.count == 3);
}
void spreads_follow_the_chord_logic() {
    for (u32 zone = 0; zone < 4; ++zone) {
        Rig r;
        r.controls.value[2] = static_cast<i32>(centre(zone * 4, 21));
        const chord_logic::Chord chord = chord_logic::make_held(0, 0, C4 % 12, chord_logic::none, 0, 0, 12);
        const chord_logic::Voicing v = chord_logic::voice(static_cast<i32>(C4), chord, zone, false, nullptr, 0);
        r.on(C4);
        require(r.plan.count == v.count);
        for (u32 i = 0; i < v.count; ++i) require(r.plan.tones[i].pitch == v.note[i]);
    }
}
void left_keys_follow_the_keyboard_octave() {
    Rig r;
    r.controls.lowest_key = lowest - 12;   // the keyboard an octave down: its left octave is 41..52, so 56 is a root
    require(r.on(lowest - 12 + 3) && r.plan.count == 0);   // minor, silent
    require(r.on(C4) && r.has(C4 + 3));
    require(r.on(Minor) && r.plan.count > 0);              // played where the left octave used to be: a root now
}
void a_release_strikes_again_the_tones_another_root_shares() {
    Rig r; Update u = {};
    r.on(C4);                       // C E G
    r.on(C4 + 7);                   // G B D, sharing the G with the C chord
    const Plan a = r.plan;
    require(!r.update(u));          // nothing pending while both are held
    r.off(C4 + 7);
    require(r.update(u) && u.root == C4 && u.mode == Replace && u.plan.count == 3 && u.plan.tones[0].delay == 0);
    require(!r.update(u));          // once
    r.on(C4 + 7); r.off(C4);        // the other way round
    require(r.update(u) && u.root == C4 + 7 && std::memcmp(&u.plan.tones, &a.tones, sizeof(Tone) * a.count) == 0);
    r.off(C4 + 7);
    r.on(C4); r.on(C4 + 1); r.off(C4 + 1);   // C#: C# F G#, no tone shared with C E G
    require(!r.update(u));
}
void held_chords_follow_modifiers_and_controls() {
    Rig r; Update u = {};
    require(!r.update(u));                                  // nothing held, nothing to rebuild
    r.on(C4); require(!r.update(u));                        // nothing changed
    r.on(Minor);
    require(r.update(u) && u.root == C4 && u.mode == Replace && u.plan.count == 3);
    bool minor = false;
    for (u32 i = 0; i < u.plan.count; ++i) minor = minor || u.plan.tones[i].pitch == C4 + 3;
    require(minor && !r.update(u));                         // rebuilt once, then quiet
    r.off(Minor);
    require(r.update(u));                                   // back to major
    for (u32 i = 0; i < u.plan.count; ++i) require(u.plan.tones[i].pitch != C4 + 3);
    r.controls.value[2] = static_cast<i32>(centre(4, 21));   // spread to open
    require(r.update(u) && !r.update(u));
    r.controls.value[0] = static_cast<i32>(centre(2, 20));  // Key to D
    require(r.update(u) && !r.update(u));
    r.off(C4);
    r.on(Minor);
    require(!r.update(u));                                  // no root held
}

// Voicing choices are shape * 4 + strum: off, up, down, alternate.
void strums_run_up_down_and_alternate() {
    auto delays_ascending = [](const Plan& p) { for (u32 i = 1; i < p.count; ++i) if (p.tones[i].delay <= p.tones[i - 1].delay) return false; return true; };
    auto delays_descending = [](const Plan& p) { for (u32 i = 1; i < p.count; ++i) if (p.tones[i].delay >= p.tones[i - 1].delay) return false; return true; };
    Rig off; off.controls.value[2] = static_cast<i32>(centre(0, 21));
    off.on(C4); for (u32 i = 0; i < off.plan.count; ++i) require(off.plan.tones[i].delay == 0);
    Rig up; up.controls.value[2] = static_cast<i32>(centre(1, 21));
    up.on(C4); require(up.plan.count == 3 && up.plan.tones[0].delay == 0 && delays_ascending(up.plan));
    Rig down; down.controls.value[2] = static_cast<i32>(centre(2, 21));
    down.on(C4); require(down.plan.count == 3 && down.plan.tones[2].delay == 0 && delays_descending(down.plan));
    Rig alt; alt.controls.value[2] = static_cast<i32>(centre(3, 21));
    alt.on(C4); require(delays_ascending(alt.plan)); alt.off(C4);          // the first chord strums up,
    alt.on(C4); require(delays_descending(alt.plan)); alt.off(C4);         // the next down,
    alt.on(C4); require(delays_ascending(alt.plan));                       // and back
    // A rebuild of a held chord keeps its direction; the shape and strum each change what it sounds.
    Update u = {};
    alt.on(Minor); require(alt.update(u) && u.plan.count == 3 && delays_ascending(u.plan));
    // A harder hit strums faster: the gap between notes shrinks as velocity rises.
    Rig soft, hard; soft.controls.value[2] = hard.controls.value[2] = static_cast<i32>(centre(1, 21));
    soft.on(C4, 20); hard.on(C4, 120);
    require(soft.plan.tones[1].delay > hard.plan.tones[1].delay && hard.plan.tones[1].delay > 0);
    // The curve: soft hits stay apart from medium ones, and the ends are the two constants.
    require(cherdp::strum_step(0) == cherdp::kStrumSlow && cherdp::strum_step(127) == cherdp::kStrumFast);
    require(cherdp::strum_step(8) < cherdp::kStrumSlow - 3 && cherdp::strum_step(8) > cherdp::strum_step(37) + 4);
    for (u32 v = 1; v <= 127; ++v) require(cherdp::strum_step(v) <= cherdp::strum_step(v - 1));
    Rig wide_up; wide_up.controls.value[2] = static_cast<i32>(centre(9, 21));   // wide, strummed up
    wide_up.on(C4); require(wide_up.plan.count >= 3 && delays_ascending(wide_up.plan));
    Display d = {};
    cherdp::display(wide_up.state, wide_up.controls, d);
    require(!std::strcmp(d.values[2], "wide^"));
}
// The Alt key (position 8, where Borrow was) makes the root a dominant altered by the keys beside it: alone 7b9, with add9 (position 6) 7#9, with Spice
// (position 11) the full altered chord; the page names it.
void alt_plays_the_altered_dominant_and_the_page_names_it() {
    const u32 Alt = lowest + 8, Add9 = lowest + 6, Spice = lowest + 11, Dim = lowest + 1;
    Rig r; Display d = {};
    r.on(Alt); require(r.plan.count == 0);                                   // silent, like every left key
    r.on(C4); require(r.classes() == pcs({0, 4, 7, 10, 1}) && r.plan.count == 5);   // C7b9
    cherdp::display(r.state, r.controls, d); require(!std::strcmp(d.text, "C7b9"));
    r.off(C4);
    r.on(Add9); r.on(C4); require(r.classes() == pcs({0, 4, 7, 10, 3}));      // C7#9
    cherdp::display(r.state, r.controls, d); require(!std::strcmp(d.text, "C7#9"));
    r.off(C4); r.off(Add9);
    r.on(Dim); r.on(C4); require(r.classes() == pcs({0, 4, 6, 10}));           // C7b5: Dim under Alt is the flat five
    r.off(C4); r.off(Dim);
    r.on(Spice); r.on(C4); require(r.classes() == pcs({0, 4, 10, 1, 3, 8}));   // C7alt: no fifth
    cherdp::display(r.state, r.controls, d); require(!std::strcmp(d.text, "C7ALT"));
    // Alt does not care about the key, the scale or the genre, and letting go of it brings the diatonic chord back.
    r.off(C4); r.off(Spice); r.off(Alt);
    r.controls.value[0] = static_cast<i32>(centre(5, 20)); r.controls.value[1] = static_cast<i32>(centre(8, 35)); r.controls.value[3] = static_cast<i32>(centre(6, 11));
    r.on(Alt); r.on(C4 + 2); require(r.classes() == pcs({2, 6, 9, 0, 3}));    // D7b9 in any setting
    r.off(C4 + 2); r.off(Alt);
    r.on(C4 + 2); require(r.plan.count >= 3 && !(r.classes() >> 3 & 1 && r.classes() >> 6 & 1 && r.classes() >> 0 & 1 && r.classes() >> 9 & 1 && r.classes() & 2));
}
// Comp: a held chord is struck again on a pattern's steps of the song, the downbeats hardest, and only while the sequencer plays.
void comp_strikes_again_on_the_beat() {
    for (u32 t = 0; t < 600000; t += 7) require(cherdp::song_step(opxy::Transport{1200, t, true}) == t / 24);   // the shift-multiply is exact
    auto at = [](Rig& r, u32 ticks, bool playing = true) { r.controls.transport = opxy::Transport{1200, ticks, playing}; };
    Rig pump; pump.controls.value[2] = static_cast<i32>(centre(19, 21)); Update u = {};   // four on the floor: steps 0, 4, 8, 12
    at(pump, 0); require(pump.on(C4) && pump.plan.count == 3 && pump.plan.tones[2].delay == 0);   // the press is the first strike, no strum
    require(!pump.update(u));                                  // the same step: nothing more
    at(pump, 24); require(!pump.update(u));                    // step 1 is not in the pattern
    at(pump, 96); require(pump.update(u) && u.root == C4 && u.mode == Replace && u.plan.count == 3 && u.plan.tones[0].velocity == 90);
    require(!pump.update(u));                                  // struck once for the step
    at(pump, 96 * 4); require(pump.update(u));                 // the next bar's step 0
    at(pump, 96 * 4 + 24, false); require(!pump.update(u));    // stopped: nothing
    Rig stab; stab.controls.value[2] = static_cast<i32>(centre(17, 21)); at(stab, 0); stab.on(C4);   // offbeat stabs: steps 2, 6, 10, 14
    at(stab, 48); require(stab.update(u) && u.plan.tones[0].velocity == 72);   // an offbeat: softer
    at(stab, 72); require(!stab.update(u));
    stab.off(C4); at(stab, 6 * 24); require(!stab.update(u));  // released: no root
    Rig later; later.controls.value[2] = static_cast<i32>(centre(18, 21)); at(later, 0, false); later.on(C4);   // charleston, pressed while stopped
    at(later, 0); require(later.update(u));                    // playing from step 0 strikes it
    Display d = {}; cherdp::display(later.state, later.controls, d); require(std::strcmp(d.values[2], "chrl") == 0);
}

// Lead: every key plays one note locked to the Key and Scale, the same keys as the Cherd synth's lead mode.
void lead_plays_single_scale_notes() {
    Rig r;
    r.controls.value[2] = static_cast<i32>(centre(16, 21));   // Voicing: lead
    r.controls.value[1] = static_cast<i32>(centre(1, 35));    // Scale: major, Key C
    r.on(C4 - 12); require(r.plan.count == 1 && r.has(60)); r.off(C4 - 12);   // the key under C is the tonic
    r.on(lowest + 9); require(r.plan.count == 1 && r.has(62)); r.off(lowest + 9);   // a left-octave key plays too: D
    r.on(lowest + 8); require(r.plan.count == 1 && r.has(61)); r.off(lowest + 8);
    r.controls.value[1] = static_cast<i32>(centre(2, 35));    // natural minor: the third is flat
    r.on(lowest + 11); require(r.has(63)); r.off(lowest + 11);
    require(!r.on(lowest + 24) && r.plan.count == 0);          // beyond the 24 keys the note plays as it is
    r.on(lowest + 7); Display d = {}; cherdp::display(r.state, r.controls, d); require(std::strcmp(d.values[2], "lead") == 0 && !(d.words[0] >> 22 & 0));
}
// A header column leaves about 60 px, five letters, for its value; a longer one runs onto the next column's caption (it did, on the device).
void every_header_value_fits_its_column() {
    for (u32 key = 0; key < 20; ++key)
        for (u32 scale = 0; scale < 35; ++scale)
            for (u32 voicing = 0; voicing < 21; ++voicing)
                for (u32 flow = 0; flow < 11; ++flow) {
                    Rig r;
                    r.controls.value[0] = static_cast<i32>(centre(key, 20)); r.controls.value[1] = static_cast<i32>(centre(scale, 35));
                    r.controls.value[2] = static_cast<i32>(centre(voicing, 21)); r.controls.value[3] = static_cast<i32>(centre(flow, 11));
                    r.controls.peers = 0xff;
                    Display d = {};
                    cherdp::display(r.state, r.controls, d);
                    for (u32 i = 0; i < 4; ++i) require(std::strlen(d.values[i]) <= 5);
                }
}
}
int main() {
    left_keys_are_silent_and_pick_the_chord(); extensions_stack_and_the_latest_quality_wins(); repeats_are_identical_and_repeat_left_presses_are_ignored();
    notes_stay_in_midi_and_state_resets(); the_page_names_the_chord(); a_follower_takes_its_leaders_key_scale_and_flow();
    roots_are_tracked_by_note_not_counted(); eight_roots_at_most(); a_release_strikes_again_the_tones_another_root_shares(); keys_and_scales_give_diatonic_chords(); flow_dresses_the_degrees();
    spreads_follow_the_chord_logic(); left_keys_follow_the_keyboard_octave(); held_chords_follow_modifiers_and_controls(); strums_run_up_down_and_alternate(); alt_plays_the_altered_dominant_and_the_page_names_it(); lead_plays_single_scale_notes(); comp_strikes_again_on_the_beat(); every_header_value_fits_its_column();
    std::puts("Cherd Play: left keys, stacking, resets and the page passed");
}
