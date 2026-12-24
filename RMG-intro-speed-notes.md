# RMG fork: intro speed (Knife Edge, Top Gear Rally 2), session 3

Goal: intros at the speed of a real NTSC console. Only rsp_core.c changes.

## Method that works
RMG ran at a constant 2 VI per frame, so aligning its video with the console video
(DTW on frames, after matching the RMG tone curve to the darker capture) gives the
console VI per frame for every moment: 2 * d(t_console) / d(t_rmg).
Console values are clean: 1, 2, 3, 6 (Knife), 4.5 (TGR2 flag). Scenes are told apart
by picture width + display list size (from the previous build's log).

## Implemented (rsp_core.c, U and J MD5s; active only while GfxFrameVIs=2)
Knife, 640 wide: boot logo (528) 2.5; flying letters (400) 3; title (528 after letters, 536) 6.
Knife, 320 wide, in order, entered only from the title screen:
stars 1, planets 2, station 3, leaving 2, landing 3, canyon 2, text 2.
Each scene has a size range and a minimum length; unknown sizes keep the value,
150 of them in a row leave the sequence (back to 2).
TGR2: 1280 wide, list 8192..10240 (menu flag) 4.5.
Per-second "Frame pacing stats" log removed; one line per scene change remains.

## Checked
Simulation on frame sizes reconstructed from the logs (not real per-frame sizes):
Knife segments match console within 0.5 s, TGR2 menu 13.5 s vs 13.7 s.
Core builds on Linux x86_64 (NETPLAY=1). Not run, no Windows build.

## Open
- TGR2 car photo after menu: ~3.5 s vs ~2 s. No graphics tasks then (log: 262 VIs,
  18 tasks), so pacing cannot change it. Unverified guess: loading time, try Counter Factor 1.
- TGR2 attract race: console and RMG captures show different tracks, not compared.
- Gameplay of both games: no console capture.
- PAL ROMs: not measured, unchanged.

## Cleanup when the user confirms
Remove the DebugMessage line in set_knife_scene and this notes file.
