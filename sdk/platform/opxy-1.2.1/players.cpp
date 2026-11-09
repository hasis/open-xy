// Stock OS 1.2.1 side of note players. Stock dispatches player types 2..4
// (Arpeggio, Hold, Maestro) from a branch tree and keeps one UI controller per
// type in a five-entry table. A player of the collection is built by the stock
// factory as a Maestro (type 4) and then takes its own method table, so the
// stock step and release play its chords and the Maestro page and controller
// edit its four parameters. Its routing mode is fixed independently of those
// parameters. The hooks (player_hooks.s) ask these functions:
//   factory 8d57ee6c   build an owned type
//   load    8d588d94   keep an owned type a project stored
//   UI      8c0af13a, 8c0af43e  index the controller table with Maestro's entry
//   names   8d5bddd8, 8d5bde60  convert between an owned type and its name
#include "keyboard_octaves.hpp"
#include "players.hpp"
#include "player_activity.hpp"
#include "player_plans.hpp"
#include "player_controls.hpp"
#include "registration.hpp"

extern "C" {
void* sdk_player_build(opxy::u32 track, opxy::u32 type, opxy::u32 flag) __asm__("sdk_player_build");
opxy::u32 sdk_player_keep(opxy::u32 type) __asm__("sdk_player_keep");
opxy::u32 sdk_player_ui_type() __asm__("sdk_player_ui_type");
const char* sdk_player_name(opxy::u32 type) __asm__("sdk_player_name");
opxy::u32 sdk_player_id(const void* name) __asm__("sdk_player_id");
opxy::u32 sdk_player_substitute(opxy::u32 selected) __asm__("sdk_player_substitute");
opxy::u32 sdk_player_turn(opxy::u32 index, const opxy::i32* event) __asm__("sdk_player_turn");
void sdk_player_startup() __asm__("sdk_player_startup");
// The core click dispatcher's player hook pointer (synth_controls.cpp), set at startup.
extern opxy::u32 (*sdk_player_press)(opxy::u32) __asm__("sdk_player_press");
extern opxy::u32 (*sdk_screen_substitute)(opxy::u32) __asm__("sdk_screen_substitute");
}

