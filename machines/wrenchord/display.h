#pragma once
#include <opxy/draw.hpp>

namespace wrenchord {
// Matches resources.display in definition.json: paths, points, nodes, texts, palette.
using Frame = opxy::draw::Frame<0, 0, 24, 2, 4>;
struct DisplayState { opxy::u32 init; };
}
