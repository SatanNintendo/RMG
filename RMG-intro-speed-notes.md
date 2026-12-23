# RMG fork: intro speed (Knife Edge, Top Gear Rally 2), session 2

## Correction of session 1
Session 1 counted distinct pictures as game frames. Knife text moves half a pixel (240p) per game
frame, so the game rate was off by 2: console text runs at 30 fps, not 15. N=4 made it 2x slow.

## Measurements (NTSC-J console captures vs RMG with session 1 values, DTW on frames at 5 fps)
Knife Edge, console frame rate by scene (approximate, +-15%):
- text, canyon, approach to Mars (console ~64-84 s, 104-174 s): ~30 fps (N=2)
- station, part of landing (~44-60 s, 84-104 s): ~20 fps (N=3)
- title card (~12-32 s): ~10 fps (N~6)
- scroll speed: console 15 px/s, RMG N=4 7.5 px/s (at 240 lines)
Top Gear Rally 2:
- logos: N=2 matches (N64 3.8 vs 3.4 s, Kemco 3.5 vs 3.4, Saffire 3.2 vs 3.2)
- menu flag: cycle 0.675 s console, 0.30 s RMG N=2 (9 game frames) => 4.5 VI per frame
- car photo after menu: console ~2 s, RMG ~3.5-4 s (not explained)

## Conclusion
One constant per ROM cannot match: the console rate depends on RDP load per scene.

## This session
- Knife J/U: 4 -> 2, E: 3 -> 2 (PAL not measured). TGR2 stays 2.
- rsp_core.c: "Frame pacing stats" line about once per second (only ROMs with the key, not netplay).
  Read-only. Built on Linux x86_64 (NETPLAY=1); not run, no Windows build.

## Tried / rejected
- N=4 for Knife (text 2x slow). N=3 (text 1.5x slow). N=4 for TGR2 (logos 2x slow, menu 12% fast).
- gopher64 ROM patch: not ported.

## Next
1. Get Log.txt of both full intros; check whether maxlist / listbytes / ucode / width separate
   heavy scenes from light ones. If they do, add a per-ROM threshold rule (TGR2 menu needs
   alternating 4/5 VI = 4.5).
2. If they do not, only an RDP cost estimate (LLE command stream) would work: much larger change.
