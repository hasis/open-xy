#pragma once
#include <opxy/draw.hpp>

namespace juniper {
// Matches resources.display in definition.json: paths, points, nodes, palette.
using Frame = opxy::draw::Frame<4, 64, 12, 6>;
struct DisplayState { opxy::u32 init, track, serial; opxy::i32 flash; opxy::u32 filter_key, wave_key; opxy::i32 env; opxy::u32 phase; };
}
