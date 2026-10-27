// Musical vectors for the Chord Play player, compiled for the host by tests/test_players.py.
#include "../player.cpp"
#include <cstdio>

namespace {
int failures = 0;
opxy::i32 step(unsigned index, unsigned count) {   // the centre of an encoder step
    return static_cast<opxy::i32>((2ull * index + 1) * 0x40000000ull / count);
}
void expect(const char* what, const opxy::player::Plan& plan, const int* pitches, const int* delays, unsigned count) {
    bool ok = plan.count == count;
    for (unsigned i = 0; ok && i < count; ++i) ok = plan.tones[i].pitch == pitches[i] && plan.tones[i].delay == delays[i] && plan.tones[i].velocity == 90;
    if (!ok) {
        ++failures;
        std::printf("FAIL %s:", what);
        for (unsigned i = 0; i < plan.count; ++i) std::printf(" %d@%d", plan.tones[i].pitch, plan.tones[i].delay);
        std::printf("\n");
    }
}
void check(const char* what, bool ok) { if (!ok) { ++failures; std::printf("FAIL %s\n", what); } }
}

int main() {
    chordplay::State state = {};
    // Key C (zone 0), close, major (zone 1 of 16), no strum; the keyboard's first key is F3 (53).
    opxy::player::Controls controls = {{step(0, 12), step(0, 4), step(1, 16), step(0, 2)}, 53};
    opxy::player::Plan plan;
    const int none[8] = {0, 0, 0, 0, 0, 0, 0, 0};

    // The right hand alone plays the diatonic chords: C is key 12 + 7 = C5 (72).
    check("a root is taken", chordplay::press(state, controls, 72, 90, plan));
    { const int p[] = {72, 76, 79}; expect("C major", plan, p, none, 3); }
    check("a root's release goes to stock", !chordplay::release(state, 72));
    chordplay::press(state, controls, 74, 90, plan);
    { const int p[] = {74, 77, 81}; expect("Dm in C major", plan, p, none, 3); }

    // A modifier key sounds nothing and is taken silently, and its release is taken too.
    check("a modifier is taken", chordplay::press(state, controls, 55, 90, plan) && plan.count == 0);   // G = sus2
    chordplay::press(state, controls, 72, 90, plan);
    { const int p[] = {72, 74, 79}; expect("Csus2", plan, p, none, 3); }
    check("a modifier's release is taken", chordplay::release(state, 55));
    chordplay::press(state, controls, 72, 90, plan);
    { const int p[] = {72, 76, 79}; expect("C again once the modifier is up", plan, p, none, 3); }

    // The most recent modifier wins, and falling back to one still held.
    chordplay::press(state, controls, 55, 90, plan);   // sus2
    chordplay::press(state, controls, 57, 90, plan);   // A = sus4
    chordplay::press(state, controls, 72, 90, plan);
    { const int p[] = {72, 77, 79}; expect("Csus4 wins", plan, p, none, 3); }
    chordplay::release(state, 57);
    chordplay::press(state, controls, 72, 90, plan);
    { const int p[] = {72, 74, 79}; expect("back to sus2", plan, p, none, 3); }
    chordplay::release(state, 55);

    // A shifted keyboard moves both octaves; the modifier is released by the note that pressed it.
    opxy::player::Controls shifted = controls;
    shifted.lowest_key = 65;
    chordplay::press(state, shifted, 67, 90, plan);   // the same position as G before
    chordplay::press(state, shifted, 84, 90, plan);
    { const int p[] = {84, 86, 91}; expect("Csus2 an octave up", plan, p, none, 3); }
    shifted.lowest_key = 53;
    check("released by its own note", chordplay::release(state, 67));
    chordplay::press(state, shifted, 72, 90, plan);
    { const int p[] = {72, 76, 79}; expect("nothing stuck", plan, p, none, 3); }

    // Spread and Strum.
    controls.value[1] = step(1, 4);
    chordplay::press(state, controls, 72, 90, plan);
    { const int p[] = {72, 79, 88}; expect("open", plan, p, none, 3); }
    controls.value[1] = step(0, 4);
    controls.value[3] = step(1, 2);
    chordplay::press(state, controls, 72, 90, plan);
    { const int p[] = {72, 76, 79}, d[] = {0, 4, 8}; expect("strum", plan, p, d, 3); }

    // The display lights the last root and any held modifier, and names the chord.
    opxy::player::Display shown = {};
    chordplay::press(state, controls, 53, 90, plan);   // F: a modifier
    chordplay::display(state, controls, shown);
    check("modifier dot", shown.lit & 1u);
    check("root dot", shown.lit >> 12 & 1u << 7);
    check("name", shown.text[0] == 'C' && shown.text[1] == 0);

    if (failures) return 1;
    std::puts("PASS: chord play");
    return 0;
}
