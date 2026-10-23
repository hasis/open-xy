#pragma once
#include <opxy/draw.hpp>

namespace wrenda {
// Matches resources.display in definition.json: paths, points, nodes, palette.
using Frame = opxy::draw::Frame<4, 64, 12, 9>;
struct DisplayState { opxy::u32 init, track, serial; opxy::i32 flash; opxy::u32 key, phase; opxy::i32 bird_x, bird_target; };
}
