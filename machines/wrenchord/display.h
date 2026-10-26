#pragma once
#include <opxy/draw.hpp>

namespace wrenchord {
// Matches resources.display in definition.json: paths, points, nodes, palette.
using Frame = opxy::draw::Frame<4, 64, 13, 0, 9>;
struct DisplayState {
    opxy::u32 init, track, serial;
    opxy::i32 flash;
    opxy::u32 key, phase;           // shape key; slow sweep for the Ws
    opxy::i32 x, y, vx, vy;         // the wren: position (Q10 px) and velocity (Q10 px/s)
    opxy::i32 target_x, target_y;   // where she is heading
    opxy::i32 since, interval;      // Q10 seconds since the last note; smoothed time between notes
    opxy::u32 beat, random;         // beat phase (0..4095) and a small random generator
};
}
