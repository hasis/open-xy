#pragma once
#include <opxy/draw.hpp>

namespace lilith {
// Matches resources.display in definition.json: paths, points, nodes, palette.
using Frame = opxy::draw::Frame<2, 64, 13, 0, 9>;
struct DisplayState { opxy::u32 init, track, serial; opxy::i32 flash; opxy::u32 filter_key, wave_key; opxy::i32 env; opxy::u32 phase; opxy::u32 heat; opxy::i32 glow; };
}
