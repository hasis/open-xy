#pragma once
#include <opxy/types.hpp>
extern "C" {
bool sdk_arranger_bounce_destination_ready(opxy::u32, opxy::u32, bool) __asm__("sdk_arranger_bounce_destination_ready");
bool sdk_arranger_bounce_destination_begin(opxy::u32, opxy::u32, bool, const char*, opxy::u32) __asm__("sdk_arranger_bounce_destination_begin");
opxy::u32 sdk_arranger_bounce_destination_status() __asm__("sdk_arranger_bounce_destination_status");
bool sdk_arranger_bounce_destination_busy() __asm__("sdk_arranger_bounce_destination_busy");
void sdk_arranger_bounce_destination_cancel() __asm__("sdk_arranger_bounce_destination_cancel");
void sdk_arranger_bounce_sort_regions(opxy::u32) __asm__("sdk_arranger_bounce_sort_regions");
void sdk_arranger_bounce_destination_apply(void*) __asm__("sdk_arranger_bounce_destination_apply");
const opxy::u8* sdk_arranger_bounce_destination_source(opxy::u32) __asm__("sdk_arranger_bounce_destination_source");
// Capture's Linear destination: a new sampler source and its clip on `lane`
// at `start` for `length` ticks, never replacing. check returns 0 when it
// fits, else a capture::Failure (overlap, locked, pool_full, busy).
opxy::u32 sdk_capture_destination_check(opxy::u32 lane, opxy::u32 start, opxy::u32 length) __asm__("sdk_capture_destination_check");
bool sdk_capture_destination_begin(opxy::u32 lane, opxy::u32 start, opxy::u32 length, const char* path, opxy::u32 frames) __asm__("sdk_capture_destination_begin");
// Returns -1 when the pointer does not belong to this bounded GUI transaction.
opxy::i32 sdk_arranger_bounce_destination_index(const opxy::u8*) __asm__("sdk_arranger_bounce_destination_index");
}

#include <opxy/arranger.hpp>
namespace opxy { namespace platform {
template <class Commit, class SameProject>
inline bool arranger_bounce_publish(arranger::Model& current, const arranger::Model& next,
                                    arranger::Model& backup, Commit commit, SameProject same_project) {
    backup = current; current = next;
    if (commit()) return true;
    if (same_project()) current = backup;
    return false;
}
// Candidate only: failure never mutates the project or the caller's arrangement.
// A clip of `length` ticks at `start` on `lane` holding a new source `pattern`;
// overlapping clips there are removed with replace, else refuse the layout.
inline bool arranger_take_layout(const arranger::Model& model, u32 lane, u32 start, u32 length, u32 pattern,
                                 bool replace, arranger::Model& out, arranger::Clip& clip, u32& steps, u32& scale) {
    if (lane >= 8 || pattern >= 16 || !length || length > 244800 || start > 0xffffffffu - length) return false;
    out = model;
    for (u32 i = 0; i < arranger::Model::capacity; ++i) {
        const arranger::Clip* other = out.clip(i);
        if (!other || other->track != lane || other->start >= start + length ||
            start >= other->start + other->length) continue;
        if (!replace) return false;
        out.remove(i);
    }
    const u32 multiplier = length <= 122400 ? 1 : 2;
    steps = (length + 480 * multiplier - 1) / (480 * multiplier);
    scale = multiplier == 1 ? 3 : 5;
    clip = arranger::Clip{static_cast<u8>(lane), static_cast<u8>(pattern), start, length, 0, steps * 480 * multiplier};
    for (u32 i = 0; i < arranger::Model::capacity; ++i)
        if (!out.clip(i)) return out.insertAt(i, clip);
    return false;
}
// A bounce places its render on the track below its source clip, at the same time.
inline bool arranger_bounce_layout(const arranger::Model& model, u32 slot, u32 pattern, bool replace,
                                   arranger::Model& out, arranger::Clip& clip, u32& steps, u32& scale) {
    const arranger::Clip* source = model.clip(slot);
    return source && source->track < 7 &&
        arranger_take_layout(model, source->track + 1u, source->start, source->length, pattern, replace,
                             out, clip, steps, scale);
}
}}
