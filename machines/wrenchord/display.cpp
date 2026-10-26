#include "display.h"

namespace wrenchord {
namespace {
const opxy::i32 slider_left = 20, slider_pitch = 116, slider_length = 96, slider_y = 216;
const opxy::i32 rest_x = 240, rest_y = 120;
const opxy::i32 max_speed = 4000 * opxy::draw::unit;   // px/s: keeps every product below inside 32 bits

static inline opxy::u32 next(opxy::u32& state) { return state = state * 1664525u + 1013904223u; }
}

static inline void display_reset(DisplayState& state) {
    state.init = state.track = state.serial = state.key = state.phase = state.beat = 0;
    state.flash = 0;
    state.x = state.target_x = rest_x * opxy::draw::unit;
    state.y = state.target_y = rest_y * opxy::draw::unit;
    state.vx = state.vy = 0;
    state.since = 0;
    state.interval = opxy::draw::unit / 2;     // 120 bpm until she has heard otherwise
    state.random = 12345;
}

// An outrun sunset: a neon W on each side (a wide glow under a bright core, tinted by Hue) whose
// shape follows Tone, Width and Level, and a wren that flies about on a damped spring. Each note
// sends her to a new spot with a hop; she times her bobbing to the spacing of your notes (a
// sequencer's tempo included) and drifts back to the middle when they stop. Four sliders follow
// the controls.
static inline void display(DisplayState& state, const opxy::draw::Input& input, Frame& frame) {
    using namespace opxy::draw;
    using opxy::i32;
    using opxy::u32;
    const i32 tone = clamp(input.slots[0], 0, 0x7fffffff) >> 23;   // 0..255
    const i32 width = clamp(input.slots[1], 0, 0x7fffffff) >> 23;
    const i32 level = clamp(input.slots[2], 0, 0x7fffffff) >> 23;
    const u32 hue = static_cast<u32>(clamp(input.slots[3], 0, 0x7fffffff)) >> 29;  // 0..3

    // A note start flares her and sends her off; a fresh track or reset never fabricates one.
    const bool fresh = !state.init || state.track != input.track;
    const i32 elapsed = clamp(input.elapsed, 0, 64);                     // at most ~62 ms per frame
    if (fresh) display_reset(state);
    state.since = clamp(state.since + elapsed, 0, 4 * unit);
    if (input.reduced_motion) {
        state.flash = 0;
    } else if (state.serial != input.note_serial) {
        state.flash = unit;
        if (state.since < 2 * unit) state.interval = (state.interval * 3 + clamp(state.since, 123, 2 * unit)) / 4;
        state.since = 0;
        const u32 r = next(state.random);
        state.target_x = (80 + static_cast<i32>((r >> 8) % 341)) * unit;
        state.target_y = (95 + static_cast<i32>((r >> 20) % 96)) * unit;
        state.vy -= 500 * unit;                                          // the hop
    } else {
        state.flash = clamp(state.flash - elapsed * 2, 0, unit);
    }
    if (state.since > 2 * unit) { state.target_x = rest_x * unit; state.target_y = rest_y * unit; }
    state.beat = (state.beat + static_cast<u32>(elapsed * 4096 / state.interval)) & 4095u;
    state.phase = (state.phase + static_cast<u32>(elapsed) * 3) & 4095u;
    state.init = 1;
    state.track = input.track;
    state.serial = input.note_serial;

    // Damped spring, in steps of at most ~16 ms so it stays stable: 9 rad/s, a little under critical.
    if (input.reduced_motion) {
        state.x = state.target_x; state.y = state.target_y; state.vx = state.vy = 0;
    } else {
        for (i32 left = elapsed; left > 0; left -= 16) {
            const i32 h = left < 16 ? left : 16;
            const i32 ax = (state.target_x - state.x) * 81 - state.vx * 14;   // Q10 px/s^2: at most ~90M
            const i32 ay = (state.target_y - state.y) * 81 - state.vy * 14;
            state.vx = clamp(state.vx + ax * h / unit, -max_speed, max_speed);
            state.vy = clamp(state.vy + ay * h / unit, -max_speed, max_speed);
            state.x = clamp(state.x + state.vx * h / unit, 40 * unit, 440 * unit);
            state.y = clamp(state.y + state.vy * h / unit, 80 * unit, 200 * unit);
        }
    }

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
            const i32 px = vx[seg] * 1024 + (vx[seg + 1] - vx[seg]) * f;
            const i32 py = vy[seg] * 1024 + (vy[seg + 1] - vy[seg]) * f;
            for (u32 p = 0; p < Frame::path_count; ++p) {
                frame.paths[p].points[i].x = px;
                frame.paths[p].points[i].y = py;
            }
        }
        for (u32 p = 0; p < Frame::path_count; ++p) frame.paths[p].key = key;
        state.key = key;
    }

    // Paths 0, 1 (the wide glows) are parked; paths 2, 3 are the bright cores of the left and right W. Tone moves
    // them toward each other; the sweep bobs them.
    const i32 sweep = static_cast<i32>(state.phase < 2048 ? state.phase : 4095 - state.phase) - 1024;  // +-1024
    const i32 reach = tone * 70 / 255;
    const i32 left = (70 + reach) * unit, right = (410 - reach) * unit;
    const i32 above = 62 * unit + sweep * 2, flare = 1500 + (state.flash >> 1);
    hide(frame, 0);                                                      // no glow under the Ws: the bird carries the neon
    hide(frame, 1);
    place(frame, 2, left, above, flare, 4 + hue, stroke);
    place(frame, 3, right, above, flare, 4 + ((hue + 2) & 3), stroke);
    for (u32 k = 0; k < 4; ++k) {
        const i32 v = clamp(input.slots[k], 0, 0x7fffffff) >> 21;  // 0..1023
        place(frame, 4 + k, (slider_left + slider_pitch * static_cast<i32>(k)) * unit + slider_length * v,
              slider_y * unit, unit, 8, fill_and_stroke);
    }

    // The wren, about 1.7 times the size she was: bobs once per beat, swells a little on a note.
    const i32 wing = static_cast<i32>(state.beat < 2048 ? state.beat : 4095 - state.beat) - 1024;  // +-1024
    const i32 size = 1600 + (state.flash * 120 >> 10) + wing / 64;                                  // about 15% under before; at most 1736
    const i32 bx = state.x, by = state.y + wing * 4;
    place(frame, 8, bx - 3 * size, by + 2 * size, size, 0, keep);                 // legs
    place(frame, 9, bx + 4 * size, by + 2 * size, size, 0, keep);
    place(frame, 10, bx, by, size, hue, stroke);                                  // neon glow
    place(frame, 11, bx, by, size, 4 + hue, stroke);                              // bright core
    place(frame, 12, bx + 11 * size, by - 21 * size, size, 0, keep);              // eye
    // Chord probe: the packed counters, as the value shown under each control (Tone record calls, Width note starts, Level chord type 0-7 set by the Width knob, Hue Target: 0 is this track, else its number).
    for (u32 k = 0; k < 4; ++k) {
        u32 n = (input.note_off_serial >> (8 * k)) & 0xff;
        char text[4] = {static_cast<char>('0' + n / 100), static_cast<char>('0' + n / 10 % 10), static_cast<char>('0' + n % 10), 0};
        header(frame, k, text);
    }
}
}
