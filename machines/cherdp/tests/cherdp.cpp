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
    Rig() { controls.shift_value[0] = 0x50000000; }   // Gate at its default, three quarters (choice 2 of 4)
    Plan plan = {};
    bool on(u32 note, u32 velocity = 90) { return cherdp::press(state, controls, note, velocity, plan); }
    bool off(u32 note) { return cherdp::release(state, note); }
    bool update(Update& u) { return cherdp::update(state, controls, u); }
    bool sounding() const { Display d = {}; cherdp::display(state, controls, d); return d.words[0] >> 31 & 1; }
    u32 classes() const { u32 m = 0; for (u32 i = 0; i < plan.count; ++i) m |= 1u << (plan.tones[i].pitch % 12); return m; }
    // Chords sound an octave under the key pressed: has() names a tone by the octave of the key, sounds() by the pitch heard.
    bool has(u32 pitch) const { return sounds(pitch - 12); }
    bool sounds(u32 pitch) const { for (u32 i = 0; i < plan.count; ++i) if (plan.tones[i].pitch == pitch) return true; return false; }
};
void left_keys_are_silent_and_pick_the_chord() {
    Rig r;
    require(r.on(Minor) && r.plan.count == 0);
    require(r.on(C4) && r.plan.count == 3 && r.has(C4) && r.has(C4 + 3) && r.has(C4 + 7));
    require(r.sounds(C4 - 12) && !r.sounds(C4));   // an octave under the key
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
        require(d.plan.count == 3 && d.plan.tones[0].pitch == roots[i] && d.classes() == pcs({d_major[i][0], d_major[i][1], d_major[i][2]}));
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
        const chord_logic::Voicing v = chord_logic::voice(static_cast<i32>(C4) - 12, chord, zone, false, nullptr, 0);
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
    for (u32 i = 0; i < u.plan.count; ++i) minor = minor || u.plan.tones[i].pitch + 12 == C4 + 3;
    require(minor && !r.update(u));                         // rebuilt once, then quiet
    r.off(Minor);
    require(r.update(u));                                   // back to major
    for (u32 i = 0; i < u.plan.count; ++i) require(u.plan.tones[i].pitch + 12 != C4 + 3);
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
// Rhythm (second page, value[4]): comp patterns strike a held chord again on the bar while the sequencer plays; the arpeggios run on
// the player clock (Controls.step, 240 steps a quarter note).
u32 steps_seen(Rig& r, Update& u, u32 count, u32* changes = nullptr) {   // run `count` player steps, draining each like the SDK
    u32 n = 0;
    for (u32 i = 0; i < count; ++i) {
        r.controls.step = true;
        for (u32 k = 0; k < 8; ++k) { const bool more = r.update(u); r.controls.step = false; if (!more) break; ++n; }
    }
    if (changes) *changes = n;
    return r.state.now;
}
void comp_strikes_again_on_the_bar() {
    for (u32 t = 0; t < 3000000; t += 37) require(cherdp::mod_bar(t) == t % 384);
    auto at = [](Rig& r, u32 ticks, bool playing = true) { r.controls.transport = opxy::Transport{1200, ticks, playing}; };
    auto step_at = [&](Rig& r, Update& u, u32 ticks, bool playing = true) {   // one step at song position `ticks`; the changes it made
        at(r, ticks, playing); r.controls.step = true; u32 n = 0;
        for (u32 k = 0; k < 8; ++k) { const bool more = r.update(u); r.controls.step = false; if (!more) break; ++n; }
        return n;
    };
    Rig pump; pump.controls.value[4] = static_cast<i32>(centre(3, 18)); Update u = {};   // four on the floor
    at(pump, 380); require(pump.on(C4) && pump.plan.count == 3);   // the press is the first strike
    require(step_at(pump, u, 383) == 0);
    require(step_at(pump, u, 2) == 1 && u.root == C4 && u.mode == Replace && u.plan.count == 3);   // the bar's beat 1, crossed between steps
    require(step_at(pump, u, 3) == 0);
    // Its 300 ms gate at 120 BPM (about 144 steps): then a rest that keeps the root held, a silent tone far in the future.
    u32 rests = 0;
    for (u32 i = 0; i < 160; ++i) if (step_at(pump, u, 3) && u.plan.count == 1 && u.plan.tones[0].velocity == 1 && u.plan.tones[0].delay == 0xffff) ++rests;
    require(rests == 1);
    require(step_at(pump, u, 97) == 1 && u.plan.count == 3);       // beat 2
    require(step_at(pump, u, 97, false) == 1 && u.plan.count == 3);   // stopped: the chord sounds held again
    require(step_at(pump, u, 97, false) == 0);
    // La pompe: on 1 a grace upstroke of the two lowest strings ~35 ms early (about 7 ticks at 120 BPM), high to low, then the downstroke raked low to high.
    Rig pompe; pompe.controls.value[4] = static_cast<i32>(centre(5, 18));
    at(pompe, 370); pompe.on(C4);
    step_at(pompe, u, 371);
    require(step_at(pompe, u, 378) == 1 && u.plan.count == 2 && u.plan.tones[0].pitch > u.plan.tones[1].pitch && u.plan.tones[0].velocity < 90);
    require(step_at(pompe, u, 1) == 1 && u.plan.count == 3 && u.plan.tones[0].pitch < u.plan.tones[2].pitch && u.plan.tones[2].delay > u.plan.tones[0].delay);
    Display d = {}; cherdp::display(pompe.state, pompe.controls, d); require(!std::strcmp(d.values[4], "pompe"));
    // Swing lays the stabs' off-beats late: the "and" of 1 (48) moves to 56 with swing.
    Rig stab; stab.controls.value[4] = static_cast<i32>(centre(1, 18)); stab.controls.value[6] = static_cast<i32>(centre(1, 3));
    at(stab, 40); stab.on(C4); step_at(stab, u, 41);
    require(step_at(stab, u, 50) == 0 && step_at(stab, u, 57) == 1);
}
void arpeggios_play_the_held_chord_on_the_player_clock() {
    Update u = {};
    Rig up; up.controls.value[4] = static_cast<i32>(centre(6, 18)); up.controls.value[5] = static_cast<i32>(centre(3, 6));   // up, sixteenths (60 steps), even
    require(up.on(C4) && up.plan.count == 1 && up.plan.tones[0].pitch + 12 == C4);   // the first note now
    u32 changes = 0;
    steps_seen(up, u, 44, &changes); require(changes == 0);                    // a gate of three quarters: 45 steps
    steps_seen(up, u, 1, &changes); require(changes == 1 && u.plan.tones[0].delay == 0xffff);   // the rest
    steps_seen(up, u, 14, &changes); require(changes == 0);
    steps_seen(up, u, 1, &changes); require(changes == 1 && u.plan.count == 1 && u.plan.tones[0].pitch + 12 == C4 + 4);   // step 60: E
    const u32 order_up[] = {C4 + 7, C4, C4 + 4};
    for (u32 n : order_up) {
        bool found = false;
        for (u32 i = 0; i < 60 && !found; ++i) { steps_seen(up, u, 1, &changes); if (changes && u.plan.tones[0].delay != 0xffff) { require(u.plan.tones[0].pitch + 12u == n); found = true; } }
        require(found);
    }
    // Down starts on top; up-down bounces without repeating the ends.
    Rig down; down.controls.value[4] = static_cast<i32>(centre(9, 18)); down.on(C4); require(down.plan.tones[0].pitch + 12 == C4 + 7);
    Rig bounce; bounce.controls.value[4] = static_cast<i32>(centre(12, 18)); bounce.controls.value[5] = static_cast<i32>(centre(5, 6));   // 1/32: 30 steps
    bounce.on(C4);
    u32 heard[7] = {bounce.plan.tones[0].pitch + 12u}, count = 1;
    while (count < 7) { steps_seen(bounce, u, 1, &changes); if (changes && u.plan.tones[0].delay != 0xffff) heard[count++] = u.plan.tones[0].pitch + 12u; }
    const u32 want[7] = {C4, C4 + 4, C4 + 7, C4 + 4, C4, C4 + 4, C4 + 7};
    for (u32 i = 0; i < 7; ++i) require(heard[i] == want[i]);
    // Octaves: up3 climbs the chord three times, 12 and 24 up, then starts over; down2 starts on the top of the upper copy.
    Rig up3; up3.controls.value[4] = static_cast<i32>(centre(8, 18)); up3.controls.value[5] = static_cast<i32>(centre(5, 6)); up3.on(C4);
    u32 climb[10] = {up3.plan.tones[0].pitch + 12u}, climbed = 1;
    while (climbed < 10) { steps_seen(up3, u, 1, &changes); if (changes && u.plan.tones[0].delay != 0xffff) climb[climbed++] = u.plan.tones[0].pitch + 12u; }
    const u32 want3[10] = {C4, C4 + 4, C4 + 7, C4 + 12, C4 + 16, C4 + 19, C4 + 24, C4 + 28, C4 + 31, C4};
    for (u32 i = 0; i < 10; ++i) require(climb[i] == want3[i]);
    Rig down2; down2.controls.value[4] = static_cast<i32>(centre(10, 18)); down2.on(C4); require(down2.plan.tones[0].pitch + 12 == C4 + 19);
    // Random never repeats a tone and stays in the chord.
    Rig random; random.controls.value[4] = static_cast<i32>(centre(15, 18)); random.controls.value[5] = static_cast<i32>(centre(5, 6)); random.on(C4);
    u32 last = random.plan.tones[0].pitch + 12u;
    for (u32 i = 0; i < 3000; ++i) {
        steps_seen(random, u, 1, &changes);
        if (changes && u.plan.tones[0].delay != 0xffff) { const u32 p = u.plan.tones[0].pitch + 12u; require(p != last && (p == C4 || p == C4 + 4 || p == C4 + 7)); last = p; }
    }
    // Swing makes pairs long-short: eighths (120 steps) become 139 + 101.
    Rig swung; swung.controls.value[4] = static_cast<i32>(centre(6, 18)); swung.controls.value[5] = static_cast<i32>(centre(1, 6)); swung.controls.value[6] = static_cast<i32>(centre(1, 3));
    swung.on(C4);
    u32 onsets[3] = {0}, seen = 1;
    while (seen < 3) { const u32 t = steps_seen(swung, u, 1, &changes); if (changes && u.plan.tones[0].delay != 0xffff) onsets[seen++] = t; }
    require(onsets[1] == 138 && onsets[2] == 240);
    // A left key re-voices the arpeggio without restarting it: the next note comes from the new chord.
    Rig re; re.controls.value[4] = static_cast<i32>(centre(6, 18)); re.controls.value[5] = static_cast<i32>(centre(3, 6)); re.on(C4);
    re.on(Minor); steps_seen(re, u, 1, &changes); require(changes == 0);
    bool minor = false;
    for (u32 i = 0; i < 60; ++i) { steps_seen(re, u, 1, &changes); if (changes && u.plan.tones[0].delay != 0xffff) minor = u.plan.tones[0].pitch + 12 == C4 + 3; }
    require(minor);
    // Turning Rhythm off strikes the whole chord; the page names the second page's values.
    re.controls.value[4] = 0;
    steps_seen(re, u, 1, &changes); require(changes == 1 && u.plan.count == 3);
    Display d = {}; up.controls.value[5] = static_cast<i32>(centre(4, 6)); up.controls.value[7] = static_cast<i32>(centre(2, 3));
    cherdp::display(up.state, up.controls, d);
    require(!std::strcmp(d.values[4], "up") && !std::strcmp(d.values[5], "1/16T") && !std::strcmp(d.values[6], "even") && !std::strcmp(d.values[7], "drunk"));
    // A step is counted once per drain, however many changes the drain makes.
    Rig many; many.controls.value[4] = static_cast<i32>(centre(6, 18));
    for (u32 n = C4; n < C4 + 8; ++n) many.on(n);
    require(steps_seen(many, u, 100) == 100);
}
void human_scatters_within_its_range() {
    Rig r; r.controls.value[7] = static_cast<i32>(centre(2, 3));   // drunk
    for (u32 i = 0; i < 200; ++i) {
        r.on(C4, 90);
        for (u32 k = 0; k < r.plan.count; ++k) require(r.plan.tones[k].velocity >= 72 && r.plan.tones[k].velocity <= 108 && r.plan.tones[k].delay <= 14);
        r.off(C4);
    }
    Rig tight; tight.on(C4, 90); for (u32 k = 0; k < tight.plan.count; ++k) require(tight.plan.tones[k].velocity == 90 && tight.plan.tones[k].delay == 0);
}
// Smooth (shape 4) leads each chord to the nearest inversion of the last one.
void smooth_leads_from_the_last_chord() {
    Rig r; r.controls.value[2] = static_cast<i32>(centre(16, 21));
    r.on(C4); r.off(C4);
    r.on(C4 + 5);   // F after C: F A C nearer C E G than F A C an octave up would be
    i32 sum = 0; for (u32 i = 0; i < r.plan.count; ++i) sum += r.plan.tones[i].pitch;
    Rig plain; plain.on(C4); plain.off(C4); plain.on(C4 + 5);
    i32 plain_sum = 0; for (u32 i = 0; i < plain.plan.count; ++i) plain_sum += plain.plan.tones[i].pitch;
    require(r.plan.count == 3 && sum < plain_sum);
    Display d = {}; cherdp::display(r.state, r.controls, d); require(!std::strcmp(d.values[2], "smth"));
}

// Lead: every key plays one note locked to the Key and Scale, the same keys as the Cherd synth's lead mode.
void lead_plays_single_scale_notes() {   // lead notes keep the key's own register
    Rig r;
    r.controls.value[2] = static_cast<i32>(centre(20, 21));   // Voicing: lead
    r.controls.value[1] = static_cast<i32>(centre(1, 35));    // Scale: major, Key C
    r.on(C4 - 12); require(r.plan.count == 1 && r.sounds(60)); r.off(C4 - 12);   // the key under C is the tonic
    r.on(lowest + 9); require(r.plan.count == 1 && r.sounds(62)); r.off(lowest + 9);   // a left-octave key plays too: D
    r.on(lowest + 8); require(r.plan.count == 1 && r.sounds(61)); r.off(lowest + 8);
    r.controls.value[1] = static_cast<i32>(centre(2, 35));    // natural minor: the third is flat
    r.on(lowest + 11); require(r.sounds(63)); r.off(lowest + 11);
    require(!r.on(lowest + 24) && r.plan.count == 0);          // beyond the 24 keys the note plays as it is
    r.on(lowest + 7); Display d = {}; cherdp::display(r.state, r.controls, d); require(std::strcmp(d.values[2], "lead") == 0 && !(d.words[0] >> 22 & 0));
}
// A header column leaves about 60 px, five letters, for its value; a longer one runs onto the next column's caption (it did, on the device).
void every_header_value_fits_its_column() {
    for (u32 key = 0; key < 20; ++key)
        for (u32 scale = 0; scale < 35; ++scale)
            for (u32 voicing = 0; voicing < 21; ++voicing)
                for (u32 flow = 0; flow < 12; ++flow) {
                    Rig r;
                    r.controls.value[0] = static_cast<i32>(centre(key, 20)); r.controls.value[1] = static_cast<i32>(centre(scale, 35));
                    r.controls.value[2] = static_cast<i32>(centre(voicing, 21)); r.controls.value[3] = static_cast<i32>(centre(flow, 12));
                    r.controls.value[4] = static_cast<i32>(centre(voicing % 10, 10)); r.controls.value[5] = static_cast<i32>(centre(flow % 6, 6));
                    r.controls.value[6] = static_cast<i32>(centre(key % 3, 3)); r.controls.value[7] = static_cast<i32>(centre(scale % 3, 3));
                    r.controls.peers = 0xff;
                    Display d = {};
                    cherdp::display(r.state, r.controls, d);
                    for (u32 i = 0; i < 8; ++i) require(std::strlen(d.values[i]) <= 5);
                }
}
}
// Flavours down at the strike stay with that root until its key-up; ones pressed after are momentary.
void flavours_held_at_the_strike_stay_with_the_root() {
    Rig r; Update u = {};
    r.on(Minor); r.on(C4); require(r.has(C4 + 3));
    r.off(Minor);                                   // the left hand lifts a moment early: still C minor
    while (r.update(u)) for (u32 i = 0; i < u.plan.count; ++i) require((u.plan.tones[i].pitch + 12) % 12 != 4);   // a rebuild keeps it minor
    r.on(Seventh); require(r.update(u) && u.root == C4);
    bool seventh = false, minor = false;
    for (u32 i = 0; i < u.plan.count; ++i) { seventh = seventh || (u.plan.tones[i].pitch + 12) % 12 == 10; minor = minor || (u.plan.tones[i].pitch + 12) % 12 == 3; }
    require(seventh && minor);                      // C-7 while the 7th is down
    while (r.update(u)) {}
    r.off(Seventh); require(r.update(u));
    seventh = minor = false;
    for (u32 i = 0; i < u.plan.count; ++i) { seventh = seventh || u.plan.tones[i].pitch % 12 == 10; minor = minor || u.plan.tones[i].pitch % 12 == 3; }
    require(!seventh && minor);                     // back to C-, the latched minor
    r.off(C4);
    r.on(C4); require(r.has(C4 + 4));               // a fresh strike: the latch went with the key-up
}
// With Smooth, a flavour over a held chord keeps the tones that stay where they sound and adds the new one next to them.
void a_flavour_keeps_a_smooth_chords_shape() {
    Rig r; Update u = {}; r.controls.value[2] = static_cast<i32>(centre(16, 21));   // smooth
    r.on(C4); r.off(C4);
    r.on(C4 + 5);                                   // F after C, led close: F A C
    u32 before[8], n = r.plan.count;
    for (u32 i = 0; i < n; ++i) before[i] = r.plan.tones[i].pitch;
    r.on(Seventh); require(r.update(u) && u.plan.count == n + 1);
    for (u32 i = 0; i < n; ++i) { bool kept = false; for (u32 k = 0; k < u.plan.count; ++k) kept = kept || u.plan.tones[k].pitch == before[i]; require(kept); }
}
// A repeated root keeps its Flow colour, even struck again after a release (Color: G then C resolves to Cmaj7, and C again stays Cmaj7).
void a_repeated_root_keeps_its_colour() {
    Rig r; r.controls.value[1] = static_cast<i32>(centre(1, 35)); r.controls.value[3] = static_cast<i32>(centre(1, 12));
    r.on(C4 + 7); r.off(C4 + 7);
    r.on(C4); const u32 first = r.plan.count; r.off(C4);
    r.on(C4); require(first == 4 && r.plan.count == 4);
}
// With comp on, a press is the pattern's short hit, not a held chord: its gate ends in a rest.
void a_comp_press_is_a_short_hit() {
    Rig r; Update u = {}; u32 changes = 0;
    r.controls.value[4] = static_cast<i32>(centre(1, 18));   // stab
    require(r.on(C4) && r.plan.count == 3);
    bool rested = false;
    for (u32 i = 0; i < 400 && !rested; ++i) { steps_seen(r, u, 1, &changes); rested = changes && u.plan.count == 1 && u.plan.tones[0].delay == 0xffff; }
    require(rested);
}
// Gate (Shift + the 1st knob) sets how much of an arpeggio note sounds: a quarter rests early, legato never rests.
void gate_shortens_or_ties_arpeggio_notes() {
    Update u = {}; u32 changes = 0;
    Rig q; q.controls.value[4] = static_cast<i32>(centre(6, 18)); q.controls.value[5] = static_cast<i32>(centre(3, 6));   // up, 60 steps
    q.controls.shift_value[0] = 0x10000000;   // a quarter: 15 steps
    q.on(C4);
    steps_seen(q, u, 14, &changes); require(changes == 0);
    steps_seen(q, u, 1, &changes); require(changes == 1 && u.plan.tones[0].delay == 0xffff);
    Rig l; l.controls.value[4] = q.controls.value[4]; l.controls.value[5] = q.controls.value[5];
    l.controls.shift_value[0] = 0x70000000;   // legato
    l.on(C4);
    for (u32 i = 0; i < 240; ++i) { steps_seen(l, u, 1, &changes); if (changes) require(u.plan.tones[0].delay != 0xffff); }
    Display d = {}; l.controls.shift = 1; cherdp::display(l.state, l.controls, d); require(!std::strcmp(d.values[0], "leg"));
}
int main() {
    left_keys_are_silent_and_pick_the_chord(); extensions_stack_and_the_latest_quality_wins(); repeats_are_identical_and_repeat_left_presses_are_ignored();
    notes_stay_in_midi_and_state_resets(); the_page_names_the_chord(); a_follower_takes_its_leaders_key_scale_and_flow();
    roots_are_tracked_by_note_not_counted(); eight_roots_at_most(); a_release_strikes_again_the_tones_another_root_shares(); keys_and_scales_give_diatonic_chords(); flow_dresses_the_degrees();
    spreads_follow_the_chord_logic(); left_keys_follow_the_keyboard_octave(); held_chords_follow_modifiers_and_controls(); strums_run_up_down_and_alternate(); alt_plays_the_altered_dominant_and_the_page_names_it(); lead_plays_single_scale_notes(); comp_strikes_again_on_the_bar(); arpeggios_play_the_held_chord_on_the_player_clock(); human_scatters_within_its_range(); smooth_leads_from_the_last_chord(); every_header_value_fits_its_column();
    flavours_held_at_the_strike_stay_with_the_root(); a_flavour_keeps_a_smooth_chords_shape(); a_repeated_root_keeps_its_colour(); a_comp_press_is_a_short_hit(); gate_shortens_or_ties_arpeggio_notes();
    std::puts("Cherd Play: left keys, stacking, resets and the page passed");
}
