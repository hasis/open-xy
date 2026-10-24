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

// a + b saturating at +-one, in 32-bit arithmetic only (64-bit adds cost several instructions each on the device).
static inline i32 sat_add(i32 a, i32 b) {
    const i32 r = static_cast<i32>(static_cast<u32>(a) + static_cast<u32>(b));
    if (((a ^ r) & (b ^ r)) < 0) return a < 0 ? -one : one;
    return r < -one ? -one : r;   // keep the range symmetric so that negating a result is always defined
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

// Saw (wave 0) to square (wave 1), band-limited at its steps. Both fall at half a cycle (the saw
// jumps there, from its peak to its trough); the square also rises at the wrap. Away from a step, which is
// nearly always, only the naive wave is computed.
static inline i32 shape(u32 phase, u32 step, i32 wave) {
    const i32 saw = static_cast<i32>(phase);
    const i32 pulse = phase & 0x80000000u ? -one : one;
    const i32 naive = multiply(saw, one - wave) + multiply(pulse, wave);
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
        // Resonance up to 4x feedback, eased at high cutoff where the unit delay would destabilise it.
        const i32 reso_gain = multiply(v.reso, one - g / 2);
        for (unsigned i = base; i < base + control_period; ++i) {
            // Mono: only the newest note sounds; older voices fade out in about 2 ms.
            const i32 target = shared.newest == owner ? one : 0;
            v.gain += v.gain < target ? (target - v.gain < fade ? target - v.gain : fade)
                                      : -(v.gain - target < fade ? v.gain - target : fade);

            const u32 step = pitch[i];
            const u32 step2 = static_cast<u32>(multiply(static_cast<i32>(step >> 1), ratio_half)) << 2;
            const i32 osc1 = shape(v.phase, step, wave), osc2 = shape(v.phase2, step2, wave);
            const u32 before = v.phase;
            v.phase += step;
            v.phase2 = sync && v.phase < before ? 0 : v.phase2 + step2;   // hard sync
            // A fixed 2.5x into the soft clip keeps the level the old Drive settings gave, without a Drive stage.
            const i32 mixed = multiply(osc1, level1) / 4 + multiply(osc2, level2) / 4;
            const i32 x = saturate(sat_add(sat_add(mixed, mixed), mixed / 2));   // x2.5, in 32 bits

            const i32 fed = multiply(v.stage[3], reso_gain);
            const i32 feedback = fed > 0x1fffffff ? one : fed < -0x1fffffff ? -one : fed * 4;
            i32 in = saturate(sat_add(x, -feedback));
            for (unsigned s = 0; s < 4; ++s) {
                v.stage[s] += multiply(sat_add(in, -v.stage[s]), g);   // in - stage can exceed 32 bits
                in = saturate(v.stage[s]);
            }
            output[i] = multiply(multiply(in, 0x60000000), v.gain);  // |in| <= 2/3: peaks at half scale, the SDK limit
        }
    }
}
}
