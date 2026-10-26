#include "core.h"
#include <opxy/q31.hpp>

namespace wrenchord {
namespace {
using opxy::i32;
using opxy::i64;
using opxy::u32;
using opxy::q31::multiply;

const i32 one = opxy::q31::maximum;
const unsigned control_period = 8;            // samples per control update
const i32 smooth_rate = 63000000;             // ~3% per control update: removes encoder zipper
const u32 lfo_step = 36000;                   // per sample, ~0.37 Hz
const u32 half_turn = 0x80000000u;
const i32 bloom_decay = 1560000;              // per control update: the cutoff bloom falls in about 250 ms

static inline i32 clamp32(i64 value) { return value > one ? one : value < -one ? -one : static_cast<i32>(value); }
static inline i32 nonnegative(i32 value) { return value < 0 ? 0 : value; }

// base * 2^(octaves), octaves in Q26 (0..63); polynomial 2^x on the fraction.
static inline i64 pow2_scale(i32 base, u32 octaves) {
    const i32 fraction = static_cast<i32>((octaves & 0x3ffffffu) << 5);
    const i32 poly = multiply(fraction, 0x54083127 + multiply(0x2bf7ced9, fraction));
    const u32 shift = octaves >> 26;
    return (static_cast<i64>(base) + multiply(base, poly)) << (shift > 30 ? 30 : shift);
}

// a + b saturating at +-(2^31 - 2), in 32 bits: halve the operands so the sum cannot overflow, clamp, and double.
static inline i32 sat_add(i32 a, i32 b) {
    const i32 half_sum = (a >> 1) + (b >> 1);
    return half_sum > 0x3fffffff ? 0x7ffffffe : half_sum < -0x3fffffff ? -0x7ffffffe : half_sum + half_sum;
}

// PolyBLEP residual at a downward step: +(1-u)^2 just after it, -(1-u)^2 just before it, u being the distance
// to the step in samples. Divides only on a step, once per cycle, with the quotient scaled to fit 32 bits.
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

// True when the phase is within one sample of `edge_at`: one add, mask-free compare. A false positive only costs
// the exact test, never a missed step.
static inline bool near(u32 phase, u32 step) { return phase + step - 1u < 2u * step - 1u; }

// Saw, band-limited at its step (the jump from peak to trough at half a cycle).
static inline i32 saw(u32 phase, u32 step) {
    const i32 naive = static_cast<i32>(phase);
    const u32 shifted = phase + half_turn;
    return near(shifted, step) ? sat_add(naive, edge(shifted, step)) : naive;
}

// Pulse falling at `width` and rising at the wrap, band-limited at both.
static inline i32 pulse(u32 phase, u32 step, u32 width) {
    const i32 naive = phase < width ? one : -one;
    const u32 fall_at = phase - width;
    i32 steps = 0;
    if (near(fall_at, step)) steps = edge(fall_at, step);
    if (near(phase, step)) steps = sat_add(steps, -edge(phase, step));
    return steps ? sat_add(naive, steps) : naive;
}

// Triangle in -0.5..0.5 from a phase.
static inline i32 triangle(u32 phase) {
    const u32 folded = phase & half_turn ? ~(phase << 1) : phase << 1;
    return static_cast<i32>(folded >> 1) - 0x40000000;
}

// Soft clip x - x^3/3: unity slope near 0, flat at +-1.
static inline i32 saturate(i32 x) {
    return x - multiply(multiply(multiply(x, x), x), 0x2aaaaaab);
}
}

static inline void start(Voice& voice, Shared&, u32 owner) {
    voice.env = one;
    voice.phase = 0;
    voice.phase2 = owner * 0x9e3779b9u;   // a different starting phase for each voice: the pair never lines up the same way twice
    voice.sub = 0;
}
static inline void initialize(Voice& voice, Shared&, u32 owner) {
    voice.env = 0;
    voice.phase = voice.phase2 = voice.sub = 0;
    voice.pole[0] = voice.pole[1] = 0;
    voice.cutoff = 0;
    voice.lfo = owner * 0x1c71c71cu;      // spread the voices' sweeps
}
static inline void destroy(Voice&, Shared&, u32) {}

// A warm analog-style voice: a band-limited saw against a slightly detuned band-limited pulse, a triangle one octave
// down, a soft-clip Drive stage and a two-pole low-pass whose cutoff follows Tone, the key, a slow bloom after each
// note and the Motion sweep. Motion also moves the pulse width, so the sound is never static.
// The stock amplitude envelope and mixer follow this callback. Everything slow is computed once per 8 samples.
static inline void render(Voice& v, Shared&, u32, opxy::Output output,
                   opxy::Parameters p, opxy::Pitch pitch) {
    static_assert(opxy::block_frames % control_period == 0, "control period must divide the block");
    const i32 level = nonnegative(p[2]);
    const i32 detune = multiply(nonnegative(p[4]), 31000000);       // up to ~25 cents, as a fraction of the step
    const i32 sub = nonnegative(p[5]);
    const i32 motion = nonnegative(p[6]);
    const i32 drive = nonnegative(p[7]);
    for (unsigned base = 0; base < opxy::block_frames; base += control_period) {
        v.cutoff += multiply(nonnegative(p[0]) - v.cutoff, smooth_rate);
        v.env -= multiply(v.env, bloom_decay);
        v.lfo += lfo_step * control_period;
        const i32 sweep = 2 * triangle(v.lfo);                       // -1..1, in 31 bits
        const i32 swing = multiply(sweep, motion);

        // Pulse width: Width sets the duty from 25% to 75%; Motion swings it by up to 12.5% either way.
        const u32 width = 0x40000000u + static_cast<u32>(nonnegative(p[1])) + static_cast<u32>(multiply(swing, 0x10000000));

        // Cutoff: 40 Hz * 2^(10 * Tone + 1.5 * bloom + a swing of up to an octave) plus key tracking (~60% of pitch).
        const u32 octaves = (2u << 26) + static_cast<u32>(multiply(v.cutoff, 10 << 26))
                          + static_cast<u32>(multiply(v.env, 3 << 25)) + static_cast<u32>(multiply(swing, 1 << 26));
        i64 omega = pow2_scale(3059645, octaves) + 2 * static_cast<i64>(pitch[base]);
        if (omega > one) omega = one;
        const i32 g = clamp32(omega - multiply(static_cast<i32>(omega), static_cast<i32>(omega / 2)));
        const i32 keep = one - g;                                    // a pole is keep * stage + g * input

        for (unsigned i = base; i < base + control_period; ++i) {
            const u32 step = pitch[i];
            const u32 step2 = step + (static_cast<u32>(multiply(static_cast<i32>(step >> 1), detune)) << 1);
            // Saw and pulse at a quarter each and the sub at an eighth, then scaled to at most 0.5 so the drive stage cannot overflow.
            const i32 mixed = (saw(v.phase, step) >> 2) + (pulse(v.phase2, step2, width) >> 2) + (multiply(triangle(v.sub), sub) >> 2);
            const i32 plain = multiply(mixed, 0x55555555);
            i32 x = plain;
            if (drive) {
                const i32 driven = saturate(plain + multiply(plain, drive));
                x = plain + multiply(driven - plain, drive);
            }
            v.phase += step;
            v.phase2 += step2;
            v.sub += step >> 1;
            v.pole[0] = multiply(v.pole[0], keep) + multiply(x, g);
            v.pole[1] = multiply(v.pole[1], keep) + multiply(v.pole[0], g);
            output[i] = multiply(v.pole[1], level);   // twice the first draft: a chord peaks near Oberon's
        }
    }
}
}
