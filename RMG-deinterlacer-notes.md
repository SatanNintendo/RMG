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
