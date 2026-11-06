// Local (kit-031 transplants): sample-side symbols prebuilt machines compiled
// against the kit-031 SDK port import weakly and null-check before use. Their code
// takes the same branch for these values as for an absent symbol, so the port's
// analysis-room accounting and GUI frame counter stay inert here.
//
// - publish barrier: that port's data barrier around publishing analysis results,
//   byte-for-byte its implementation (SSYNC; RTS).
// - analysis room: a byte budget their analysis_words caps against; any value above
//   0x1fffff takes the fallback path.
// - GUI frames: a frame counter their drum panel polls; 0 reads as idle.
extern "C" {

void kit031_publish_barrier() __asm__("_sdk_sample_publish_barrier");
void kit031_publish_barrier() { __builtin_bfin_ssync(); }

unsigned kit031_analysis_room __asm__("_sdk_sample_analysis_room_bytes") = 0x7fffffffu;

volatile unsigned kit031_gui_frames __asm__("_sdk_sample_gui_frames") = 0;

}
