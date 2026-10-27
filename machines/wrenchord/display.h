#pragma once
#include <opxy/draw.hpp>

namespace wrenchord {
// Matches resources.display in definition.json: paths, points, nodes, texts, palette.
using Frame = opxy::draw::Frame<0, 0, 108, 0, 10>;
struct DisplayState { opxy::u32 init, clock; };   // clock: animation time in Q10 seconds
}
