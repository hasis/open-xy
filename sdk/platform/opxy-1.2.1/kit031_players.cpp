// Local (kit-031 transplants): the player-side symbols a prebuilt player compiled
// against the kit-031 SDK port still imports.
//
// - service_player_knobs was that port's per-track knob pickup and enum stepping,
//   called before every press/display with the player's step counts; its result is
//   discarded at every observed call site. This SDK steps enums natively from
//   Player.steps (players.cpp), so the service keeps no state here.
// - Its player_controls returned a 0x14-byte Controls {value[4], lowest_key} through
//   the hidden return pointer; today's Controls is far larger, so a prebuilt caller's
//   stack buffer would overflow. The prebuilt object's import is renamed at transplant
//   time to player_kontrols (same length), bound here to the old layout.
#include "players.hpp"

namespace opxy { namespace platform {

void service_player_knobs(void*, const unsigned char*) {}

struct Kit031Controls {
    i32 value[4];
    u32 lowest_key;
};

Kit031Controls player_kontrols(void* object)
    __asm__("__ZN4opxy8platform15player_kontrolsEPv");

Kit031Controls player_kontrols(void* object) {
    const opxy::player::Controls controls = player_controls(object);
    Kit031Controls old = {{controls.value[0], controls.value[1], controls.value[2], controls.value[3]},
                          controls.lowest_key};
    return old;
}

}}
