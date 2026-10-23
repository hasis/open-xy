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
// Each parameter's knob on the faceplate: centre and pointer radius in pixels.
struct Knob { opxy::i32 x, y, radius; };
const Knob knobs[8] = {
    {140, 70, 19}, {222, 72, 12}, {288, 72, 12}, {217, 160, 13},   // cutoff, reso, eg amt, decay
    {44, 70, 12}, {44, 160, 12}, {100, 160, 12}, {406, 70, 14},    // vco2, mix, wave, drive
};
}

inline void display_reset(DisplayState& state) {
    state.init = state.track = state.serial = state.filter_key = state.wave_key = 0;
    state.flash = 0;
}

// Faceplate with a moving pointer on every knob, a scope showing the filter response and
// oscillator shape, and an LED that blinks on every note.
inline void display(DisplayState& state, const opxy::draw::Input& input, Frame& frame) {
    using namespace opxy::draw;
    using opxy::i32;
    using opxy::u32;
    const i32 cutoff = clamp(input.slots[0], 0, 0x7fffffff) >> 23;   // 0..255
    const i32 reso = clamp(input.slots[1], 0, 0x7fffffff) >> 23;
    const i32 wave = clamp(input.slots[6], 0, 0x7fffffff) >> 23;

    // A note start blinks the LED; a fresh track or reset never fabricates one.
    const bool fresh = !state.init || state.track != input.track;
    if (fresh || input.reduced_motion) state.flash = 0;
    else if (state.serial != input.note_serial) state.flash = unit;
    else state.flash = clamp(state.flash - clamp(input.elapsed, 0, 8 * unit) * 3, 0, unit);
    state.init = 1;
    state.track = input.track;
    state.serial = input.note_serial;

    const u32 filter_key = 1 + static_cast<u32>(cutoff) + (static_cast<u32>(reso) << 8);
    if (state.filter_key != filter_key) {
        const i32 cutoff16 = cutoff * 160 / 255;  // cutoff position in 1/16 octaves over 10 octaves
        for (u32 i = 0; i < Frame::point_count; ++i) {
            const i32 d = static_cast<i32>(i) * 160 / 63 - cutoff16;
            const i32 down = d > 0 ? (d * 10 / 16 > 22 ? 22 : d * 10 / 16) : 0;  // 24 dB/oct rolloff
            const i32 near = d < 0 ? -d : d;
            const i32 bump = near < 16 ? (16 - near) * reso * 20 / (16 * 255) : 0;
            frame.paths[0].points[i].x = (static_cast<i32>(i) * 2 - 63) * unit;
            frame.paths[0].points[i].y = (down - bump) * unit;
        }
        frame.paths[0].key = state.filter_key = filter_key;
    }
    const u32 wave_key = 1 + static_cast<u32>(wave);
    if (state.wave_key != wave_key) {
        for (u32 i = 0; i < Frame::point_count; ++i) {
            const i32 ph = static_cast<i32>(i) * 4;
            const i32 saw = ph * 2 - 256;
            const i32 pulse = ph < 128 ? 256 : -256;
            const i32 mixed = saw + (pulse - saw) * wave / 255;
            frame.paths[1].points[i].x = (static_cast<i32>(i) * 2 - 63) * unit;
            frame.paths[1].points[i].y = -(mixed * 20 * unit) / 256;
        }
        frame.paths[1].key = state.wave_key = wave_key;
    }

    place(frame, 0, 385 * unit, 140 * unit, unit, 2, stroke);
    place(frame, 1, 385 * unit, 192 * unit, unit, 3, stroke);
    for (u32 k = 0; k < 8; ++k) {
        const i32 step = ((clamp(input.slots[k], 0, 0x7fffffff) >> 25) + 1) >> 1;  // 0..32
        place(frame, 2 + k, knobs[k].x * unit + knobs[k].radius * arc[step][0],
              knobs[k].y * unit - knobs[k].radius * arc[step][1], unit, 0, fill_and_stroke);
    }
    if (state.flash) place(frame, 10, 306 * unit, 121 * unit, unit, 1, fill_and_stroke);
    else hide(frame, 10);
}
}
