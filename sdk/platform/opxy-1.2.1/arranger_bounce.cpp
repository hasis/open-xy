// Master-side recorder session coordinator. Recorder and writer acknowledgements
// arrive over the stock inter-CPU message transport; their globals are not shared RAM.
// Two clients share the session, its hooks and its save path: the timeline's
// bounce (mode 0: drives the arranger transport, then places the render) and
// capture (mode 1, <opxy/capture.hpp>: a live take punched in on the song
// position while the sequencer plays, assigned to a sampler track in Song or
// placed as a new source and clip, like a bounce, in a Linear project).
#include "arranger_bounce.hpp"
#include "arranger_bounce_wire.hpp"
#include "arranger_state.hpp"
#include "arranger_project.hpp"
#include "arranger_transport.hpp"
#include "stock.hpp"
#include "barrier.hpp"

extern "C" bool sdk_arranger_bounce_destination_ready(opxy::u32, opxy::u32, bool)
    __asm__("sdk_arranger_bounce_destination_ready");
extern "C" bool sdk_arranger_bounce_destination_begin(opxy::u32, opxy::u32, bool, const char*, opxy::u32)
    __asm__("sdk_arranger_bounce_destination_begin");
extern "C" opxy::u32 sdk_arranger_bounce_destination_status() __asm__("sdk_arranger_bounce_destination_status");
extern "C" bool sdk_arranger_bounce_destination_busy() __asm__("sdk_arranger_bounce_destination_busy");
extern "C" void sdk_arranger_bounce_destination_cancel() __asm__("sdk_arranger_bounce_destination_cancel");
extern "C" void sdk_arranger_bounce_send(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32)
    __asm__("sdk_arranger_bounce_send");
