#include "core.h"
#include <opxy/q31.hpp>

namespace oberon {
namespace {
using opxy::i32;
using opxy::i64;
using opxy::u32;
using opxy::q31::multiply;

const i32 one = opxy::q31::maximum;
const i32 smooth_rate = 8000000;  // ~0.4% per sample: removes encoder zipper
const u32 lfo_step = 68176;       // ~0.7 Hz at 44.1 kHz
const u32 half_turn = 0x80000000u;

inline i32 clamp32(i64 value) { return value > one ? one : value < -one ? -one : static_cast<i32>(value); }
inline i32 nonnegative(i32 value) { return value < 0 ? 0 : value; }

// base * 2^(octaves), octaves in Q26 (0..63); polynomial 2^x on the fraction.
inline i64 pow2_scale(i32 base, u32 octaves) {
    const i32 fraction = static_cast<i32>((octaves & 0x3ffffffu) << 5);
    const i32 poly = multiply(fraction, 0x54083127 + multiply(0x2bf7ced9, fraction));
    const u32 shift = octaves >> 26;
    return (static_cast<i64>(base) + multiply(base, poly)) << (shift > 30 ? 30 : shift);
}

// Soft clip x - x^3/3: unity slope near 0, flat at +-1.
inline i32 saturate(i32 x) {
    return x - multiply(multiply(multiply(x, x), x), 0x2aaaaaab);
}

// PolyBLEP residual for a downward step at phase 0: +(1-u)^2 just after it, -(1-u)^2 just before,
// u being the distance to the step in samples. Divides only on a step, once per cycle, with the
// quotient scaled to fit 32 bits.
inline i32 edge(u32 phase, u32 step) {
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
// the saw jumps at half a cycle, the pulse falls at `width` and rises at the wrap.
inline i32 shape(u32 phase, u32 step, u32 width, i32 wave) {
    const i32 saw = static_cast<i32>(phase);
    const i32 pulse = phase < width ? one : -one;
    const i32 jump = edge(phase + half_turn, step);
    const i32 fall = edge(phase - width, step), rise = edge(phase, step);
    const i64 mixture = static_cast<i64>(opxy::q31::half(fall)) - opxy::q31::half(rise) - opxy::q31::half(jump);
    const i64 correction = jump + 2 * static_cast<i64>(multiply(clamp32(mixture), wave));
    return clamp32(saw + static_cast<i64>(multiply(pulse - saw, wave)) + correction);
}
}

inline void start(Voice& voice, Shared&, u32) { voice.env = 0; voice.rising = 1; }
inline void initialize(Voice& voice, Shared&, u32 owner) {
    voice.env = 0;
    voice.rising = 1;
    voice.low = voice.band = 0;
    voice.cutoff = voice.reso = 0;
    voice.lfo = owner * 0x1c71c71cu;  // spread the voices' width sweeps
}
inline void destroy(Voice&, Shared&, u32) {}

// Polyphonic analog-style voice: two band-limited oscillators (saw to pulse, a swept pulse
// width, VCO 2 tuned from a fine detune to an octave either way), a resonant 12 dB
// state-variable lowpass and an attack/decay filter envelope. The stock amplitude envelope and
// mixer follow this callback.
inline void render(Voice& v, Shared&, u32, opxy::Output output,
                   opxy::Parameters p, opxy::Pitch pitch) {
    const i32 env_amount = nonnegative(p[3]);
    const u32 attack_octaves = static_cast<u32>(multiply(one - nonnegative(p[4]), 11 << 26));
    const i32 attack = clamp32(pow2_scale(24330, attack_octaves));      // 1 ms .. 2 s time constant
    const u32 decay_octaves = static_cast<u32>(multiply(one - nonnegative(p[5]), 9 << 26));
    const i32 decay = clamp32(pow2_scale(19479, decay_octaves));        // 5 ms .. 2.5 s
    const i32 wave = nonnegative(p[6]), pwm = nonnegative(p[7]);
    // VCO 2 tuning: 2^(8 d^3) for d = knob - 0.5. step2 = step * ratio, via half the ratio.
    const i32 d = nonnegative(p[2]) - 0x40000000;
    const i32 octave = clamp32(static_cast<i64>(multiply(multiply(d, d), d)) << 3);
    const i32 ratio_half = clamp32(pow2_scale(0x20000000, static_cast<u32>((static_cast<i64>(octave) + one) >> 5)));
    for (unsigned i = 0; i < opxy::block_frames; ++i) {
        v.cutoff += multiply(nonnegative(p[0]) - v.cutoff, smooth_rate);
        v.reso += multiply(nonnegative(p[1]) - v.reso, smooth_rate);
        if (v.rising) {
            v.env += multiply(one - v.env, attack);
            if (v.env > one - 0x100000) v.rising = 0;
        } else {
            v.env -= multiply(v.env, decay);
        }

        // Pulse width sweeps +-40% of a cycle around 50%, by the PWM amount.
        v.lfo += lfo_step;
        const u32 folded = v.lfo & half_turn ? ~(v.lfo << 1) : v.lfo << 1;
        const i32 triangle = clamp32((static_cast<i64>(folded >> 1) - 0x40000000) * 2);
        const u32 width = half_turn + static_cast<u32>(multiply(multiply(triangle, pwm), 0x66666666));

        const u32 step = pitch[i];
        const u32 step2 = static_cast<u32>(multiply(static_cast<i32>(step >> 1), ratio_half)) << 2;
        const i32 x = shape(v.phase, step, width, wave) / 4 + shape(v.phase2, step2, width, wave) / 4;
        v.phase += step;
        v.phase2 += step2;

        // Cutoff: 20 Hz * 2^(10 * cutoff + 6 * env * amount) plus key tracking.
        const u32 octaves = static_cast<u32>(multiply(v.cutoff, 10 << 26))
                          + static_cast<u32>(multiply(multiply(v.env, env_amount), 6 << 26));
        i64 omega = pow2_scale(6119291, octaves) + 2 * static_cast<i64>(step);
        if (omega > 0x73333333) omega = 0x73333333;
        const i32 f = static_cast<i32>(omega >> 1);   // two filter steps per sample
        const i32 damping = one - multiply(v.reso, 0x7c000000);  // half the damping: 1.0 .. 0.03
        for (unsigned k = 0; k < 2; ++k) {
            v.low = clamp32(static_cast<i64>(v.low) + multiply(v.band, f));
            const i32 high = clamp32(static_cast<i64>(x) - v.low - 2 * static_cast<i64>(multiply(damping, saturate(v.band))));
            v.band = clamp32(static_cast<i64>(v.band) + multiply(high, f));
        }
        output[i] = multiply(clamp32(2 * static_cast<i64>(v.low)), 0x06000000);  // at most ~1/21 of full scale: 8 voices stay under 3/8
    }
}
}
