#include "core.h"
#include <opxy/q31.hpp>

namespace lilith {
namespace {
using opxy::i32;
using opxy::i64;
using opxy::u32;
using opxy::q31::multiply;

const i32 one = opxy::q31::maximum;
const i32 fade = 24000000;  // gain step per sample
const unsigned control_period = 8;            // samples per control update
const i32 smooth_rate = 63000000;             // ~3% per control update (0.4% per sample): removes encoder zipper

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

// PolyBLEP residual at the phase wrap (a downward step of the saw): +(1-u)^2 just after it,
// -(1-u)^2 just before it, u being the distance to the edge in samples. Divides only on an
// edge, once per cycle, with the quotient scaled to fit 32 bits.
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

// True when the phase is within one sample of a step: the wrap (phase 0) or half a cycle. One add, mask and compare
// cover both; a false positive only costs the exact test below, never a missed step.
static inline bool near_step(u32 phase, u32 step) { return ((phase + step - 1u) & 0x7fffffffu) < 2u * step - 1u; }

// Saw (wave 0) to square (wave 1), band-limited at its steps. Both fall at half a cycle (the saw
// jumps there, from its peak to its trough); the square also rises at the wrap. Away from a step, which is
// nearly always, only the naive wave is computed.
static inline i32 shape(u32 phase, u32 step, i32 wave) {
    const i32 saw = static_cast<i32>(phase);
    const i32 pulse = phase & 0x80000000u ? -one : one;
    const i32 naive = multiply(saw, one - wave) + multiply(pulse, wave);
    if (!near_step(phase, step)) return naive;
    const i32 jump = edge(phase + 0x80000000u, step), rise = edge(phase, step);
    if (!(jump | rise)) return naive;
    return sat_add(sat_add(naive, jump), -multiply(rise, wave));
}

// Soft clip x - x^3/3: unity slope near 0, flat at +-1 (output at most 2/3).
static inline i32 saturate(i32 x) {
    return x - multiply(multiply(multiply(x, x), x), 0x2aaaaaab);
}
}

static inline void start(Voice& voice, Shared& shared, u32 owner) { voice.env = one; shared.newest = owner; }
static inline void initialize(Voice& voice, Shared&, u32) {
    voice.env = 0;
    voice.cutoff = voice.reso = voice.gain = 0;
}
static inline void destroy(Voice&, Shared&, u32) {}

// Two-oscillator bass synth: saw/square VCO 1 and a tunable VCO 2 (with hard sync), four-pole ladder
// lowpass with resonance and a built-in decay envelope on the cutoff.
// Pitch is never limited; stock amplitude envelope and mixer follow this callback.
// Oscillator steps are band-limited with polyBLEP.
static inline void render(Voice& v, Shared& shared, u32 owner, opxy::Output output,
                   opxy::Parameters p, opxy::Pitch pitch) {
    // Mono: a voice that has faded out behind the newest note has nothing left to play.
    if (shared.newest != owner && v.gain == 0) {
        for (unsigned i = 0; i < opxy::block_frames; ++i) output[i] = 0;
        return;
    }
    const i32 env_amount = nonnegative(p[2]);
    const u32 decay_octaves = static_cast<u32>(multiply(one - nonnegative(p[3]), 9 << 26));
    const i32 mix = nonnegative(p[5]), wave = nonnegative(p[6]);
    const bool sync = p[7] > 0x40000000;   // VCO 2 restarts with every cycle of VCO 1
    // VCO 2 tuning: 2^(8 d^3) for d = knob - 0.5, so the centre is unison, near it is a fine
    // detune and the ends are an octave down/up. step2 = step * ratio, via half the ratio.
    const i32 d = nonnegative(p[4]) - 0x40000000;
    const i32 cube = multiply(multiply(d, d), d);
    const i32 octave = clamp32(static_cast<i64>(cube) * 8);
    const i32 ratio_half = clamp32(pow2_scale(0x20000000, static_cast<u32>((static_cast<i64>(octave) + one) >> 5)));
    const i32 level1 = mix <= 0x40000000 ? one : one - 2 * (mix - 0x40000000);
    const i32 level2 = mix >= 0x40000000 ? one : 2 * mix;
    const i32 decay = clamp32(pow2_scale(19479, decay_octaves) << 3);       // per 8 samples
    const u32 sync_mask = sync ? 0xffffffffu : 0u;
    for (unsigned base = 0; base < opxy::block_frames; base += control_period) {
        // Everything that moves slowly is computed once per 8 samples: eight voices share one CPU.
        v.cutoff += multiply(nonnegative(p[0]) - v.cutoff, smooth_rate);
        v.reso += multiply(nonnegative(p[1]) - v.reso, smooth_rate);
        v.env -= multiply(v.env, decay);
        // Cutoff: 20 Hz * 2^(10 * cutoff + 6 * env * amount) plus key tracking (about 60% of the note's pitch).
        const u32 octaves = static_cast<u32>(multiply(v.cutoff, 10 << 26))
                          + static_cast<u32>(multiply(multiply(v.env, env_amount), 6 << 26));
        i64 omega = pow2_scale(6119291, octaves) + 2 * static_cast<i64>(pitch[base]);
        if (omega > one) omega = one;
        const i32 g = clamp32(omega - multiply(static_cast<i32>(omega), static_cast<i32>(omega / 2)));
        const i32 keep = one - g;                                  // a pole is keep * stage + g * input
        // Resonance up to 4x feedback, eased at high cutoff where the unit delay would destabilise it.
        const i32 reso_gain = multiply(v.reso, one - g / 2);
        // Mono: only the newest note sounds; older voices fade out in about 2 ms (a ramp of `fade` a sample).
        const i32 target = shared.newest == owner ? one : 0;
        const i32 span = target - v.gain, reach = fade * static_cast<i32>(control_period);
        const i32 travel = span > reach ? reach : span < -reach ? -reach : span;
        i32 level = multiply(0x60000000, v.gain);                  // |in| <= 2/3: 0.5 before the +3 dB below
        const i32 level_step = multiply(0x60000000, travel) >> 3;
        v.gain += travel;
        for (unsigned i = base; i < base + control_period; ++i) {
            level += level_step;
            const u32 step = pitch[i];
            const u32 step2 = static_cast<u32>(multiply(static_cast<i32>(step >> 1), ratio_half)) << 2;
            const i32 osc1 = shape(v.phase, step, wave), osc2 = shape(v.phase2, step2, wave);
            const u32 before = v.phase;
            v.phase += step;
            const u32 wrapped = v.phase < before ? sync_mask : 0u;
            v.phase2 = (v.phase2 + step2) & ~wrapped;              // hard sync
            // A fixed 2.5x into the soft clip keeps the level the old Drive settings gave, without a Drive stage.
            // m is twice the mix; 1.25 m reaches full scale at 0.8, so clamp there.
            const i32 m = (multiply(osc1, level1) >> 1) + (multiply(osc2, level2) >> 1);
            const i32 x = saturate(m > 0x66666666 ? one : m < -0x66666666 ? -one : m + (m >> 2));

            // x - feedback in halves, so the clamp needs no wider arithmetic: |x/2| <= 1/3, |feedback/2| <= 1/2.
            const i32 fed = multiply(v.stage[3], reso_gain);
            const i32 half_back = fed > 0x1fffffff ? 0x3fffffff : fed < -0x1fffffff ? -0x3fffffff : fed * 2;
            i32 t = (x >> 1) - half_back;
            t = t > 0x3fffffff ? 0x3fffffff : t < -0x3fffffff ? -0x3fffffff : t;
            // Each pole stays within 2/3 (a mix of values that are), so none of this can overflow.
            v.stage[0] = multiply(v.stage[0], keep) + multiply(saturate(t + t), g);
            v.stage[1] = multiply(v.stage[1], keep) + multiply(saturate(v.stage[0]), g);
            v.stage[2] = multiply(v.stage[2], keep) + multiply(saturate(v.stage[1]), g);
            v.stage[3] = multiply(v.stage[3], keep) + multiply(saturate(v.stage[2]), g);
            const i32 o = multiply(saturate(v.stage[3]), level);
            output[i] = o + multiply(o, 0x34cccccd);   // +3 dB (x1.4125): a mono voice peaks at 0.71 at most, well inside full scale
        }
    }
}
}
