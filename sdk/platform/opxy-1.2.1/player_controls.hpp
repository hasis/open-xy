// Player enum editing uses the encoder's discrete detents, without the stock
// Maestro controller's doubled bucket count or continuous acceleration.
#pragma once
#include <opxy/player.hpp>
#include <opxy/types.hpp>
namespace opxy { namespace platform {
inline i32 player_enum_turn(i32 value, u32 choices, i32 detents) {
    if (choices < 2 || choices > 255 || !detents) return value;
    const u32 positive = value < 0 ? 0u : static_cast<u32>(value);
    i32 bucket = static_cast<i32>(((positive >> 16) * choices) >> 15);
    if (bucket >= static_cast<i32>(choices)) bucket = choices - 1;
    const i32 last = static_cast<i32>(choices - 1);
    if (detents > 0) bucket = detents >= last - bucket ? last : bucket + detents;
    else bucket = detents <= -bucket ? 0 : bucket + detents;
    const u32 width = 0x7fffffffu / choices;
    return static_cast<i32>(static_cast<u32>(bucket) * width + width / 2);
}
#if OPXY_PLAYER_TIMING
// Fills controls.peers and peer_value (SDK 1.27) from the other tracks that play the same player.
// words(track) returns that track's player's control words, or null when the track plays another
// player or none.
template <class Words> inline void player_peers(u32 own_track, Words words, opxy::player::Controls& controls) {
    controls.peers = 0;
    for (u32 t = 0; t < opxy::player::peer_tracks; ++t) {
        const i32* w = t == own_track ? nullptr : words(t);
        for (u32 i = 0; i < 4; ++i) controls.peer_value[t][i] = w ? w[i] : 0;
        if (w) controls.peers |= 1u << t;
    }
}
#endif
}}
