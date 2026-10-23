#include "display.h"

namespace wrenda {
namespace {
const opxy::i32 slider_left = 20, slider_pitch = 116, slider_length = 96, slider_y = 216;
}

inline void display_reset(DisplayState& state) {
    state.init = state.track = state.serial = state.key = state.phase = 0;
    state.bird_x = state.bird_target = 240 * opxy::draw::unit;
    state.flash = 0;
}

// An outrun sunset: a neon W on each side (a wide glow under a bright core, tinted by Hue) whose
// shape follows Tone, Width and Level and which drift toward the centre as Tone rises, and a wren
// that hops to a new spot on the branch with every note. Four sliders follow the controls.
inline void display(DisplayState& state, const opxy::draw::Input& input, Frame& frame) {
    using namespace opxy::draw;
    using opxy::i32;
    using opxy::u32;
    const i32 tone = clamp(input.parameters[0], 0, 0x7fffffff) >> 23;   // 0..255
    const i32 width = clamp(input.parameters[1], 0, 0x7fffffff) >> 23;
    const i32 level = clamp(input.parameters[2], 0, 0x7fffffff) >> 23;
    const u32 hue = static_cast<u32>(clamp(input.parameters[3], 0, 0x7fffffff)) >> 29;  // 0..3

    // A note start flares the echo; a fresh track or reset never fabricates one.
    const bool fresh = !state.init || state.track != input.track;
    const i32 elapsed = clamp(input.elapsed, 0, 8 * unit);
    if (fresh || input.reduced_motion) state.flash = 0;
    else if (state.serial != input.note_serial) {
        state.flash = unit;
        state.bird_target = (70 + static_cast<i32>((input.note_serial * 40503u >> 4) % 340)) * unit;  // a new perch
    }
    else state.flash = clamp(state.flash - elapsed * 2, 0, unit);
    if (!input.reduced_motion) state.phase = (state.phase + static_cast<u32>(elapsed) * 3) & 4095u;
    if (fresh) state.bird_x = state.bird_target = 240 * unit;
    // Glide toward the perch: about 12% of the way per 17 ms frame, at once without motion.
    const i32 ease = input.reduced_motion ? unit : clamp(elapsed * 8, 0, unit);
    state.bird_x += (state.bird_target - state.bird_x) * ease / unit;   // at most 348k * 1024: fits
    state.init = 1;
    state.track = input.track;
    state.serial = input.note_serial;

    // Each W is traced out and back along the same line, so the closing segment has no length.
    const u32 key = 1 + static_cast<u32>(tone) + (static_cast<u32>(width) << 8) + (static_cast<u32>(level) << 16);
    if (state.key != key) {
        const i32 height = 8 + level * 16 / 255;
        const i32 half = 30 + width * 20 / 255;                          // half the W's width
        const i32 peak = height - 2 * height * (255 - tone) / 255;      // middle point: high (Tone 0) to level with the valleys
        const i32 vx[5] = {-half, -half / 2, 0, half / 2, half};
        const i32 vy[5] = {-height, height, peak, height, -height};
        for (u32 i = 0; i < Frame::point_count; ++i) {
            const u32 along = i < 32 ? i : 63 - i;                       // 0..31 out, then back
            const i32 u = static_cast<i32>(along) * 4 * 1024 / 31;       // 0..4096: vertex index in Q10
            const i32 seg = u >= 4096 ? 3 : u / 1024;
            const i32 f = u - seg * 1024;                                // 0..1024 along the segment
            const i32 x = vx[seg] * 1024 + (vx[seg + 1] - vx[seg]) * f;
            const i32 y = vy[seg] * 1024 + (vy[seg + 1] - vy[seg]) * f;
            for (u32 p = 0; p < Frame::path_count; ++p) {
                frame.paths[p].points[i].x = x;
                frame.paths[p].points[i].y = y;
            }
        }
        for (u32 p = 0; p < Frame::path_count; ++p) frame.paths[p].key = key;
        state.key = key;
    }

    // Paths 0, 1: wide glows of the left and right W; paths 2, 3: their bright cores. Tone moves
    // them toward each other; the sweep bobs them.
    const i32 sweep = static_cast<i32>(state.phase < 2048 ? state.phase : 4095 - state.phase) - 1024;  // +-1024
    const i32 reach = tone * 70 / 255;
    const i32 left = (70 + reach) * unit, right = (410 - reach) * unit;
    const i32 above = 62 * unit + sweep * 2, flare = 1500 + (state.flash >> 1);
    place(frame, 0, left, above, flare, hue, stroke);
    place(frame, 1, right, above, flare, (hue + 2) & 3, stroke);
    place(frame, 2, left, above, flare, 4 + hue, stroke);
    place(frame, 3, right, above, flare, 4 + ((hue + 2) & 3), stroke);
    for (u32 k = 0; k < 4; ++k) {
        const i32 v = clamp(input.parameters[k], 0, 0x7fffffff) >> 21;  // 0..1023
        place(frame, 4 + k, (slider_left + slider_pitch * static_cast<i32>(k)) * unit + slider_length * v,
              slider_y * unit, unit, 8, fill_and_stroke);
    }
    // The wren: each note sends it gliding to a new perch with a hop; the sweep makes it bob.
    const i32 hop = (state.flash * state.flash / unit) * 14;                  // Q10 pixels, eased
    const i32 x = state.bird_x + sweep * 3;
    const i32 y = 113 * unit + sweep * 3 - hop;
    const i32 size = unit + (state.flash >> 3);
    place(frame, 8, x, y, size, 4 + hue, stroke);                              // body
    place(frame, 9, x + 11 * size, y - 21 * size, size, 0, keep);              // eye
    place(frame, 10, x - 3 * size, y + 2 * size, size, 0, keep);               // legs
    place(frame, 11, x + 4 * size, y + 2 * size, size, 0, keep);
}
}
