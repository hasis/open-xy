# Master processor extensions

An extension may replace the master EQ with one stereo processor. Stock EQ
remains a choice in the shared stock `filter` selector, opened with
Shift+M2 on MIX page 2. Left-encoder navigation and left/white click confirmation
reuse the stock selector adapter. The chooser lists all included, registered
processor extensions; only one processor is active at a time. Adding another
processor requires an extension entry, not a change to the SDK menu.

Declare `"master_processor": {"artwork": "artwork/my_processor.svg"}` in
`extension.json`. Optional `state_id` keeps project identity stable across an
extension rename; it defaults to the extension ID and cannot be `eq`.
DSP and artwork live in the extension repository, not in the SDK.

## Parameters and audio

Supply `definition.json` using the shared definition schema: `schema`, `id`,
`name`, `parameters`, `presets`, and `resources.display`. There are 1–8 parameters,
using the same IDs, normalized defaults, mapping, display formats and optional
alternate `control` positions as effects. There are four encoder positions;
clicking a position with alternates selects its next parameter, otherwise it
resets the shown parameter to its declared default. Enum turns select one choice
per detent. A project change resets alternate selection to its first positions.

Export `opxy::extensions::<id>::hooks` and `opxy::extensions::<id>::processor`, an
immutable `opxy::master::Processor` from `<opxy/master_processor.hpp>` (label: 1–15 bytes):

| Callback | Audio-role contract |
| --- | --- |
| `reset()` | Discard all retained audio; called at audio block boundaries on activation and after fade-out |
| `prepare(opxy::Parameters)` | Read eight normalized Q31 slots before each block; undeclared slots are zero |
| `process(left,right)` | Transform 64 stereo Q31 samples at 44.1 kHz in place |

Audio callbacks never allocate, block, perform I/O, draw or register anything.
Complete parameter sets cross the stock B3 transport and become visible to audio
only after a matching commit. The SDK owns the 20 ms stock/extension crossfade.
No sweep, neutral position, filter algorithm or control count is built into the
processor interface. The old sweep encoding is accepted only for `.oxy` migration.

Two optional members follow `process`; processors that omit them are unchanged:

| Callback | Contract |
| --- | --- |
| `transport(const opxy::Transport&)` | Audio role, before each `prepare`: the audio clock's tempo in tenths of BPM (0 when unknown), song position in 96ths of a quarter note and play state, the shape players get in `Controls.transport` |
| `control(const master::Control&, const capture::Actions&)` | GUI role, once per GUI tick while the processor is selected and its chooser is closed: its current parameters, the project's transport, the capture session's `Report`, and `fresh` |

`control` is where a processor acts on its controls instead of only shaping
audio. `Control::parameters` are the values the MIX page edits, before they
cross to audio. `Control::transport` uses the project's stored tempo; its song
position is stock's, or the timeline's in a Linear project (in 96ths: timeline
ticks / 20). `fresh` is true on the first call after the processor was selected,
after the chooser closed and after a project became active: latch the controls
and act on nothing, so that loading a project or switching processors never
starts a take. Keep it bounded; it runs on the GUI tick.

### Capture to sample

An extension that lists the `capture_sample` action (`"actions":
["capture_sample"]`, no claim needed) gets working `capture::Actions` in
`control`; any other gets refusals. `<opxy/capture.hpp>` describes the take:

- `begin(Take)` arms a take of `length` 96ths from song position `start` on
  `track` (0-7), from `source`: `input` keeps whatever stock's input page
  selects (internal or headset mic, line in or USB), `master` records the master
  mix. `start` must lie 24 to 480 96ths (a bar and a beat) ahead of the current position while the
  sequencer plays. The take must fit the stock recorder (about 20 s) beside its
  one-beat lead: `capture::longest(bpm_x10)` frames. `offset` (±2205 frames, about
  ±50 ms) moves the punch-in to calibrate latency. It returns 0 or a `Failure`.
- The recorder starts one beat before `start`, on the audio CPU's own song
  position. The take begins at the first 64-frame block at or past `start`
  (within one block), and the recorder stops itself once the take is complete.
  A recorder that was not rolling by then fails as `late`; a song position that
  jumps back while waiting fails as `transport`.
- `end(length)` stops early and keeps the first `length` 96ths; `end(0)`, or any
  `end` before the punch-in, cancels.
