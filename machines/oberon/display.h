#pragma once
#include <opxy/draw.hpp>

namespace oberon {
// Matches resources.display in definition.json: paths, points, nodes, palette.
using Frame = opxy::draw::Frame<2, 64, 61, 0, 9>;
struct DisplayState { opxy::u32 init, track, serial; opxy::i32 flash; opxy::u32 filter_key, wave_key, phase; };
}
