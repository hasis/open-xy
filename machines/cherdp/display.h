#pragma once
#include <opxy/draw.hpp>
#include <opxy/player.hpp>

namespace cherdp {
// Matches resources.display in definition.json: paths, points, nodes, texts, palette.
using Frame = opxy::draw::Frame<0, 0, 216, 0, 10>;
struct DisplayState { opxy::u32 init, clock, fill; };   // clock: Spice animation time and fill: chord name pop-in time, in Q10 seconds
}
