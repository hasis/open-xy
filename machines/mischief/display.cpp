#include "display.h"

namespace mischief {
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
// Each control on the faceplate: kind 0 is a knob (size = pointer radius), kind 1 a vertical slider (size = travel, y = bottom).
struct Control { opxy::i32 kind, x, y, size; };
const Control controls[6] = {
    {0, 60, 64, 21},
    {0, 150, 64, 21},
    {0, 235, 64, 12},
    {0, 300, 64, 12},
    {0, 365, 64, 12},
    {0, 430, 64, 12}
};
// Which declared parameter feeds each part of the scope (-1: none), and the shapes used when there is no control for them.
const opxy::i32 slot_cutoff = 0, slot_env = 3, slot_decay = 4;
const opxy::i32 base_octaves16 = 160, env_octaves16 = 96, slope = 9;   // cutoff range, envelope sweep, px per octave x16
const opxy::i32 filter_x = 268, filter_y = 152, wave_x = 400, wave_y = 177, led_x = 206, led_y = 129;

static inline opxy::i32 level(const opxy::draw::Input& input, opxy::i32 slot, opxy::i32 fallback) {   // 0..255
    return slot < 0 ? fallback : opxy::draw::clamp(input.slots[slot], 0, 0x7fffffff) >> 23;
}
static inline opxy::i32 shape(opxy::i32 phase, opxy::i32 wave, opxy::i32 width) {                      // -256..256
    const opxy::i32 saw = phase * 2 - 256, pulse = phase < width ? 256 : -256;
    return (saw * (255 - wave) + pulse * wave) / 255;
}
}

static inline opxy::i32 slew(opxy::i32 target, opxy::i32 previous, opxy::i32 limit) {   // no segment steeper than limit px
    return target > previous + limit ? previous + limit : target < previous - limit ? previous - limit : target;
}
// One point of a lowpass response: rolloff below the curve, a resonant bump at the corner (heights in px).
static inline opxy::i32 low_response(opxy::i32 i, opxy::i32 position, opxy::i32 reso, opxy::i32 bump_gain, opxy::i32 slope) {
    const opxy::i32 d = i * 160 / 63 - position;
    const opxy::i32 down = d > 0 ? (d * slope / 16 > 22 ? 22 : d * slope / 16) : 0;
    const opxy::i32 near = d < 0 ? -d : d;
    return down - (near < 16 ? (16 - near) * reso * bump_gain / (16 * 255) : 0);
}
static inline opxy::i32 plot_x(opxy::i32 i) { return (i * 2 - 63) * opxy::draw::unit; }
// The stock closes every path (M, L..., Z), so a curve is traced out along 32 samples and back along the same line:
// the closing segment then has no length, instead of a diagonal from the last point to the first.
static inline opxy::i32 fold(opxy::i32 j) { return j < 32 ? j : 63 - j; }
static inline opxy::i32 sample(opxy::i32 j) { return fold(j) * 63 / 31; }                 // 0..63 across the curve

// A band-pass from two corners: the highpass rolls off below `high`, the lowpass above `position`; Peak lifts both.
static inline opxy::i32 band_response(opxy::i32 i, opxy::i32 position, opxy::i32 high, opxy::i32 peak, opxy::i32 slope) {
    const opxy::i32 f = i * 160 / 63, above = f - position, below = high - f;
    const opxy::i32 down_low = above > 0 ? (above * slope / 16 > 22 ? 22 : above * slope / 16) : 0;
    const opxy::i32 down_high = below > 0 ? (below * slope / 16 > 22 ? 22 : below * slope / 16) : 0;
    const opxy::i32 near_low = above < 0 ? -above : above, near_high = below < 0 ? -below : below;
    const opxy::i32 bump_low = near_low < 16 ? (16 - near_low) * peak * 20 / (16 * 255) : 0;
    const opxy::i32 bump_high = near_high < 16 ? (16 - near_high) * peak * 14 / (16 * 255) : 0;
    return (down_low + down_high > 22 ? 22 : down_low + down_high) - (bump_low > bump_high ? bump_low : bump_high);
}
static inline void display_reset(DisplayState& state) {
    state.init = state.track = state.serial = state.filter_key = state.wave_key = state.phase = 0;
    state.flash = state.env = 0;
}

