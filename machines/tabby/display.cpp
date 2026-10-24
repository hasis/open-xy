#include "display.h"

namespace tabby {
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
    {0, 120, 66, 19},
    {0, 200, 66, 12},
    {0, 280, 66, 12},
    {0, 360, 66, 12},
    {0, 40, 66, 12},
    {0, 440, 66, 12}
};
// Divisions are slow on the Blackfin, so the per-point ones are tables: column[i] = i * 160 / 63, and lane[j] is the
// sample (0..63) a point of a curve traced out along 32 points and back along the same line plots.
const opxy::i16 column[64] = {
    0, 2, 5, 7, 10, 12, 15, 17, 20, 22, 25, 27, 30, 33, 35, 38,
    40, 43, 45, 48, 50, 53, 55, 58, 60, 63, 66, 68, 71, 73, 76, 78,
    81, 83, 86, 88, 91, 93, 96, 99, 101, 104, 106, 109, 111, 114, 116, 119,
    121, 124, 126, 129, 132, 134, 137, 139, 142, 144, 147, 149, 152, 154, 157, 160
};
const opxy::u8 lane[64] = {
    0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30,
    32, 34, 36, 38, 40, 42, 44, 46, 48, 50, 52, 54, 56, 58, 60, 63,
    63, 60, 58, 56, 54, 52, 50, 48, 46, 44, 42, 40, 38, 36, 34, 32,
    30, 28, 26, 24, 22, 20, 18, 16, 14, 12, 10, 8, 6, 4, 2, 0
};
// Which declared parameter feeds each part of the scope (-1: none), and the shapes used when there is no control for them.
const opxy::i32 slot_cutoff = 0, slot_env = 2, slot_decay = 3;
const opxy::i32 base_octaves16 = 144, env_octaves16 = 80, slope = 12;   // cutoff range, envelope sweep, px per octave x16
const opxy::i32 filter_x = 250, filter_y = 156, wave_x = 400, wave_y = 176, led_x = 172, led_y = 127;

static inline opxy::i32 level(const opxy::draw::Input& input, opxy::i32 slot, opxy::i32 fallback) {   // 0..255
    return slot < 0 ? fallback : opxy::draw::clamp(input.slots[slot], 0, 0x7fffffff) >> 23;
}
static inline opxy::i32 shape(opxy::i32 phase, opxy::i32 wave, opxy::i32 width) {                      // -256..256
    const opxy::i32 saw = phase * 2 - 256, pulse = phase < width ? 256 : -256;
    return (saw * (256 - wave) + pulse * wave) / 256;
}
}

static inline opxy::i32 slew(opxy::i32 target, opxy::i32 previous, opxy::i32 limit) {   // no segment steeper than limit px
    return target > previous + limit ? previous + limit : target < previous - limit ? previous - limit : target;
}
// One point of a lowpass response: rolloff below the curve, a resonant bump at the corner (heights in px).
// column[i] is i * 160 / 63; bump is the resonance height at the corner in px (reso * 24 / 255).
static inline opxy::i32 low_response(opxy::i32 i, opxy::i32 position, opxy::i32 bump, opxy::i32 slope) {
    const opxy::i32 d = column[i] - position;
    const opxy::i32 down = d > 0 ? (d * slope / 16 > 22 ? 22 : d * slope / 16) : 0;
    const opxy::i32 near = d < 0 ? -d : d;
    return down - (near < 16 ? (16 - near) * bump / 16 : 0);
}
static inline opxy::i32 plot_x(opxy::i32 i) { return (i * 2 - 63) * opxy::draw::unit; }
// The stock closes every path (M, L..., Z), so a curve is traced out along 32 samples and back along the same line:
// the closing segment then has no length, instead of a diagonal from the last point to the first.
static inline opxy::i32 fold(opxy::i32 j) { return j < 32 ? j : 63 - j; }
static inline opxy::i32 sample(opxy::i32 j) { return lane[j]; }                           // 0..63 across the curve

static inline void display_reset(DisplayState& state) {
    state.init = state.track = state.serial = state.filter_key = state.wave_key = state.phase = 0;
    state.flash = state.env = 0;
    state.last_accent = 0;
}

