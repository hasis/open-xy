// Capture to sample: record a take through stock's sample recorder, punched in
// on the song position, write it to the User sample folder and assign it to a
// track. A master processor's control callback receives these actions when
// its extension declares capture_sample (docs/master-filter.md).
#pragma once
#include "types.hpp"

namespace opxy { namespace capture {
// What a take records: the input stock's input page selects (internal or
// headset mic, line in or USB), or the master mix.
enum Source { input = 0, master = 1 };
// One session at a time, shared with the Linear timeline's bounce.
enum Status { idle = 0, armed = 1, recording = 2, writing = 3, done = 4, cancelled = 5, failed = 6, assigning = 7 };
enum Failure {
    none = 0,
    transport = 1,    // the recorder or the song position failed (stopped, jumped, timed out)
    short_take = 2,   // fewer frames arrived than the take needs
    write = 3,        // the sample file could not be written
    verify = 4,       // the written file is not the take
    destination = 5,  // assignment failed after writing; the file stays in User
    late = 6,         // the recorder was not rolling when the song position reached the start
    not_sampler = 7,  // Song mode: the track does not play stock's sampler
    overlap = 8,      // Linear: a clip already covers the take on that track
    locked = 9,       // Linear: the track's instrument is locked
    pool_full = 10,   // Linear: the track has 16 source patterns
    busy = 11,        // a session, a bounce, sampling or note recording is running
    invalid = 12,     // the take's source, track, length or start is out of range
};

const u32 bar = 384;                // 96ths of a quarter note in a 4/4 bar
const u32 minimum_lead = 24;        // begin's start lies at least this far ahead...
const u32 maximum_lead = bar + 96;  // ...and at most a bar and a beat
const u32 lead = 96;                // the recorder starts this far ahead of the take
const u32 frame_limit = 877904;     // stock's 882000-frame recorder less its margin

struct Take {
    u32 source;  // Source
    u32 track;   // destination instrument track, 0-7
    u32 start;   // song position (96ths, as Control::transport gives it) of the take's first frame
    u32 length;  // 96ths
    i32 offset;  // frames added to the punch-in: latency calibration, -2205..2205
};
// flags, remote and error are diagnostics for a device test: the session's
// progress bits, the recorder side's last word, and its last error code.
struct Report { u32 status, failure, flags, remote, error; };

// begin returns 0 when the take is armed, else a Failure; end stops a take
// early keeping its first `length` 96ths (0 cancels). The SDK refuses both
// without the capture_sample action.
struct Actions {
    u32 (*begin)(const Take& take);
    void (*end)(u32 length);
};

// Frames in `length` 96ths at bpm_x10 tenths of BPM: 44100 * 60 * 10 / 96 per
// 96th = 275625 / bpm_x10. 0 when the tempo is invalid or the product overflows.
inline u32 frames(u32 length, u32 bpm_x10) {
    if (bpm_x10 < 200 || bpm_x10 > 3000 || length > 0xffffffffu / 275625u) return 0;
    return length * 275625u / bpm_x10;
}
// The longest take at bpm_x10: the recorder's frames less its lead and half
// a beat of polling slack. 0 when the tempo is invalid.
inline u32 longest(u32 bpm_x10) {
    const u32 ahead = frames(lead + lead / 2, bpm_x10);
    return ahead ? frame_limit - ahead : 0;
}
}}
