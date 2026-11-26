#define OPXY_PLAYER_INSTRUMENT 1
#define OPXY_PLAYER_TIMING 1   // a 1.27 build: Controls.peers
#include <cstdio>
#include <cstdlib>
#include "player_controls.hpp"
#define require(x) do { if (!(x)) { std::fprintf(stderr,"line %d\n",__LINE__); std::abort(); } } while(0)
using namespace opxy;
u32 bucket(i32 value, u32 choices) { return ((static_cast<u32>(value) >> 16) * choices) >> 15; }
int main() {
    using platform::player_enum_turn;
    // Round-trip every stored centre, in both directions, at all enum sizes.
    for (u32 choices=2; choices<256; ++choices) {
        i32 value=0;
        for(u32 at=1; at<choices; ++at) {
            value=player_enum_turn(value,choices,1); require(bucket(value,choices)==at);
        }
        require(bucket(player_enum_turn(value,choices,1),choices)==choices-1);
        for(u32 at=choices-1; at>0; --at) {
            value=player_enum_turn(value,choices,-1); require(bucket(value,choices)==at-1);
        }
        require(bucket(player_enum_turn(value,choices,-1),choices)==0);
        require(bucket(player_enum_turn(0x40000000,choices,0x7fffffff),choices)==choices-1);
        require(bucket(player_enum_turn(0x40000000,choices,static_cast<i32>(0x80000000u)),choices)==0);
    }
    require(player_enum_turn(0x40000000,13,0)==0x40000000);
    require(bucket(player_enum_turn(0x40000000,13,1),13)==7);
    require(bucket(player_enum_turn(0x40000000,13,-1),13)==5);
    require(bucket(player_enum_turn(0x40000000,13,2),13)==8);
    // Peers (SDK 1.27): the other tracks playing the same player, never the player's own.
    {
        const i32 words[8][4] = {{1, 2, 3, 4}, {5, 6, 7, 8}, {9, 10, 11, 12}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {13, 14, 15, 16}};
        player::Controls controls = {};
        controls.peer_value[3][0] = 99;   // stale values are cleared
        platform::player_peers(1, [&](u32 t) -> const i32* { return t == 1 || t == 3 ? nullptr : words[t]; }, controls);
        require(controls.peers == (1u << 0 | 1u << 2 | 1u << 4 | 1u << 5 | 1u << 6 | 1u << 7));
        require(controls.peer_value[0][0] == 1 && controls.peer_value[2][3] == 12 && controls.peer_value[7][2] == 15);
        require(controls.peer_value[1][0] == 0 && controls.peer_value[3][0] == 0);   // own track and a non-peer read as zero
    }
    std::puts("player enums move one choice per detent and saturate without overflow");
}
