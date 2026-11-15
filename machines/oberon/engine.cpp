#include "core.h"
#include <opxy/q31.hpp>

namespace oberon {
namespace {
using opxy::i32;
using opxy::i64;
using opxy::u32;
using opxy::q31::multiply;

const i32 one = opxy::q31::maximum;
const unsigned control_period = 8;            // samples per control update
const i32 smooth_rate = 63000000;             // ~3% per control update (0.4% per sample): removes encoder zipper
const u32 lfo_step = 68176;       // ~0.7 Hz at 44.1 kHz
const u32 half_turn = 0x80000000u;
// Per-voice output ceiling. Sized so a chord of four spread notes peaks near 0.7 of full scale (eight stacked can pass it,
// as with the other synths); the declared outputPeakQ31 in definition.json is this value.
const i32 voice_level = 0x19000000;

static inline i32 clamp32(i64 value) { return value > one ? one : value < -one ? -one : static_cast<i32>(value); }
static inline i32 nonnegative(i32 value) { return value < 0 ? 0 : value; }

// base * 2^(octaves), octaves in Q26 (0..63); polynomial 2^x on the fraction.
static inline i64 pow2_scale(i32 base, u32 octaves) {
    const i32 fraction = static_cast<i32>((octaves & 0x3ffffffu) << 5);
    const i32 poly = multiply(fraction, 0x54083127 + multiply(0x2bf7ced9, fraction));
    const u32 shift = octaves >> 26;
    return (static_cast<i64>(base) + multiply(base, poly)) << (shift > 30 ? 30 : shift);
}

// a + b saturating at +-one, in 32-bit arithmetic only (64-bit adds cost several instructions each on the device).
static inline i32 sat_add(i32 a, i32 b) {
    const i32 r = static_cast<i32>(static_cast<u32>(a) + static_cast<u32>(b));
    if (((a ^ r) & (b ^ r)) < 0) return a < 0 ? -one : one;
    return r < -one ? -one : r;   // keep the range symmetric so that negating a result is always defined
}

// x limited to +-limit (a MIN and a MAX on the device).
static inline i32 clamp_to(i32 x, i32 limit) { return x > limit ? limit : x < -limit ? -limit : x; }
// a + b limited to full scale, with a value that is already within it: halve both so the sum cannot overflow.
static inline i32 add_limited(i32 a, i32 b) {
    const i32 half_sum = clamp_to((a >> 1) + (b >> 1), 0x3fffffff);
    return half_sum + half_sum;
}

// Triangle LFO in -one..one from a free-running phase.
static inline i32 triangle_wave(u32 phase) {
    const u32 folded = phase & half_turn ? ~(phase << 1) : phase << 1;
    return clamp32((static_cast<i64>(folded >> 1) - 0x40000000) * 2);
}

// Soft clip x - x^3/3: unity slope near 0, flat at +-1.
static inline i32 saturate(i32 x) {
    return x - multiply(multiply(multiply(x, x), x), 0x2aaaaaab);
}

// PolyBLEP residual for a downward step at phase 0: +(1-u)^2 just after it, -(1-u)^2 just before,
// u being the distance to the step in samples. Divides only on a step, once per cycle, with the
// quotient scaled to fit 32 bits.
static inline i32 edge(u32 phase, u32 step) {
    u32 distance;
    i32 sign;
    if (phase < step) { distance = phase; sign = 1; }
    else if (0u - phase < step) { distance = 0u - phase; sign = -1; }
    else return 0;
    u32 shift = 0;
    while ((step >> shift) > 0xffffu) ++shift;
    const u32 u = ((distance >> shift) << 16) / (step >> shift);          // Q16, at most 1.0
    const u32 remaining = (65536u - u) >> 1;
    const u32 square = remaining * remaining;                              // (1-u)^2 in Q30
    return sign * (square >= 0x40000000u ? one : static_cast<i32>(square << 1));
}

// Saw (wave 0) to pulse (wave 1) with the pulse falling at `width`, band-limited at every step:
// the saw jumps at half a cycle, the pulse falls at `width` and rises at the wrap. The two waves are
// weighted separately: their difference does not fit in 32 bits.
static inline i32 shape(u32 phase, u32 step, u32 width, i32 wave) {
    const i32 saw = static_cast<i32>(phase);
    const i32 pulse = phase < width ? one : -one;
    const i32 naive = multiply(saw, one - wave) + multiply(pulse, wave);
    const i32 jump = edge(phase + half_turn, step);
    const i32 fall = edge(phase - width, step), rise = edge(phase, step);
    if (!(jump | fall | rise)) return naive;
    const i32 steps = sat_add(multiply(jump, one - wave), multiply(fall, wave));
    return sat_add(sat_add(naive, steps), -multiply(rise, wave));
}
}

static inline void start(Voice& voice, Shared&, u32) { voice.env = 0; voice.rising = 1; }
static inline void initialize(Voice& voice, Shared&, u32 owner) {
    voice.env = 0;
    voice.rising = 1;
    voice.low = voice.band = 0;
    voice.cutoff = voice.reso = 0;
    voice.lfo = owner * 0x1c71c71cu;  // spread the voices' width sweeps
    voice.lfo2 = owner * 0x2f1b6a3du; // and the detune drifts
}
static inline void destroy(Voice&, Shared&, u32) {}

// Polyphonic analog-style voice: two band-limited oscillators (saw to pulse, a swept pulse
// width, VCO 2 tuned from a fine detune to an octave either way), a resonant 12 dB
// (or, switched, 24 dB) state-variable lowpass and an attack/decay filter envelope. The stock amplitude envelope and
// mixer follow this callback. Everything that moves slowly (controls, envelope, pulse-width
// sweep, filter coefficient) is computed once per 8 samples: eight voices share one CPU.
static inline void render(Voice& v, Shared&, u32, opxy::Output output,
                   opxy::Parameters p, opxy::Pitch pitch) {
    static_assert(opxy::block_frames % control_period == 0, "control period must divide the block");
    const i32 env_amount = nonnegative(p[3]);
    const u32 attack_octaves = static_cast<u32>(multiply(one - nonnegative(p[4]), 11 << 26));
    const i32 attack = clamp32(pow2_scale(24330, attack_octaves) << 3);     // 1 ms .. 2 s, per 8 samples
    const u32 decay_octaves = static_cast<u32>(multiply(one - nonnegative(p[5]), 9 << 26));
    const i32 decay = clamp32(pow2_scale(19479, decay_octaves) << 3);       // 5 ms .. 2.5 s, per 8 samples
    // Glam stands in for the chorus and shine of a lush poly (there is no delay line to spare): VCO 2 drifts in pitch
    // by up to 8 cents, the pulse width sweeps wider, and the oscillators are pushed into a soft clip.
    const i32 glam = nonnegative(p[2]);
    const i32 wave = 0x40000000;                                   // saw and pulse together
    const i32 pwm = multiply(glam, 0x50000000);                    // Glam widens the pulse sweep
    const bool four_pole = p[7] > 0x40000000;                      // Slope: 12 dB (one stage) or 24 dB (two)
    const i32 drift = multiply(glam, 14300000);                    // 8 cents, in Q31 octaves
    // VCO 2 tuning: 2^(8 d^3) for d = knob - 0.5. step2 = step * ratio, via half the ratio.
    const i32 d = nonnegative(p[6]) - 0x40000000;
    const i32 tune = clamp32(static_cast<i64>(multiply(multiply(d, d), d)) * 8);
    for (unsigned base = 0; base < opxy::block_frames; base += control_period) {
        v.cutoff += multiply(nonnegative(p[0]) - v.cutoff, smooth_rate);
        v.reso += multiply(nonnegative(p[1]) - v.reso, smooth_rate);
        if (v.rising) {
            v.env += multiply(one - v.env, attack);
            if (v.env > one - 0x100000) v.rising = 0;
        } else {
            v.env -= multiply(v.env, decay);
        }

        v.lfo2 += 36000 * control_period;                             // ~0.37 Hz
        const i32 octave = clamp32(static_cast<i64>(tune) + multiply(triangle_wave(v.lfo2), drift));
        const i32 ratio_half = clamp32(pow2_scale(0x20000000, static_cast<u32>((static_cast<i64>(octave) + one) >> 5)));

        // Pulse width sweeps +-40% of a cycle around 50%, by the PWM amount.
        v.lfo += lfo_step * control_period;
        const u32 folded = v.lfo & half_turn ? ~(v.lfo << 1) : v.lfo << 1;
        const i32 triangle = clamp32((static_cast<i64>(folded >> 1) - 0x40000000) * 2);
        const u32 width = half_turn + static_cast<u32>(multiply(multiply(triangle, pwm), 0x66666666));

        // Cutoff: 20 Hz * 2^(10 * cutoff + 6 * env * amount) plus key tracking (~60% of pitch).
        const u32 octaves = static_cast<u32>(multiply(v.cutoff, 10 << 26))
                          + static_cast<u32>(multiply(multiply(v.env, env_amount), 6 << 26));
        i64 omega = pow2_scale(6119291, octaves) + 2 * static_cast<i64>(pitch[base]);
        if (omega > 0x73333333) omega = 0x73333333;
        const i32 f = static_cast<i32>(omega >> 1);              // two filter steps per sample
        const i32 damping = one - multiply(v.reso, 0x7c000000);  // half the damping: 1.0 .. 0.03
        const i32 makeup = multiply(one - v.cutoff, 0x30000000);  // lift <= 1.75x: stays under the output ceiling (was 0x60000000)

        for (unsigned i = base; i < base + control_period; ++i) {
            const u32 step = pitch[i];
            const u32 step2 = static_cast<u32>(multiply(static_cast<i32>(step >> 1), ratio_half)) << 2;
            const i32 plain = shape(v.phase, step, width, wave) / 4 + shape(v.phase2, step2, width, wave) / 4;   // |plain| <= 0.5
            // Glam's shine: blend toward the oscillators driven twice as hard into the soft clip. None of these sums
            // can overflow (|plain| <= 0.5 and the soft clip keeps its sign, so |driven - plain| <= 0.67), and with
            // Glam at zero the blend is the plain sound.
            i32 x = plain;
            if (glam) {
                const i32 driven = saturate(plain + multiply(plain, glam));
                x = plain + multiply(driven - plain, glam);
            }
            v.phase += step;
            v.phase2 += step2;
            // The high-pass sum is formed at a quarter of the scale, where three terms cannot overflow, and clamped once.
            for (unsigned k = 0; k < 2; ++k) {
                v.low = add_limited(v.low, multiply(v.band, f));
                const i32 damped = multiply(damping, saturate(v.band));
                const i32 high = clamp_to((x >> 2) - (v.low >> 2) - (damped >> 1), 0x1fffffff);
                v.band = add_limited(v.band, multiply(high, f) * 4);
            }
            // Makeup gain as the filter closes (x1 open .. x2.5 closed), then a soft ceiling: a hard clip here
            // is audible even on one voice. saturate() tops out at 2/3, so scale by 1.5 to reach voice_level.
            i32 filtered = v.low;
            if (four_pole) {   // a second 12 dB stage, lightly damped, behind the resonant one
                for (unsigned k = 0; k < 2; ++k) {
                    v.low2 = add_limited(v.low2, multiply(v.band2, f));
                    const i32 high2 = clamp_to((v.low >> 2) - (v.low2 >> 2) - (multiply(0x5a000000, saturate(v.band2)) >> 1), 0x1fffffff);
                    v.band2 = add_limited(v.band2, multiply(high2, f) * 4);
                }
                filtered = v.low2;
            }
            const i32 lift = multiply(filtered, makeup);
            const i32 lifted = clamp_to((filtered >> 2) + (lift >> 1), 0x1fffffff) * 4;
            output[i] = multiply(saturate(lifted), voice_level + voice_level / 2);
        }
    }
}
}
