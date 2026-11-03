#include "../player.cpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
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
}
int main() {
    left_keys_are_silent_and_pick_the_chord(); extensions_stack_and_the_latest_quality_wins(); repeats_are_identical_and_repeat_left_presses_are_ignored();
    notes_stay_in_midi_and_state_resets(); the_page_names_the_chord();
    std::puts("Cherd Play: left keys, stacking, resets and the page passed");
}