extern "C" opxy::u32 sdk_capture_destination_check(opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_capture_destination_check");
extern "C" bool sdk_capture_destination_begin(opxy::u32, opxy::u32, opxy::u32, const char*, opxy::u32)
    __asm__("sdk_capture_destination_begin");

namespace {
using namespace opxy;
using namespace opxy::platform;
namespace wire = opxy::platform::bounce_wire;
struct Request { u32 slot, engine, track, start, end, frames, project, generation; bool replace; } request;
char saved_path[97];
volatile u32 active, cancelled, dispatch_started, dispatch_done, ready, ready_frames, captured_frames;
volatile u32 stop_ack, stop_intent, transport_started, trim_frames;
volatile u32 finish_requested, finish_ack, released;
volatile u32 writer_done, writer_ok, writer_frames, writer_path_hash, save_complete, saved_frames;
u32 state, editor, previous_key, previous_native_state, previous_native_frames, started_ms, cookie, finish_result;
volatile bool prepare_sent, stop_sent, release_sent, saving;
volatile u32 diagnostic_polls, diagnostic_dispatches, diagnostic_captures;
u32 diagnostic_timeout;
volatile u32 failure_reason, remote_error;
// Capture: the client, its take, the slave's punch-in frame plus one, and the
// Linear placement in timeline ticks (20 per 96th).
u32 mode, take_source, stock_start, last_ticks, punch, linear_start, linear_length, capture_state, capture_failure;
i32 take_offset;
bool linear, go_sent;
void fail_reason(u32 value) { if (!failure_reason) failure_reason = value; }
void count(volatile u32& value) { if (value < 65535u) ++value; }
u32 diagnostic_flags() {
    return (prepare_sent ? 1u : 0u) | (ready ? 2u : 0u) |
        (dispatch_started ? 4u : 0u) | (diagnostic_captures ? 8u : 0u) |
        (transport_started ? 16u : 0u) | (stop_sent ? 32u : 0u) |
        (stop_ack ? 64u : 0u) | (finish_requested ? 128u : 0u) |
        (finish_ack ? 256u : 0u);
}
u32 now_ms() { return stock<u32(u32, u32)>(0x8d5be290)(0, 0); }
u32 duration_frames(u32 ticks, u32 bpm) {
    if (bpm < 200 || bpm > 3000) return 0;
    const u32 denominator = bpm * 4, whole = ticks / denominator;
    if (whole > 16) return 0;
    const u32 frames = whole * 55125 + ((ticks % denominator) * 55125 + denominator - 1) / denominator;
    return frames > 6000 && frames <= 882000 - 4096 ? frames : 0;
}
bool bound() {
    return request.project == word(0x840a0524) && !word(0x840a0528) &&
        request.generation == stock<u32()>(0x8d584224)();
}
void store_word(u32 address, u32 value) { *at<volatile u32>(address) = value; }
bool copy_path(char (&path)[97]) {
    const u32 size = word(editor + 0x28), capacity = word(editor + 0x2c);
    if (!size || size > 96) return false;
    const char* source = at<const char>(capacity >= 16 ? word(editor + 0x18) : editor + 0x18);
    for (u32 i = 0; i < size; ++i) { if (!source[i]) return false; path[i] = source[i]; }
    path[size] = 0;
    return true;
}
u32 path_hash(const char* path) {
    u32 hash = 2166136261u;
    for (u32 i = 0; path[i]; ++i) hash = (hash ^ static_cast<u8>(path[i])) * 16777619u;
    return hash;
}
// Stock's own sampler completion (8c0a43d4 for engine 2, at 8c0a448c..8c0a44d8)
// on an explicit track instead of the GUI's selected one: the sample in region
// 0, parameter 52 as stock sets it, and the region's range and key 60.
void assign_sampler(u32 track, const char* path, u32 frames) {
    stock<void(u32, u32, const char*)>(0x8d5895dc)(track, 0, path);
    stock<void(u32, u32, u32, u32)>(0x8d5acf28)(0x86bd027c, track, 52, 0x3ffffff8);
    stock<void(u32, u32, u32, i32, i32, u32, u32)>(0x8d589b8c)(track, 60, 60, -1, -1, frames, 0);
}
// Stock's own test (8c0a43ae): the recorder is busy while armed (1) or
// recording (2). A finished stock save leaves 4 until the next take, so a
// nonzero state is not busy.
bool recorder_busy(u32 editor) { const u32 s = word(editor + 0x34); return s == 1 || s == 2; }
u32 engine_of(u32 track) { return stock<u32(u32)>(0x8d58781c)(track); }  // 2: stock's sampler
void punched(u32 value) {
    if (punch || !value || value > 882000u) return;
    punch = value; barrier(); transport_started = 1;
}
// Both clients' session start, once request and editor are set: the editor
// held on key 60 and every acknowledgement cleared under a new cookie.
u32 open_session() {
    if (!++cookie) ++cookie;
    diagnostic_polls = diagnostic_dispatches = diagnostic_captures = diagnostic_timeout = 0;
    previous_key = word(editor + 0x38);
    previous_native_state = word(0x84039384); previous_native_frames = word(0x84039394);
    cancelled = dispatch_started = dispatch_done = ready = ready_frames = captured_frames = 0;
    stop_ack = stop_intent = transport_started = trim_frames = 0;
    finish_requested = finish_ack = released = 0;
    writer_done = writer_ok = writer_frames = writer_path_hash = save_complete = saved_frames = 0;
    prepare_sent = stop_sent = release_sent = saving = false;
    failure_reason = remote_error = 0; finish_result = 0; state = 1; started_ms = now_ms();
    store_word(editor + 0x38, 60);
    stock<void(u32, u32)>(0x8c0a46b4)(editor, 1);
    barrier(); active = 1;
    return 0;
}
void finish(u32 result) {
    if (result == 6) fail_reason(1);
    finish_result = result;
    if (prepare_sent) {
        if (!release_sent) {
            release_sent = true; barrier();
            sdk_arranger_bounce_send(wire::Release, cookie, 0, 0, 0);
        }
        if (!released) return;
    }
    if (dispatch_started && !finish_ack) { barrier(); finish_requested = 1; return; }
    // Native save 8c0a4bcc opens this indicator (8d54a28c). We suppress
    // native completion 8c0a44f0 to avoid assigning its sample to the source,
    // so balance its indicator separately, only after all owned work drains.
    if (saving) stock<void()>(0x8d54a26c)();
    store_word(0x84039384, previous_native_state);
    store_word(0x84039394, previous_native_frames);
    if (editor) { store_word(editor + 0x38, previous_key); stock<void(u32, u32)>(0x8c0a46b4)(editor, 0); }
    barrier(); active = 0; state = result;
}
}

u32 sdk_arranger_bounce_request(u32 slot, u32 engine, bool replace) {
    if (!active && mode) { capture_state = state; capture_failure = failure_reason; mode = 0; }
    if (active || byte(0x860c6adc + 0x305f) || byte(0x860c6adc + 0x3060)) return 1;
    if (!sdk_arranger_project_edit_ready() || !sdk_arranger_project_linear()) return 4;
    const opxy::arranger::Clip* clip = sdk_arranger_model().clip(slot);
    if (clip && clip->muted) return 5; // Never render a silent instance or change its mute state.
    if (!clip || clip->track >= 7 || (engine != 2 && engine != 3) ||
        !sdk_arranger_bounce_destination_ready(slot, engine, replace)) return 2;
    const u32 duration = duration_frames(clip->length, project_bpm_x10());
    if (!duration) return 3;
    editor = stock<u32()>(0x8c0a424c)();
    if (!editor || recorder_busy(editor)) return 1;
    request = Request{slot, engine, clip->track, clip->start, clip->start + clip->length,
        duration, word(0x840a0524), stock<u32()>(0x8d584224)(), replace};
    return open_session();
}

// GUI: the song position a capture's start is in: stock's, or the timeline's in a Linear project.
opxy::Transport sdk_capture_transport() {
    Transport transport = {project_bpm_x10(), word(kTicks96), byte(kPlaying) || byte(kPlaying + 1)};
    if (sdk_arranger_project_linear()) transport.ticks96 = sdk_arranger_playback_position() / 20;
    return transport;
}
capture::Report sdk_capture_report() {
    if (mode) return capture::Report{state, failure_reason, diagnostic_flags(), diagnostic_captures, remote_error};
    return capture::Report{capture_state, capture_failure, 0, 0, 0};
}
u32 sdk_capture_begin(const capture::Take& take) {
    if (active || byte(0x860c6adc + 0x305f) || byte(0x860c6adc + 0x3060)) return capture::busy;
    const u32 bpm = project_bpm_x10(), frames = capture::frames(take.length, bpm);
    if (take.source > capture::master || take.track >= 8 || take.length < 96 ||
        take.offset < -2205 || take.offset > 2205 || frames <= 6000 || frames > capture::longest(bpm))
        return capture::invalid;
    const Transport now = sdk_capture_transport();
    const u32 ahead = take.start - now.ticks96;
    if (!now.playing || ahead < capture::minimum_lead || ahead > capture::maximum_lead) return capture::late;
    const bool timeline = sdk_arranger_project_linear();
    if (timeline) {
        const u32 reason = take.start > 0xffffffffu / 20u - take.length ? capture::invalid :
            sdk_capture_destination_check(take.track, take.start * 20u, take.length * 20u);
        if (reason) return reason;
    } else if (engine_of(take.track) != 2) return capture::not_sampler;
    editor = stock<u32()>(0x8c0a424c)();
    if (!editor || recorder_busy(editor)) return capture::busy;
    request = Request{0, 2, take.track, 0, 0, frames, word(0x840a0524), stock<u32()>(0x8d584224)(), false};
    mode = 1; take_source = take.source; take_offset = take.offset; punch = 0; linear = timeline; go_sent = false;
    linear_start = take.start * 20u; linear_length = take.length * 20u;
    // The sequencer runs here, not on the slave: this side sends Go a beat ahead.
    last_ticks = word(kTicks96); stock_start = last_ticks + ahead;
    return open_session();
}
void sdk_capture_end(u32 length) {
    if (!active || !mode || saving || stop_intent) return;
    const u32 frames = capture::frames(length, project_bpm_x10());
    if (!transport_started || frames <= 6000) { cancelled = 1; barrier(); return; }
    if (frames < request.frames) { request.frames = frames; linear_length = length * 20u; }
    barrier(); stop_intent = 1; dispatch_done = 1;
}
bool sdk_capture_owned() { return mode != 0; }
const capture::Actions* sdk_capture_actions() {
    static const capture::Actions actions = {sdk_capture_begin, sdk_capture_end};
    return &actions;
}

void sdk_arranger_bounce_receive(const wire::Message* message) {
    if (!message || !active || message->cookie != cookie) return;
    switch (message->kind) {
    case wire::Ready:
        if (!prepare_sent || ready || stop_ack) return;
        if (message->args[0] < 64u || message->args[0] > 882000u || message->args[0] < captured_frames) { cancelled = 2; return; }
        ready_frames = message->args[0];
        captured_frames = message->args[0]; diagnostic_captures = message->args[1];
        if (mode) punched(message->args[2]);
        barrier(); ready = 1; break;
    case wire::Progress:
        if (!prepare_sent || stop_ack) return;
        if (message->args[0] > 882000u || message->args[0] < captured_frames) { cancelled = 2; return; }
        captured_frames = message->args[0]; diagnostic_captures = message->args[1];
        if (mode) punched(message->args[2]);
        break;
    case wire::Stopped:
        // A capture's recorder stops itself once its take is complete.
        if ((!stop_sent && !mode) || stop_ack) return;
        if (message->args[0] > 882000u || message->args[0] < captured_frames) cancelled = 2;
        captured_frames = message->args[0]; diagnostic_captures = message->args[1];
        if (mode) { punched(message->args[2]); stop_intent = 1; dispatch_done = 1; }
        barrier(); stop_ack = 1; break;
    case wire::WriteResult:
        if (!saving || writer_done) return;
        writer_ok = message->args[0]; writer_frames = message->args[1]; writer_path_hash = message->args[2];
        barrier(); writer_done = 1; break;
    case wire::Released:
        if (!prepare_sent) return;
        barrier(); released = 1; break;
    case wire::Error:
        if (!prepare_sent) return;
        remote_error = message->args[0];
        // The slave's Late (6) is a capture's; every other recorder error is transport.
        fail_reason(saving ? 3 : mode && message->args[0] == 6 ? capture::late : 1); barrier(); cancelled = 2; break;
    default: break;
    }
}

void sdk_arranger_bounce_diagnostic(ArrangerBounceDiagnostic* out) {
    if (!out) return;
    barrier(); out->polls = diagnostic_polls; out->dispatches = diagnostic_dispatches;
    out->captures = diagnostic_captures; out->flags = diagnostic_flags(); out->timeout_flags = diagnostic_timeout;
}
bool sdk_arranger_bounce_busy() { return active != 0; }
void sdk_arranger_bounce_cancel() { if (active) { cancelled = 1; barrier(); } }
u32 sdk_arranger_bounce_status() { return state; }
u32 sdk_arranger_bounce_failure() { return failure_reason; }
u32 sdk_arranger_bounce_progress() {
    barrier(); const u32 total = captured_frames;
    const u32 frames = total > trim_frames ? total - trim_frames : 0;
    return request.frames ? (frames >= request.frames ? 1000 : frames * 1000u / request.frames) : 0;
}

void sdk_arranger_bounce_dispatch(u32) {
    if (!active || mode) return;  // capture never drives the transport
    count(diagnostic_dispatches); barrier();
    if (finish_requested) {
        if (!finish_ack) { if (dispatch_started) sdk_arranger_bounce_end(); barrier(); finish_ack = 1; }
        return;
    }
    if (dispatch_done) return;
    if (cancelled || !bound()) {
        if (dispatch_started) sdk_arranger_bounce_stop();
        barrier(); dispatch_done = 1; return;
    }
    if (!dispatch_started) {
        if (!sdk_arranger_bounce_begin(request.track, request.start, request.end)) {
            cancelled = 2; barrier(); dispatch_done = 1; return;
        }
        barrier(); dispatch_started = 1;
    }
    if (ready && !transport_started) {
        // Ready is a lower bound on stopped preroll: bridge latency may leave
        // additional leading silence. Do not claim sample-exact alignment.
        trim_frames = ready_frames;
        if (!sdk_arranger_bounce_start()) { cancelled = 2; return; }
        barrier(); transport_started = 1;
    }
    if (transport_started && !sdk_arranger_bounce_transport_running()) {
        sdk_arranger_bounce_stop();
        stop_intent = 1; barrier(); dispatch_done = 1;
    }
}

void sdk_arranger_bounce_poll() {
    if (!active) return;
    count(diagnostic_polls); barrier();
    if (finish_requested) { if (finish_ack) finish(finish_result); return; }
    if (release_sent) { finish(finish_result); return; }
    if (!bound()) cancelled = 1;
    // A capture waits up to a bar and two beats for the punch-in (15 s at 20 BPM).
    if (state == 1 && !transport_started && now_ms() - started_ms > (mode ? 20000u : 3000u)) {
        if (!diagnostic_timeout) diagnostic_timeout = diagnostic_flags() | 0x80000000u;
        fail_reason(1); cancelled = 2;
    }
    if (state == 7) {
        if (cancelled) sdk_arranger_bounce_destination_cancel();
        const u32 result = sdk_arranger_bounce_destination_status();
        if (!sdk_arranger_bounce_destination_busy()) {
            if (!cancelled && result != 1) fail_reason(5);
            finish(cancelled ? 5 : result == 1 ? 4 : 6);
        }
        return;
    }
    if (!prepare_sent && (dispatch_started || mode) && !cancelled) {
        prepare_sent = true; barrier();
        if (mode) sdk_arranger_bounce_send(wire::Prepare, cookie, request.frames, 1 + take_source, 0);
        else sdk_arranger_bounce_send(wire::Prepare, cookie, request.frames, 0, 0);
    }
    // Only this side's song position moves (the slave's copy stays still), so
    // Go starts the recorder a beat ahead with the frames left to the start.
    // ponytail: GUI-poll and bridge latency land in the punch-in (the nudge
    // control trims it); a slave-side frame clock would remove it.
    if (mode && prepare_sent && !go_sent && !cancelled) {
        const u32 now = word(kTicks96);
        const i32 left = static_cast<i32>(stock_start - now);
        if (now < last_ticks) { fail_reason(1); cancelled = 2; }
        else if (left <= 0) { fail_reason(capture::late); cancelled = 2; }
        else if ((byte(kPlaying) || byte(kPlaying + 1)) && left <= static_cast<i32>(capture::lead)) {
            go_sent = true; barrier();
            sdk_arranger_bounce_send(wire::Go, cookie, capture::frames(static_cast<u32>(left), project_bpm_x10()), 0, 0);
        }
        last_ticks = now;
    }
    if (transport_started && state == 1) state = 2;
    if (!prepare_sent) {
        if (cancelled && (dispatch_done || mode)) finish(cancelled == 1 ? 5 : 6);
        return;
    }
    if ((cancelled || stop_intent) && !stop_sent) {
        stop_sent = true; barrier(); sdk_arranger_bounce_send(wire::Stop, cookie, 0, 0, 0);
    }
    if (!stop_ack || (!dispatch_done && !mode)) return;
    if (!saving && mode && transport_started) {
        // The take is the frames from the punch-in, moved by the calibration offset.
        const i32 begin = static_cast<i32>(punch - 1) + take_offset;
        trim_frames = begin > 0 ? static_cast<u32>(begin) : 0;
    }
    if (!saving) {
        if (cancelled || !transport_started || captured_frames < trim_frames + request.frames ||
            captured_frames > 882000u) {
            fail_reason(!cancelled && transport_started && captured_frames < trim_frames + request.frames ? 2 : 1);
            finish(cancelled == 1 ? 5 : 6); return;
        }
        saving = true; state = 3; barrier();
        stock<void(u32, u32)>(0x8c0a4bcc)(editor, captured_frames);
        return;
    }
    // Remote Release drains any queued writer before acknowledging.
    if (cancelled) { finish(cancelled == 1 ? 5 : 6); return; }
    if (!save_complete || !writer_done) return;
    barrier();
    if (cancelled || !bound()) { finish(cancelled == 1 ? 5 : 6); return; }
    const u32 frames = mode ? request.frames : captured_frames - trim_frames;
    if (!writer_ok) { fail_reason(3); finish(6); return; }
    if (writer_frames != frames || saved_frames != frames || !copy_path(saved_path) ||
        writer_path_hash != path_hash(saved_path)) { fail_reason(4); finish(6); return; }
    if (mode && !linear) {
        if (engine_of(request.track) != 2) { fail_reason(capture::not_sampler); finish(6); return; }
        assign_sampler(request.track, saved_path, frames);
        finish(4); return;
    }
    if (mode ? !sdk_capture_destination_begin(request.track, linear_start, linear_length, saved_path, frames) :
        !sdk_arranger_bounce_destination_begin(request.slot, request.engine, request.replace, saved_path, frames)) {
        const u32 reason = mode ? sdk_capture_destination_check(request.track, linear_start, linear_length) : 0;
        fail_reason(reason ? reason : 5); finish(6); return;
    }
    state = 7;
}

void sdk_arranger_bounce_saved(u32 object, u32 frames) {
    if (!active || object != editor) { stock<void(u32, u32)>(0x8c0a44f0)(object, frames); return; }
    if (!saving || save_complete) return;
    saved_frames = frames; barrier(); save_complete = 1;
}
void sdk_arranger_bounce_save_range(const char* path, u32 begin, u32 end, i32 key) {
    if (active && saving && !begin && end == captured_frames && key == 60) {
        begin = trim_frames;
        if (mode) end = begin + request.frames;
    }
    stock<void(const char*, u32, u32, i32)>(0x8d4d8874)(path, begin, end, key);
}
