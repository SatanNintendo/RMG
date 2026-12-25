# Perfect Dark: picture running ahead of sound in cutscenes (2026-12-26)

## Symptom
Intro cutscene: the picture drifts ahead of the sound. Against a real NTSC console
capture: about 0.3 s at 0:57 and 1.6 s at 1:31 of the RMG capture.

## Measurement
- Audio windows cross-correlated between the two captures: nearly constant offset
  (18.5-18.75 s from 0:48 to 1:31). RMG audio timing was already right.
- 22 matched scene cuts: the console needs 3.69 +- 0.12 % longer than RMG for the
  same stretch of picture.

## Cause
mupen64plus counts vi_clock/refresh = 48681812/60 CP0 counts per VI (811092 after
rounding). The console counter runs at 46.875 MHz. Perfect Dark derives cutscene
time from osGetCount with CYCLES_PER_FRAME = 46875000/60 = 781250 and carries the
remainder (src/game/timing.c in the decompilation), so every emulated VI counts
as 1.0382 game frames. PAL: 46875000/50 in the game, 5.9 % fast in stock mupen.

## Change
ROM database key RealCounterRate=1: counts per VI = 46875000/refresh.
Enabled for Perfect Dark E, J, U 1.0, U 1.1 (RefMD5 entries inherit it).
Off during netplay. Savestates made with stock timing get the new timing on load.
The AI controller derives DMA length from vi.delay, so audio speed is unchanged.

Files: vi_controller.c/.h, rom.c/.h, main.c, savestates.c, data/mupen64plus.ini

## Verified
- Linux core build (NETPLAY=1), same warnings as the unpatched tree.
- Test ROM, counts per VI: stock 811092; PD NTSC 781110; unknown ROM 811092;
  PD PAL entry 937332 (test program uses V_SYNC 525); stock savestate loaded in
  patched core 781110.

## Not verified
- Not run with the real game, no Windows build.
- No PAL console capture.
- Gameplay: the whole game now gets the console's game time, and about 3.7 % fewer
  emulated CPU cycles per VI (NTSC).

## Not changed
- Boot/loading screens differ in length from the console (about 1.6 s step in the
  logo part). This is load time, not cumulative drift.
- Other games. The stock formula affects any osGetCount-timed game; extending the
  key should be done per game, with a console comparison.

## If drift remains
Get a new RMG capture from power-on and the log; check for the log line
"CP0 count rate: console (46.875 MHz)" (missing = old mupen64plus.ini or core).