namespace opxy { namespace platform {
namespace {
using registry::StockString;
using opxy::player::Plan;

const u32 kFactory = 0x8d57ee6c;       // (track, type, flag) -> object or null
const u32 kSelectedType = 0x8d57efb8;  // the selected track's live or stored type
const u32 kParameters = 0x8d5863d8;    // (track) -> the track's eight parameter words
const u32 kArpeggio = 2, kMaestro = 4, kStockTypes = 5;
const u32 kPlayers = 0x84efc768;       // each track's player object, or null
const u32 kPlayerSlots = 16;           // one per track
const u32 kMaestroPage = 46;           // the stock Maestro page (chord.svg)
const u32 kContinue = 0xffffffffu;
const u32 kTopController = 0x8c0944b0;  // () -> the controller object on top; its first word is its vtable

// The Maestro controller's vtable, learned the first time an owned player takes a
// turn (that path runs only inside Maestro's turn frame). A press gate (sdk_player_press)
// uses it so a click only toggles while the player's own page is the one on top.
u32 learned_maestro_controller = 0;
u32 top_controller() { return *stock<const u32*()>(kTopController)(); }

// OS 1.2.1 Maestro object fields: chord records from +0x10c, count at +0x34c.
// A record's tone plays when its delay, decremented every step, reaches zero;
// release sends note-off for every played tone when the record's root matches.
typedef PlayerChord ChordRecord;
const u32 kRecords = 0x10c, kHeld = 0x34c, kMaxHeld = 8;
static_assert(kRecords + kMaxHeld * sizeof(ChordRecord) == kHeld, "Stock Maestro chord array layout");
// Each track's player lives in its own 64 KiB slot; stock objects end below
// 0x480, so the SDK state follows at a fixed offset.
const u32 kStateOffset = 0x800;
static_assert(kStateOffset + opxy::player::state_bytes <= 0x10000, "Player state exceeds the stock slot");

char* bytes(void* object) { return static_cast<char*>(object); }

const Player* owned(u32 type) {
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const Player* p = sdk_players[i].player();
        if (p && p->type() == type) return p;
    }
    return nullptr;
}

bool equal(const StockString* string, const char* name) {
    u32 length = 0;
    while (name[length]) ++length;
    if (string->length != length || string->capacity < length) return false;
    const char* text = string->text;
    if (string->capacity >= 16) __builtin_memcpy(&text, string->text, sizeof text);
    if (!text) return false;
    for (u32 i = 0; i < length; ++i)
        if (text[i] != name[i]) return false;
    return true;
}
}

void* player_state(void* object) { return bytes(object) + kStateOffset; }

void* player_object(u32 track, const void* const* vtable) {
    if (track >= kPlayerSlots) return nullptr;
    void* object = *reinterpret_cast<void* const volatile*>(kPlayers + 4 * track);
    return object && *static_cast<const void* const* const*>(object) == vtable ? object : nullptr;
}

int register_player_page(const Record* record, const Screen* screen) {
    const int result = sdk_register_screen(record, screen);
    if (result == 1) sdk_screen_substitute = sdk_player_substitute;
    return result;
}

opxy::player::Controls player_controls(void* object) {
    const u32 track = *reinterpret_cast<const u32*>(bytes(object) + 4);
    const i32* words = stock<const i32*(u32)>(kParameters)(track);
    opxy::player::Controls controls;
    for (u32 i = 0; i < 4; ++i) controls.value[i] = words[i];
    const i32 octave = track < kTracks ? sdk_track_octaves[track] : 0;
    controls.lowest_key = static_cast<u32>(static_cast<i32>(kLowestKey) + 12 * octave);
    const void* const* vtable = *static_cast<const void* const* const*>(object);
    player_peers(track, [vtable](u32 t) -> const i32* {
        return player_object(t, vtable) ? stock<const i32*(u32)>(kParameters)(t) : nullptr;
    }, controls);
    controls.transport = audio_transport();
    return controls;
}

void play_plan(void* object, u32 root, const Plan& plan) {
    volatile u32& held = *reinterpret_cast<volatile u32*>(bytes(object) + kHeld);
    if (!plan.count) return;  // silent input must not alter an existing root
    player_store(reinterpret_cast<ChordRecord*>(bytes(object) + kRecords), held,
        root, plan, false, false, [object](u32 note) { stock<void(void*, u32)>(kMaestroRelease)(object, note); });
}

void update_plan(void* object, const opxy::player::Update& update) {
    if (update.mode != opxy::player::Replace && update.mode != opxy::player::Add) return;
    volatile u32& held = *reinterpret_cast<volatile u32*>(bytes(object) + kHeld);
    player_store(reinterpret_cast<ChordRecord*>(bytes(object) + kRecords), held,
        update.root, update.plan, true, update.mode == opxy::player::Add,
        [object](u32 note) { stock<void(void*, u32)>(kMaestroRelease)(object, note); });
}

void player_output(void* object, opxy::player::Display& display) {
    const u32 held = *reinterpret_cast<const volatile u32*>(bytes(object) + kHeld);
    player_activity(reinterpret_cast<const volatile PlayerChord*>(bytes(object) + kRecords), held, display.played);
    display.lowest_key = player_controls(object).lowest_key;
}
}}

using namespace opxy::platform;
using opxy::u32;

// An owned type becomes a stock Maestro without the selection flag, which
// would reset the track's recorded Maestro chord, then takes its own methods.
void* sdk_player_build(u32 track, u32 type, u32) {
    const Player* p = owned(type);
    if (!p) return reinterpret_cast<void*>(kContinue);
    void* object = stock<void*(u32, u32, u32)>(kFactory)(track, kMaestro, 0);
    if (object) {
        __builtin_memset(player_state(object), 0, opxy::player::state_bytes);
        *static_cast<const void* const**>(object) = p->vtable;
    }
    return object;
}

// Stock replaces a loaded type of 1 or at least 5 with Arpeggio.
u32 sdk_player_keep(u32 type) { return owned(type) != nullptr; }

