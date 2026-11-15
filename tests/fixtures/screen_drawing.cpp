// Exercise the actual native renderer's activation/reset/cache boundary.
#include <screen_drawing.hpp>
#include <cstdio>
#include <cstdlib>
#define require(value) do { if (!(value)) { std::fprintf(stderr, "line %d\n", __LINE__); std::abort(); } } while (0)

static opxy::u32 token = 1;
opxy::u32 sdk_screen_activation(opxy::u32 page, opxy::u32) { return page == 84 ? token : 0; }
void sdk_display_note_activity(opxy::u32, opxy::draw::Input*) {}
void sdk_note_pitches(opxy::u32, opxy::u8*, opxy::u8*) {}
void sdk_sample_overview_update(opxy::u32) {}
namespace opxy { namespace platform { u32 player_row(u32) { return 0; } } }
struct Machine { static const bool sample = false, percent_sends = true; static const char* const ids[2]; };
const char* const Machine::ids[2] = {"node", "palette"};

// A player's own page: the player's controls and its display() words reach the machine's drawing, and a track that plays no such player draws nothing.
static bool plays = true;
struct PlayerMachine {
    static const bool sample = false;
    static const char* const ids[2];
    static const bool paged = false;
    static const char* const titles[8];
    static bool view(opxy::u32, opxy::player::Controls& controls, opxy::player::Display& shown) {
        if (!plays) return false;
        for (opxy::u32 i = 0; i < 4; ++i) controls.value[i] = 100 + static_cast<opxy::i32>(i);
        shown.words[0] = 0xc0ffee;
        return true;
    }
};
const char* const PlayerMachine::ids[2] = {"node", "palette"};
const char* const PlayerMachine::titles[8] = {"a", "b", "c", "d"};

int main() {
    using namespace opxy;
    using Renderer = screen::Drawing<Machine>;
    Renderer::Object object = {};
    object.base.page = 84;
    screen::Controls controls = {}; controls.valid = true;
    object.keys[0] = 77;
    Renderer::animate(&object, controls);
    require(binding::resets == 1 && binding::renders == 1 && object.keys[0] == 0);
    require(screen::display_state.ticks == 1);
    // The selected track's amp envelope reaches the drawing input.
    require(screen::display_input.amp.attack == 1 && screen::display_input.amp.release == 4);
    // Same page/track must preserve state and the applied geometry key.
    object.keys[0] = 77;
    Renderer::animate(&object, controls);
    require(binding::resets == 1 && object.keys[0] == 77 && screen::display_state.ticks == 2);
    token = 2;
    Renderer::animate(&object, controls);
    require(binding::resets == 2 && object.keys[0] == 0 && screen::display_state.ticks == 1);
    // Invalid controls defer activation until a frame can render.
    object.keys[0] = 77; token = 3; controls.valid = false;
    Renderer::animate(&object, controls);
    require(binding::resets == 2 && binding::renders == 3 && object.keys[0] == 77);
    controls.valid = true;
    Renderer::animate(&object, controls);
    require(binding::resets == 3 && object.keys[0] == 0 && screen::display_state.ticks == 1);
    token = 0; object.keys[0] = 77;
    Renderer::animate(&object, controls);
    require(binding::resets == 3 && object.keys[0] == 77);
    {
        using Player = screen::PlayerDrawing<PlayerMachine>;
        Player::Object object = {};
        screen::Leaf leaves[8];
        object.base.svg = &object;
        for (u32 i = 0; i < 4; ++i) { object.base.values[i] = &leaves[i]; object.base.titles[i] = &leaves[4 + i]; }
        object.base.page = 84;
        Player::init(&object);
        object.base.svg = &object;
        const u32 renders = binding::renders;
        Player::frame(&object, 34);
        require(binding::renders == renders + 1 && binding::shown_calls == 1 && binding::shown_word == 0xc0ffee);
        require(screen::display_input.parameters[0] == 100 && screen::display_input.parameters[3] == 103 && screen::display_input.slots[2] == 102);
        require(screen::display_input.elapsed == 34 && screen::player_titled == 1);
        plays = false;   // the selected track plays another player or none
        Player::frame(&object, 34);
        require(binding::renders == renders + 1);
    }
    std::puts("native display activation resets state and geometry caches only on a new active token");
}