// Faceplate with a moving pointer on every control and an LED that blinks on every note. The scope follows the sound:
// the filter curve opens on each note and falls back at the Decay rate (the engine's own envelope, run here), and the
// oscillator shape scrolls (two oscillators beat when they are detuned).
static inline void display(DisplayState& state, const opxy::draw::Input& input, Frame& frame) {
    using namespace opxy::draw;
    using opxy::i32;
    using opxy::u32;
    const i32 cutoff = level(input, slot_cutoff, 128);
    const i32 amount = level(input, slot_env, 0), decay = level(input, slot_decay, 128);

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
    const i32 fall = clamp(rate * clamp(elapsed, 0, 4096) / unit, 0, unit);
    state.env -= state.env * fall / unit;

    // Band-pass built from the two filters in series: the highpass rolls off the low end, the lowpass (plus the envelope's
    // sweep) the high end, and Peak lifts both corners.
    const i32 peak = level(input, 2, 0), high = level(input, 1, 0) * 140 / 255;   // highpass corner, 0..140
    const i32 position = clamp(cutoff * base_octaves16 / 255 + state.env * amount * env_octaves16 / (unit * 255), 0, 220);
    const u32 filter_key = 1 + static_cast<u32>(position) + (static_cast<u32>(high) << 8) + (static_cast<u32>(peak) << 16);
    if (state.filter_key != filter_key) {
        for (i32 j = 0; j < static_cast<i32>(Frame::point_count); ++j) {
            const i32 i = sample(j);
            const i32 y = (i / 32 + band_response(i, position, high, peak, slope)) * unit;   // the tilt keeps a flat curve from being a zero-height line
            frame.paths[0].points[j].x = frame.paths[1].points[j].x = plot_x(i);
            frame.paths[0].points[j].y = frame.paths[1].points[j].y = y;
        }
        frame.paths[0].key = frame.paths[1].key = state.filter_key = filter_key;
    }

    // The oscillator before and after the driver: Peak is also the drive, so the bright line clips flat on top as it
    // rises, against a dim copy of the clean shape. Steep edges are drawn as short ramps.
    const i32 wave = level(input, 5, 0);
    const i32 gain = unit + peak * 3 * unit / 255;                      // 1x..4x, Q10
    const i32 shift = static_cast<i32>(state.phase >> 4);
    i32 before_raw = 0, before_driven = 0, plot_raw[32], plot_driven[32];
    for (i32 k = 0; k < 32; ++k) {
        const i32 s = shape((k * 63 / 31 * 8 + shift) & 255, wave, 128);   // -256..256
        before_raw = slew(s * 14 / 256, before_raw, 11);
        before_driven = slew(clamp(s * 14 / 256 * gain / unit, -22, 22), before_driven, 11);
        plot_raw[k] = before_raw; plot_driven[k] = before_driven;
    }
    for (i32 j = 0; j < static_cast<i32>(Frame::point_count); ++j) {
        frame.paths[2].points[j].x = frame.paths[3].points[j].x = plot_x(sample(j));
        frame.paths[2].points[j].y = -plot_raw[fold(j)] * unit;
        frame.paths[3].points[j].y = -plot_driven[fold(j)] * unit;
    }
    state.wave_key = state.wave_key % 0xfffffu + 1;                     // changes every frame
    frame.paths[2].key = frame.paths[3].key = state.wave_key;

    // Painting a node is the stock renderer's costliest call, and nothing here changes colour: paint on a fresh screen only.
    place(frame, 0, filter_x * unit, filter_y * unit, unit, 2, fresh ? stroke : keep);
    place(frame, 1, filter_x * unit, filter_y * unit, unit, 3, fresh ? stroke : keep);
    place(frame, 2, wave_x * unit, wave_y * unit, unit, 4, fresh ? stroke : keep);
    place(frame, 3, wave_x * unit, wave_y * unit, unit, 5, fresh ? stroke : keep);
    for (u32 k = 0; k < 6; ++k) {
        const Control& c = controls[k];
        if (c.kind == 0) {
            const i32 step = ((clamp(input.slots[k], 0, 0x7fffffff) >> 25) + 1) >> 1;   // 0..32
            place(frame, 4 + k, c.x * unit + c.size * arc[step][0], c.y * unit - c.size * arc[step][1], unit, 0, fresh ? fill_and_stroke : keep);
        } else {
            const i32 v = clamp(input.slots[k], 0, 0x7fffffff) >> 21;                   // 0..1023
            place(frame, 4 + k, c.x * unit, c.y * unit - c.size * v, unit, 0, fresh ? fill_and_stroke : keep);
        }
    }
    if (state.flash) place(frame, 10, led_x * unit, led_y * unit, unit, 1, fill_and_stroke);
    else hide(frame, 10);

    // Dots sit on the two corners of the band-pass and swell with Peak and on each note.
    const i32 low_at = clamp(position * 63 / 160, 0, 63), high_at = clamp(high * 63 / 160, 0, 63);
    const i32 swell = unit + state.flash / 4 + peak * unit / 510;      // at most 1.75x: node scale is limited to 2
    place(frame, 11, filter_x * unit + plot_x(low_at), (filter_y + band_response(low_at, position, high, peak, slope)) * unit, swell, 6, fresh ? fill_and_stroke : keep);
    place(frame, 12, filter_x * unit + plot_x(high_at), (filter_y + band_response(high_at, position, high, peak, slope)) * unit, swell, 6, fresh ? fill_and_stroke : keep);
}
}