- The take is written as a WAV in the User sample folder under a stock-generated
  name, without silence trimming, then assigned:
  - **Song**: to `track`'s current pattern, which must play stock's sampler,
    exactly as stock completes a sampler recording (region 0, key 60). Nothing is
    placed in the pattern: a trig on its first step plays the take.
  - **Linear**: like a timeline bounce, as a new sampler source on `track` with
    its clip at `start` on the timeline. A clip there (`overlap`), a locked
    instrument (`locked`) or a full source pool (`pool_full`) is refused by
    `begin`, before recording, and checked again before assignment.
- `Report::status` follows `idle`, `armed`, `recording`, `writing`,
  `assigning`, then `done`, `cancelled` or `failed` with a `Failure`. One
  session runs at a time, shared with the timeline's bounce; it is refused while
  stock samples or records notes. A project change cancels it. A file already
  written stays in User when assignment fails.

Capture uses the bounce's recorder sites and its save path; it adds no
firmware sites of its own.

A switch fades the current processor to stock EQ over 20 ms, discards its state
with `reset()`, then starts the selected processor with a fresh `reset()` and a
20 ms fade from EQ. A project activation does the same even when it selects the
same processor. Controls on the outgoing processor stay frozen during fade-out;
the incoming one uses the latest complete snapshot. Ordinary parameter edits do
not reset audio. Inactive processors do not run or retain a tail. This policy
intentionally cuts tails after fade-out, preventing old project audio from
replaying on reselection; processors never overlap or form an effect chain.
Reset requests survive intervening parameter updates before the next block.
Both reset and processing must have bounded cost and use preallocated state.

## Display

Use `display.h`, `display.cpp`, `DisplayState`, `display_reset` and `display`
with the existing [`draw::Frame` and `draw::Input`](display.md). The normal display
binding validates sizes and frame layout; the same retained renderer binds and
applies paths, nodes, text and palettes for instruments and master processors.
The master host loads the authored standalone 480×222 SVG in unregistered mode
(screen ID zero), preserving stock EQ's screen slot. It never accesses audio state.

Unlike a synth, this standalone screen does not contain the stock header
template. To show control captions, author the optional header text leaves
described in the shared [display contract](display.md#frame). The shared header
adapter supplies declared labels and normalized amounts for the currently shown
parameters, and applies `Frame.header` overrides for real units or enums. Artwork
without these leaves remains full-screen, with no header inserted. The existing
`draw::page_header` helper and normal text slots are also available for custom
two-row headers; no master-specific drawing interface is needed.

All normal display limits apply: at most four closed mutable outlines, 64 points
per outline, 512 nodes, 32 texts and 16 palette entries. Mutable points are local
coordinates within ±64 pixels; position and scale their nodes normally. Do not
pass collapsed filled shapes to stock; hide them while their area is zero.
Artwork uses the same numeric, paint, binding and reference safety checks as
instrument artwork, including at most four fractional digits and no exponents. Element names must
be unprefixed (`<svg>`, `<path>`); use the default SVG namespace, never
`<ns0:svg>` or `<svg:path>`, which stock does not recognize.

The optional shared GUI callback `display_parameter_reset(DisplayState&, u32)`
receives an explicit reset of a declared parameter. It can start an animation
from existing display state. It does not run on audio. Existing displays need not
implement it, and `draw::Input` and the browser drawing ABI are unchanged.
Display state resets on project activation; the next frame carries every slot
and the parameter index shown at each encoder position.

## Projects and packaging

The SDK saves processor identity and parameters in
[`open-xy.master-filter`](projects.md#open-xymaster-filter), retaining the shared
streaming companion reader and machine remapping. State becomes active only at
project publication. Missing/unusable state selects stock EQ and declared
parameter defaults, preserving stock EQ's own values. Identity is resolved by
`state_id`, never a saved menu index, so changing collection order does not change
the selected processor. State IDs and artwork filenames must be unique within
a collection. Controls are remembered separately while switching processors in
the current project; only the active processor's controls are persisted.

The saved section name `open-xy.master-filter`, versions 1 and 2, and existing
state IDs (including `dj`) are unchanged. For source compatibility, legacy
`master_filter` manifests, `Filter` and `<opxy/master_filter.hpp>` still compile;
new extensions use the processor names above. Platform service and hook names
retain their existing firmware identifiers.

Native builds install the authored SVG. Kits include its source hash and install
it only when its owner is selected. Without an owner, capability hooks remain
stock, service objects and artwork are omitted, and the shared companion support
remains available. Addresses and native adapters belong to the SDK; audio,
geometry, artwork generators and sound tests belong to the extension.