// An owned type uses Maestro's controller. Any other type outside the stock
// table uses Arpeggio's, as a loaded project would.
u32 sdk_player_ui_type() {
    const u32 type = stock<u32()>(kSelectedType)();
    if (type < kStockTypes) return type;
    return owned(type) ? kMaestro : kArpeggio;
}

// Maestro's GUI turn handler supplies (controller, index, event). The turn
// shim preserves it for stock unless an owned player takes the turn. All
// owned turns bypass Maestro's post-edit hold-mode callback: parameter 3 is
// a machine control, never stock's hold-mode switch.
// event[1] is signed detents; event[0] is continuous motion. Stock's setter
// updates the live parameter and the saved pattern, including dirty state.
u32 sdk_player_turn(u32 index, const opxy::i32* event) {
    if (index >= 4 || !event) return 0;
    const Player* p = owned(stock<u32()>(kSelectedType)());
    if (!p) return 0;
    if (p->steps[index] == 1) return 1;  // an absent slot: the encoder turns nothing
    const u32 track = selected_track();
    if (track >= kTracks) return 0;
    learned_maestro_controller = top_controller();  // this turn runs under Maestro's controller
    const u32 inherited[4] = {128, 8, 0, 4}; // stock's doubled buckets
    const u32 choices = p->steps[index] >= 2 ? p->steps[index] : inherited[index];
    if (!choices) {
        stock<void(u32, u32, const opxy::i32*)>(0x8d586538)(track, index, event);
    } else if (event[1]) {
        const opxy::i32 value = stock<const opxy::i32*(u32)>(kParameters)(track)[index];
        stock<void(u32, u32, opxy::i32)>(0x8d586474)(track, index,
            player_enum_turn(value, choices, event[1]));
    }
    return 1;
}

// A click of encoder 0..3 (sdk_synth_press routes an unshifted click here for an
// owned player). The player names one control (press_control) whose click toggles it
// between its press_choice and choice 0, writing the word through stock's setter so the
// edit saves and sequences. Gated to the player's own controller, learned from a turn,
// so a click on any other page leaves the player's voicing alone.
u32 player_press(u32 encoder) {
    const Player* p = owned(stock<u32()>(kSelectedType)());
    if (!p || p->press_control >= 4 || encoder != p->press_control) return 0;
    if (!learned_maestro_controller || top_controller() != learned_maestro_controller) return 0;
    const u32 track = selected_track();
    if (track >= kTracks) return 0;
    const u32 choices = p->steps[p->press_control] >= 2 ? p->steps[p->press_control] : 0;
    if (!choices) return 0;
    const opxy::i32 word = stock<const opxy::i32*(u32)>(kParameters)(track)[p->press_control];
    const u32 current = ((static_cast<u32>(word < 0 ? 0 : word) >> 16) * choices) >> 15;
    const u32 target = current == p->press_choice ? 0u : p->press_choice;
    const u32 width = 0x7fffffffu / choices;
    stock<void(u32, u32, opxy::i32)>(0x8d586474)(track, p->press_control,
        static_cast<opxy::i32>(target * width + width / 2));
    return 1;
}

// GUI role at startup (startup.cpp, when the build links players): hand the core click
// dispatcher the player click handler, so a click on a player page reaches player_press.
void sdk_player_startup() { sdk_player_press = player_press; }

const char* sdk_player_name(u32 type) {
    const Player* p = owned(type);
    return p ? p->name : nullptr;
}

u32 sdk_player_id(const void* name) {
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const Player* p = sdk_players[i].player();
        if (p && equal(static_cast<const registry::StockString*>(name), p->name)) return p->type();
    }
    return kContinue;
}

// The compositor's substitute for the selected page: the own page of the
// selected track's player while the stock Maestro page is selected, else 0.
u32 sdk_player_substitute(u32 selected) {
    // The compositor calls once per GUI frame, even when the player page is
    // hidden. Sequenced players on unselected tracks need fresh octaves too.
    refresh_keyboard_octaves();
    if (selected != kMaestroPage) return 0;
    const u32 track = selected_track();
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const Player* p = sdk_players[i].player();
        if (p && p->page && p->page_ready && player_object(track, p->vtable) && p->page_ready() == 1)
            return static_cast<u32>(reinterpret_cast<Address>(p->page));
    }
    return 0;
}