// Faceplate with a moving pointer on every control and an LED that blinks on every note. The scope follows the sound:
// the filter curve opens on each note and falls back at the Decay rate (the engine's own envelope, run here), and the
// oscillator shape scrolls (two oscillators beat when they are detuned).
static inline void display(DisplayState& state, const opxy::draw::Input& input, Frame& frame) {
    using namespace opxy::draw;
    using opxy::i32;
    using opxy::u32;
    const i32 cutoff = level(input, slot_cutoff, 128), reso = level(input, 1, 64);
    const i32 bump = reso * 24 / 255;                                   // resonance height at the corner, px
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

    // Filter curve of the 18 dB ladder: cutoff plus the envelope's sweep, which Accent pushes harder, as in the engine.
    const i32 accent = level(input, 5, 0);
    const i32 pushed = amount + accent / 2 > 255 ? 255 : amount + accent / 2;
    const i32 position = clamp(cutoff * base_octaves16 / 255 + state.env * pushed * env_octaves16 / (unit * 255), 0, 220);
    const bool accented = state.flash && accent > 100;
    const u32 filter_key = 1 + static_cast<u32>(position) + (static_cast<u32>(reso) << 8);
    if (state.filter_key != filter_key) {
        for (i32 j = 0; j < static_cast<i32>(Frame::point_count); ++j) {
            const i32 i = sample(j);
            const i32 y = (i / 32 + low_response(i, position, bump, slope)) * unit;   // the tilt keeps a flat curve from being a zero-height line
            frame.paths[0].points[j].x = frame.paths[1].points[j].x = plot_x(i);
            frame.paths[0].points[j].y = frame.paths[1].points[j].y = y;
        }
        frame.paths[0].key = frame.paths[1].key = state.filter_key = filter_key;
    }

    // The saw or square as the ladder filters it: the cutoff rounds the edges, resonance rings after them, Accent lifts the
    // shape; steep edges are drawn as short ramps. Glow and core share the points.
    const i32 wave = level(input, 4, 0);
    const i32 shift = static_cast<i32>(state.phase >> 4);               // 0..255, one wave period per cycle
    const i32 pole = clamp(40 + position * 4, 40, 1024);                // one-pole coefficient, Q10
    const i32 feedback = reso * 3072 / 255;                             // Q10, up to 3
    const i32 makeup = 1024 + (1024 - pole) * 2;                        // a closed filter would otherwise flatten the shape
    i32 y1 = 0, y2 = 0, y3 = 0, previous = 0, plot[32];
    for (i32 j = 0; j < 2 * static_cast<i32>(Frame::point_count); ++j) {   // the first pass only warms the filter up
        const i32 raw = shape((j * 8 + shift) & 255, wave, 128);
        const i32 in = clamp(raw - y3 * feedback / unit, -768, 768);
        y1 += (in - y1) * pole / unit;
        y2 += (y1 - y2) * pole / unit;
        y3 += (y2 - y3) * pole / unit;
        if (j >= static_cast<i32>(Frame::point_count) && !(j & 1)) {   // every other step is drawn
            const i32 k = (j - static_cast<i32>(Frame::point_count)) / 2;
            previous = slew(clamp(y3 * makeup / unit * (256 + accent) / 256 * 22 / 256, -40, 40), previous, 12);
            plot[k] = previous;
        }
    }
    for (i32 j = 0; j < static_cast<i32>(Frame::point_count); ++j) {
        frame.paths[2].points[j].x = frame.paths[3].points[j].x = plot_x(sample(j));
        frame.paths[2].points[j].y = frame.paths[3].points[j].y = (sample(j) / 32 - plot[fold(j)]) * unit;
    }
    state.wave_key = state.wave_key % 0xfffffu + 1;                     // changes every frame
    frame.paths[2].key = frame.paths[3].key = state.wave_key;

    // Painting a node is the stock renderer's costliest call, so paint only what changed: everything on a fresh screen, the
    // accent colours when a note flips the accent.
    const bool restyle = fresh || (accented ? 1u : 0u) != state.last_accent;
    state.last_accent = accented ? 1u : 0u;
    place(frame, 0, filter_x * unit, filter_y * unit, unit, accented ? 6 : 2, restyle ? stroke : keep);
    place(frame, 1, filter_x * unit, filter_y * unit, unit, accented ? 7 : 3, restyle ? stroke : keep);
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

    // A dot rides the filter curve at the cutoff and swells on each note.
    const i32 at = clamp(position * 63 / 160, 0, 63);
    place(frame, 11, filter_x * unit + plot_x(at), (filter_y + low_response(at, position, bump, slope)) * unit,
          unit + state.flash / 2 + reso * unit / 510, accented ? 1 : 0, restyle ? fill_and_stroke : keep);
}
}
