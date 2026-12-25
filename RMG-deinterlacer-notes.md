# ParaLLEl RDP: "Adaptive (full frame)" deinterlacer

Session notes, 25 Dec 2026. Replaces the earlier motion adaptive deinterlacer, which was removed.

## Root cause (measured on savestates of TGR2 and Killer Instinct Gold)
* Both games keep a complete 640x480 frame in RDRAM. Each VI field reads every other line of it.
  TGR2: `VI_WIDTH` 1280, `Y_SCALE` 1.0. KIG: `VI_WIDTH` 640, `Y_SCALE` 2.0 with offset 0.5.
* Bob shows one half of the lines per field, so text twitters.
* The second field has `V_START` two half lines later, so the top and bottom border of the picture
  also move every field (visible in the KIG video: bottom edge alternates by one pixel).
* The old motion adaptive filter fell back to bob wherever anything moved, e.g. under the
  semi transparent TGR2 menu. Tuning thresholds could not fix that.

## Design
No history, no motion detection, no new shaders. `VideoInterface::get_full_frame()` rewrites the
VI setup so that every field scans out the same complete frame (stride = one picture line,
window = union of both fields). Both fields get identical parameters.

Full frame is used only if all of these hold, otherwise the output is plain bob:
* interlaced (serrate) output, no per scanline VI registers;
* a field skips about two picture lines (1.6x to 2.5x of the visible width);
* the two fields are exactly one line apart;
* the RDP has not used field (every other line) scissoring in the last 8 scanouts.

With `YAdd` = 1.0 the sub line `YStart` offset (flicker filter for CRT TVs) is dropped to keep the
picture sharp.

Config `DeinterlaceMode`: 0 = Bob, 1 = Weave, 2 = Adaptive (full frame). Read on ROM open.

## Verified (headless parallel-rdp, llvmpipe)
* 10 savestates (TGR2 menu and Pak screen, KIG): consecutive fields bit identical at 1x/2x/4x,
  with downscaling and overscan crop (gamma dither off, which is 1 LSB noise by design).
* Bob and Weave bit identical to the code before any deinterlacer work (88 cases).
* 240p style and field rendered synthetic modes: identical to bob. 16/32 bit, PAL, 320x480 and
  moved picture synthetic full frame modes: fields identical.
* No new Vulkan validation messages (pre-existing sync hazards remain).
* Full plugin with Qt UI builds on Linux, changed files compile with MinGW.
* NOT verified: real GPU, Windows 7, live gameplay.

## Known limits
* Bob mode is unchanged and still moves the picture border.
* A game which fills a full height buffer one field at a time without using RDP field scissoring
  would show combing in motion. None is known; use Bob if it happens.
