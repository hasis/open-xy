#include "display.h"

namespace lilith {
namespace {
// Pointer positions on a knob: sine and cosine (Q10) every 270/32 degrees from -135 to +135.
const opxy::i16 arc[33][2] = {
    {-724, -724}, {-822, -610}, {-903, -483}, {-964, -345},
    {-1004, -200}, {-1023, -50}, {-1019, 100}, {-993, 249},
    {-946, 392}, {-878, 526}, {-792, 650}, {-688, 759},
    {-569, 851}, {-438, 926}, {-297, 980}, {-150, 1013},
    {0, 1024}, {150, 1013}, {297, 980}, {438, 926},
    {569, 851}, {688, 759}, {792, 650}, {878, 526},
    {946, 392}, {993, 249}, {1019, 100}, {1023, -50},
    {1004, -200}, {964, -345}, {903, -483}, {822, -610},
    {724, -724}
};
// The stock closes every path (M, L..., Z), so a curve is traced out along 32 samples and back along the same line:
// the closing segment then has no length, instead of a diagonal from the last point to the first. lane[j] is the
// sample (0..63) that point j plots.
const opxy::u8 lane[64] = {
    0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30,
    32, 34, 36, 38, 40, 42, 44, 46, 48, 50, 52, 54, 56, 58, 60, 63,
    63, 60, 58, 56, 54, 52, 50, 48, 46, 44, 42, 40, 38, 36, 34, 32,
    30, 28, 26, 24, 22, 20, 18, 16, 14, 12, 10, 8, 6, 4, 2, 0
};
// Each parameter's knob on the faceplate: centre and pointer radius in pixels.
struct Knob { opxy::i32 x, y, radius; };
const Knob knobs[8] = {
    {140, 70, 19}, {222, 72, 12}, {288, 72, 12}, {217, 160, 13},   // cutoff, reso, eg amt, decay
    {44, 70, 12}, {44, 160, 12}, {100, 160, 12}, {406, 70, 14},    // vco2, mix, wave, drive
};
}

static inline void display_reset(DisplayState& state) {
    state.init = state.track = state.serial = state.filter_key = state.wave_key = state.phase = 0;
    state.flash = state.env = 0;
    state.heat = 0;
    state.glow = 0;
}

// Faceplate with a moving pointer on every knob and an LED that blinks on every note. The scope
// follows the sound: the filter curve opens on each note and falls back at the Decay rate (the
// engine's own envelope, run here), and the two oscillators' sum scrolls, so a detuned VCO 2 beats.
static inline void display(DisplayState& state, const opxy::draw::Input& input, Frame& frame) {
    using namespace opxy::draw;
    using opxy::i32;
    using opxy::u32;
    const i32 cutoff = clamp(input.slots[0], 0, 0x7fffffff) >> 23;   // 0..255
    const i32 reso = clamp(input.slots[1], 0, 0x7fffffff) >> 23;
    const i32 amount = clamp(input.slots[2], 0, 0x7fffffff) >> 23;
    const i32 decay = clamp(input.slots[3], 0, 0x7fffffff) >> 23;
    const i32 tune = clamp(input.slots[4], 0, 0x7fffffff) >> 21;     // 0..1023
    const i32 mix = clamp(input.slots[5], 0, 0x7fffffff) >> 23;
    const i32 wave = clamp(input.slots[6], 0, 0x7fffffff) >> 23;

    // A note start blinks the LED and fires the envelope; a fresh track or reset never fabricates one.
    const bool fresh = !state.init || state.track != input.track;
    const i32 elapsed = clamp(input.elapsed, 0, 8 * unit);
    if (fresh || input.reduced_motion) { state.flash = 0; state.env = 0; }
    else if (state.serial != input.note_serial) { state.flash = unit; state.env = unit; }
    else state.flash = clamp(state.flash - elapsed * 3, 0, unit);
    if (!input.reduced_motion) state.phase = (state.phase + static_cast<u32>(elapsed) * 3) & 4095u;
    state.init = 1;
    state.track = input.track;
    state.serial = input.note_serial;

    // The engine's envelope falls at 0.4 * 2^(9 (1 - decay)) per second: shorter as Decay drops.
    const i32 octaves = (255 - decay) * 9;                              // in 1/255 octaves
    const i32 whole = octaves / 255, part = (octaves % 255) * unit / 255;
    const i32 curve = unit + part * (672 + 352 * part / unit) / unit;   // 2^part, Q10
    const i32 rate = (410 << whole) * curve / unit;                     // Q10 per second, at most 420k
    const i32 fall = clamp(rate * clamp(elapsed, 0, 4096) / unit, 0, unit);  // 420k * 4096 fits
    state.env -= state.env * fall / unit;

    // Filter curve: cutoff in 1/16 octaves over 10 octaves, plus the envelope's sweep of up to 6 octaves.
    const i32 position = clamp(cutoff * 160 / 255 + state.env * amount * 96 / (unit * 255), 0, 220);
    const u32 filter_key = 1 + static_cast<u32>(position) + (static_cast<u32>(reso) << 8);
    if (state.filter_key != filter_key) {
        for (u32 j = 0; j < Frame::point_count; ++j) {
            const i32 i = lane[j];
            const i32 d = i * 160 / 63 - position;
            const i32 down = d > 0 ? (d * 10 / 16 > 22 ? 22 : d * 10 / 16) : 0;  // 24 dB/oct rolloff
            const i32 near = d < 0 ? -d : d;
            const i32 bump = near < 16 ? (16 - near) * reso * 20 / (16 * 255) : 0;
            frame.paths[0].points[j].x = (i * 2 - 63) * unit;
            frame.paths[0].points[j].y = (down - bump) * unit;
        }
        frame.paths[0].key = state.filter_key = filter_key;
    }

    // Oscilloscope: VCO 1 plus VCO 2 (tuned 2^(8 d^3) from VCO1, as the engine does), scrolling.
    const i32 knob = tune - 512;                                        // d, Q10
    const i32 cubed = knob * knob / unit * knob / unit * 8;             // octaves, Q10: -1024..1024
    const i32 ratio = unit + cubed * 710 / unit + cubed * cubed / unit * 246 / unit;
    const i32 first = mix <= 128 ? 255 : 255 - (mix - 128) * 2;
    const i32 second = mix >= 128 ? 255 : mix * 2;
    const i32 shift = static_cast<i32>(state.phase >> 4);               // 0..255, one wave period per cycle
    for (u32 j = 0; j < Frame::point_count; ++j) {
        const i32 i = lane[j];
        const i32 x = i * 8 + shift;
        const i32 ph1 = x & 255, ph2 = (x * ratio / unit) & 255;
        const i32 saw1 = ph1 * 2 - 256, saw2 = ph2 * 2 - 256;
        const i32 s1 = (saw1 * (255 - wave) + (ph1 < 128 ? 256 : -256) * wave) / 255;
        const i32 s2 = (saw2 * (255 - wave) + (ph2 < 128 ? 256 : -256) * wave) / 255;
        frame.paths[1].points[j].x = (i * 2 - 63) * unit;
        frame.paths[1].points[j].y = -((s1 * first + s2 * second) * 22 / 130560) * unit;
    }
    state.wave_key = state.wave_key % 0xfffffu + 1;                     // changes every frame
    frame.paths[1].key = state.wave_key;

    place(frame, 0, 385 * unit, 140 * unit, unit, 2, stroke);
    place(frame, 1, 385 * unit, 192 * unit, unit, 3, stroke);
    for (u32 k = 0; k < 8; ++k) {
        const i32 step = ((clamp(input.slots[k], 0, 0x7fffffff) >> 25) + 1) >> 1;  // 0..32
        place(frame, 2 + k, knobs[k].x * unit + knobs[k].radius * arc[step][0],
              knobs[k].y * unit - knobs[k].radius * arc[step][1], unit, 0, fill_and_stroke);
    }
    if (state.flash) place(frame, 10, 306 * unit, 121 * unit, unit, 1, fill_and_stroke);
    else hide(frame, 10);

    // The phoenix on the scope takes on neon: a note start lights it fully, it settles to a steady glow while any key is
    // held, and fades after the last release. Three steps of shade; a node is repainted only when its shade changes.
    const bool held = input.held_notes != 0 && input.held_notes <= 128;   // 0xffffffff: this host cannot tell
    const i32 hold_glow = unit * 3 / 5;
    if (fresh || input.reduced_motion) state.glow = held ? hold_glow : 0;
    else {
        if (state.flash == unit) state.glow = unit;                          // a note start this frame
        state.glow = clamp(state.glow - elapsed * 3 / 2, held ? hold_glow : 0, unit);
    }
    const u32 heat = state.glow == 0 ? 0 : state.glow > unit * 2 / 3 ? 3 : state.glow > unit / 3 ? 2 : 1;
    const Paint repaint = fresh || heat != state.heat ? stroke : keep;
    if (heat) {
        place(frame, 11, 385 * unit, 165 * unit, unit * 112 / 100, 3 + heat, repaint);   // the glow is a slightly larger outline
        if (heat > 1) place(frame, 12, 385 * unit, 165 * unit, unit, 5 + heat, repaint);
        else hide(frame, 12);
    } else {
        hide(frame, 11);
        hide(frame, 12);
    }
    state.heat = heat;
}
}
