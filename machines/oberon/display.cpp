#include "display.h"

namespace oberon {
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
// Each parameter's knob on the faceplate: centre and pointer radius in pixels.
struct Knob { opxy::i32 x, y, radius; };
const Knob knobs[8] = {
    {206, 70, 19}, {262, 72, 12}, {36, 70, 12}, {308, 72, 12},    // cutoff, reso, vco2, eg amt
    {372, 72, 12}, {430, 72, 12}, {86, 70, 12}, {136, 70, 12},    // attack, decay, vco2, slope
};
}

// The stock closes every path (M, L..., Z), so a curve is traced out along 32 samples and back along the same line:
// the closing segment then has no length, instead of a diagonal from the last point to the first.
static inline opxy::i32 fold(opxy::i32 j) { return j < 32 ? j : 63 - j; }

static inline void display_reset(DisplayState& state) {
    state.init = state.track = state.serial = state.filter_key = state.wave_key = state.phase = 0;
    state.flash = 0;
}

// Glam tints the faceplate toward neon. Faceplate with a moving pointer on every knob, a scope showing the filter response and a pulse
// whose width sweeps with the PWM knob, and an LED that blinks on every note.
static inline void display(DisplayState& state, const opxy::draw::Input& input, Frame& frame) {
    using namespace opxy::draw;
    using opxy::i32;
    using opxy::u32;
    const i32 cutoff = clamp(input.slots[0], 0, 0x7fffffff) >> 23;   // 0..255
    const i32 reso = clamp(input.slots[1], 0, 0x7fffffff) >> 23;
    const i32 glam = clamp(input.slots[2], 0, 0x7fffffff) >> 23;      // 0..255
    const i32 wave = 128;                                              // the voice mixes saw and pulse equally
    const i32 pwm = glam * 160 / 255;                                  // the engine widens the sweep to 0.625 of Glam

    // A note start blinks the LED; a fresh track or reset never fabricates one.
    const bool fresh = !state.init || state.track != input.track;
    if (fresh || input.reduced_motion) state.flash = 0;
    else if (state.serial != input.note_serial) state.flash = unit;
    else state.flash = clamp(state.flash - clamp(input.elapsed, 0, 8 * unit) * 3, 0, unit);
    if (!input.reduced_motion) state.phase = (state.phase + 3 * static_cast<u32>(clamp(input.elapsed, 0, 8 * unit))) & 4095u;
    state.init = 1;
    state.track = input.track;
    state.serial = input.note_serial;

    const u32 filter_key = 1 + static_cast<u32>(cutoff) + (static_cast<u32>(reso) << 8);
    if (state.filter_key != filter_key) {
        const i32 cutoff16 = cutoff * 160 / 255;  // cutoff position in 1/16 octaves over 10 octaves
        for (i32 j = 0; j < static_cast<i32>(Frame::point_count); ++j) {
            const i32 i = fold(j) * 63 / 31;                          // out along 32 samples and back: the stock closes the path
            const i32 d = i * 160 / 63 - cutoff16;
            const i32 down = d > 0 ? (d * 5 / 16 > 22 ? 22 : d * 5 / 16) : 0;  // 12 dB/oct rolloff
            const i32 near = d < 0 ? -d : d;
            const i32 bump = near < 16 ? (16 - near) * reso * 20 / (16 * 255) : 0;
            frame.paths[0].points[j].x = (i * 2 - 63) * unit;
            frame.paths[0].points[j].y = (down - bump + i / 32) * unit;   // the tilt keeps a flat curve from being a zero-height line
        }
        frame.paths[0].key = state.filter_key = filter_key;
    }
    // The pulse width swings +-40% of a cycle around half, as the voices' LFO does.
    const i32 triangle = static_cast<i32>(state.phase < 2048 ? state.phase : 4095 - state.phase) - 1024;  // +-1024
    const i32 threshold = 128 + triangle * pwm * 102 / (1024 * 255);
    const u32 wave_key = 1 + static_cast<u32>(wave) + (static_cast<u32>(threshold) << 8);
    if (state.wave_key != wave_key) {
        for (i32 j = 0; j < static_cast<i32>(Frame::point_count); ++j) {
            const i32 i = fold(j) * 63 / 31;
            const i32 ph = i * 4;
            const i32 saw = ph * 2 - 256;
            const i32 pulse = ph < threshold ? 256 : -256;
            const i32 mixed = saw + (pulse - saw) * wave / 255;
            frame.paths[1].points[j].x = (i * 2 - 63) * unit;
            frame.paths[1].points[j].y = -(mixed * 20 * unit) / 256;
        }
        frame.paths[1].key = state.wave_key = wave_key;
    }

    place(frame, 0, 120 * unit, 164 * unit, unit, 2, stroke);
    place(frame, 1, 355 * unit, 164 * unit, unit, 3, stroke);
    for (u32 k = 0; k < 8; ++k) {
        const i32 step = ((clamp(input.slots[k], 0, 0x7fffffff) >> 25) + 1) >> 1;  // 0..32
        place(frame, 2 + k, knobs[k].x * unit + knobs[k].radius * arc[step][0],
              knobs[k].y * unit - knobs[k].radius * arc[step][1], unit, 0, fill_and_stroke);
    }
    // Glam tints the pinstripes: blue, violet, magenta, hot pink, neon, with a bright band running down them when it is high.
    const i32 tint = glam * 5 / 256;                                   // 0..4
    for (u32 i = 0; i < 50; ++i) {
        const i32 lit = glam > 40 && ((i + (state.phase >> 7)) & 15) < 2 ? 1 : 0;
        place(frame, 11 + i, 240 * unit, (22 + 4 * static_cast<i32>(i)) * unit, unit, 4 + (tint + lit > 4 ? 4 : tint + lit), stroke);
    }
    if (state.flash) place(frame, 10, 14 * unit, 121 * unit, unit, 1, fill_and_stroke);
    else hide(frame, 10);
}
}
