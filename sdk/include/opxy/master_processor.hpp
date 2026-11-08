// One selectable stereo master processor; independent of its algorithm or UI.
#pragma once
#include <opxy/audio.hpp>
#include <opxy/capture.hpp>
#include <opxy/transport.hpp>
namespace opxy { namespace master {
const u32 frames = block_frames, sample_rate = 44100;

// What the GUI-role control callback sees, once per GUI tick while the
// processor is selected. parameters are its current normalized values, as the
// MIX page edits them (eight slots). transport is the project's tempo, the
// song position in 96ths of a quarter note (the timeline's in a Linear
// project) and whether the sequencer plays. fresh is true on the first call
// after the processor was selected or a project became active: latch the
// parameters and act on nothing, so loading a project never starts anything.
struct Control {
    const i32* parameters;
    Transport transport;
    capture::Report capture;
    bool fresh;
};

struct Processor {
    const char* label;
    void (*reset)(); // Audio role, bounded/no allocation: discard all retained audio.
    void (*prepare)(Parameters parameters);
    void (*process)(i32* left, i32* right);
    // Optional, audio role: the audio clock's transport before each prepare.
    void (*transport)(const Transport& transport);
    // Optional, GUI role, bounded: the processor's controls and the capture
    // actions (refused unless the extension declares capture_sample).
    void (*control)(const Control& control, const capture::Actions& actions);
};
}} // namespace opxy::master
