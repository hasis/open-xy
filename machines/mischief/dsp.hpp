#pragma once
#include <opxy/q31.hpp>

// Fixed-point building blocks shared by the analog-style synths. 32-bit arithmetic only in the per-sample path
// (the Blackfin has no 64-bit multiply, and 64-bit adds cost several instructions each); slow work runs once per
// control_period samples. Signed values are never left-shifted.
namespace opxy_dsp {
using opxy::i32;
using opxy::i64;
using opxy::u32;
using opxy::q31::multiply;

const i32 one = opxy::q31::maximum;
const unsigned control_period = 8;
const u32 half_turn = 0x80000000u;

static inline i32 clamp32(i64 value) { return value > one ? one : value < -one ? -one : static_cast<i32>(value); }
static inline i32 nonnegative(i32 value) { return value < 0 ? 0 : value; }

// a + b saturating at +-one, in 32-bit arithmetic.
static inline i32 sat_add(i32 a, i32 b) {
    const i32 r = static_cast<i32>(static_cast<u32>(a) + static_cast<u32>(b));
    if (((a ^ r) & (b ^ r)) < 0) return a < 0 ? -one : one;
    return r < -one ? -one : r;   // keep the range symmetric so that negating a result is always defined
}

// base * 2^(octaves), octaves in Q26 (0..63); polynomial 2^x on the fraction.
static inline i64 pow2_scale(i32 base, u32 octaves) {
    const i32 fraction = static_cast<i32>((octaves & 0x3ffffffu) << 5);
    const i32 poly = multiply(fraction, 0x54083127 + multiply(0x2bf7ced9, fraction));
    const u32 shift = octaves >> 26;
    return (static_cast<i64>(base) + multiply(base, poly)) << (shift > 30 ? 30 : shift);
}

// Soft clip x - x^3/3: unity slope near 0, flat at +-1 (output at most 2/3).
static inline i32 saturate(i32 x) {
    return x - multiply(multiply(multiply(x, x), x), 0x2aaaaaab);
}

// Envelope coefficients per control period. Decay: 5 ms (knob 0) to 2.5 s (knob 1). Attack: 1 ms (0) to 2 s (1).
static inline i32 decay_rate(i32 knob) {
    return clamp32(pow2_scale(19479, static_cast<u32>(multiply(one - nonnegative(knob), 9 << 26))) << 3);
}
static inline i32 attack_rate(i32 knob) {
    return clamp32(pow2_scale(24330, static_cast<u32>(multiply(one - nonnegative(knob), 11 << 26))) << 3);
}

// Cutoff in octaves above 20 Hz (Q26) plus about 60% key tracking, as a half-step coefficient for a two-step
// state-variable filter (stable below 0.45) ...
static inline i32 svf_f(u32 octaves, u32 step) {
    i64 omega = pow2_scale(6119291, octaves) + 2 * static_cast<i64>(step);
    if (omega > 0x73333333) omega = 0x73333333;
    return static_cast<i32>(omega >> 1);
}
// ... and as the one-pole coefficient of a ladder filter, omega - omega^2 / 2 (at most 0.5).
static inline i32 ladder_g(u32 octaves, u32 step) {
    i64 omega = pow2_scale(6119291, octaves) + 2 * static_cast<i64>(step);
    if (omega > one) omega = one;
    return clamp32(omega - multiply(static_cast<i32>(omega), static_cast<i32>(omega / 2)));
}

// PolyBLEP residual for a downward step at phase 0: +(1-u)^2 just after it, -(1-u)^2 just before, u being the
// distance to the step in samples. Divides only on a step, once per cycle, with the quotient scaled to 32 bits.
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

// Saw (wave 0) to pulse (wave 1), the pulse falling at `width`, band-limited at every step. The saw jumps at half a
// cycle; the pulse falls at `width` and rises at the wrap. The two waves are weighted separately: their difference
// does not fit in 32 bits.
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

// Triangle LFO in -one..one from a free-running phase.
static inline i32 triangle(u32 phase) {
    const u32 folded = phase & half_turn ? ~(phase << 1) : phase << 1;
    return clamp32((static_cast<i64>(folded >> 1) - 0x40000000) * 2);
}

// Pitch after scale mode: step * ratio, given opxy_scale::snap's half ratio.
static inline u32 retuned(u32 step, u32 half_ratio) {
    return static_cast<u32>(multiply(static_cast<i32>(step >> 1), static_cast<i32>(half_ratio))) << 2;
}
}
