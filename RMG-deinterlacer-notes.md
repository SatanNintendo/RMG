# ParaLLEl RDP: "Motion adaptive" deinterlacer (session notes, 24 Dec 2026)

## What the sample videos showed
* TGR2 (static screens): both fields carried the same lines, but bob still applied a
  quarter line offset in opposite directions, so the whole picture moved by one output
  line every field.
* TGR / KIG (text): true 480i. Bob was placed correctly, but shows only half of the lines
  per field, so edges twitter.

## Design
* Past fields only (current + 3), so no added latency.
* Static pixels: weave. Moving pixels: vertical interpolation of the current field (as bob).
* Two small passes (16x8, then 1x1) decide whether both fields carry the same lines;
  if so the bob offset is dropped.
* Falls back to plain bob when the history is missing, has a gap, changes size, or the
  field parity does not alternate.
* Config key `DeinterlaceMode`: 0 = Bob, 1 = Weave, 2 = Motion adaptive
  (old boolean values still load correctly). Read on ROM open.

## Files
* `parallel-rdp/video_interface.{hpp,cpp}`: history, extra passes.
* `parallel-rdp/shaders/vi_motion_deinterlace.{vert,frag}`, `vi_field_phase_{tiles,reduce}.frag`
* `parallel-rdp/shaders/vi_motion_adaptive_spv.hpp`: generated SPIR-V. After editing a
  shader run `build_motion_adaptive_spv.py`. `slangmosh.hpp` is intentionally unchanged.

## Verified
Headless parallel-rdp on llvmpipe: Bob and Weave bit identical to the previous code at
1x/2x/4x; no new validation or synchronization messages; MinGW and Qt6 builds pass.
NOT verified: a real GPU, Windows 7, live gameplay.

## Known limits and possible next steps
* Fades and fast motion look like bob (the motion detector rejects weave there).
* A change of the field relationship needs about 6 fields to be picked up.
* Motion threshold: `MOTION_LO` / `MOTION_HI` in `vi_motion_deinterlace.frag`.
  Raise if static areas still twitter, lower if comb artifacts appear.
* Not done on purpose: edge directed interpolation (risk of artifacts on small text).

## Session 2 (25 Dec 2026): two fixes, both caused by the border of the VI window

The window border is on the same field row in both fields (fixed to the screen).

1. TGR2 menu: the phase detector sampled the top border (black row, then picture). It
   always voted "same lines" (about 110 votes per field), which during motion was enough
   to outvote true 480i content. Picture was then shown without bob offset (1 line jumps).
   Fix: `vi_field_phase_tiles.frag` only samples rows one native line inside the window.
2. KIG top edge: the bob offset moved the border up and down every field.
   Fix: `vi_motion_deinterlace.frag` never samples across the border (`keep_side_of_border`).

The window rows are computed in `VideoInterface::scanout()` and passed as push constants.

### Verified (headless parallel-rdp, llvmpipe)
* Ratio of "same" votes on fields rebuilt from the TGR2 video (132 moving fields):
  before mean 0.47 (103 undecided, 11 wrong), after 0.14 (all 132 correct).
* Synthetic moving 480i with a static bright top: before 64/64 fields wrong, after 0/64.
* Where the decision does not differ, only the border rows change (2 output rows per edge,
  at 1x/2x/4x and with downscaling). Bob and Weave bit identical at 1x/2x/4x.
* Same-lines (240p style) content is still detected.
* Validation messages identical before/after (pre-existing sync hazards). MinGW compile OK.
* NOT verified: real GPU, Windows, live gameplay.

### Still open
* The detector keeps its last decision while there is no static detail at all.
* Thin text over an animated background still twitters like any 480i with bob. Weaving it
  would need to know that both fields come from the same framebuffer (for example from the
  VI origin). Log the origin per field on real games before trying this.
* Bob mode itself is unchanged and still moves the window border.
