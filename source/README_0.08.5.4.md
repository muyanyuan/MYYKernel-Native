# MYYKernel Native 0.08.5.4 — scan-aware TE local refresh probe

Base: 0.08.5.3 (verified panel TE period 5369160 cycles, user reported mild
tearing). No bootloader, partition, touch, panel init, 40 MHz SPI clock,
watchdog or audio changes. Only the interactive UI path is modified.

Changes:
- Prepare all dirty pixels before synchronization. Prefer one merged
  dirty rectangle when its area is at most 125% of the sum of the
  two individual rectangles and it fits the existing DMA limits.
- Given the measured TE period and dirty Y ranges, plan an earliest
  phase window that avoids the estimated panel scan of both the forward
  and reverse row ranges for the entire batch. Guard = period/12;
  assumes TE rising marks an approximate frame boundary and uniform
  scanning across 460 rows. This is a heuristic, not measured line timing.
- Conservative transfer budget: 22 CPU cycles/byte + 60000 cycles per
  rectangle (40 MHz tested ~16.2 cycles/byte for full screen). Keep all
  staging buffers immutable through DMA. Check actual elapsed phase and
  record overruns. If late, try one fresh TE edge; if no safe model slot,
  keep the original fresh-TE update. Missing TE uses existing timeout
  and fallback. No forced frame-rate reduction.
- Suppress per-move UART logging; retain other event logs and 5-second
  heartbeat. Active dragging delay 2 ms instead of 10 ms; idle unchanged.
- New log: MYYK TE SCAN planned=N unfit=N late=N overrun=N
  phase_max=N budget_max=N (cycle units).
  unfit = model could not find safe combined slot, original TE fallback;
  overrun = estimated transfer budget/phase deadline exceeded.
  Look for planned increments, low unfit, and zero late/overrun.
- Actual scan direction, blanking interval, TE phase and panel refresh
  scanout are not known. This cannot guarantee tear-free output, particularly
  when dirty regions are large or far apart. No GPIO ISR, actual audio/UI
  concurrency or display service added. Polling waits remain bounded by the
  existing TE timeout and at most one frame of phase delay per attempt.

Build (use same original 16 MB layout and verify backup):
    cd ports/s31/idf_probe
    idf.py set-target esp32s31
    idf.py build
    python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin
    idf.py -p COM3 monitor

Test: drag near top, center, bottom, then quickly between far positions.
Report actual visual tearing and UI ALIVE / TE BATCH / TE SCAN lines during
active dragging. No on-device test or full ESP-IDF firmware link performed.
