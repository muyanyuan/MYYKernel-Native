# MYYKernel Native 0.08.5.3 — TE-synchronized UI damage probe

Base: 0.08.5.2, including even window starts, odd inclusive ends, 32-byte DMA rows,
40 MHz QSPI, original touch coordinates and persistent watchdog handling.

- The original panel init sends DCS 0x35, parameter 0 (TE output enabled).
  GPIO35 is configured as input only, with internal pull-up/down disabled.
- Qualify a fresh rising edge and a second fresh rising edge with a plausible
  measured period (nominal 3–40 ms at 300 MHz). No GPIO ISR or scheduler changes.
- Render and write back all dirty rectangles into distinct 64-byte aligned
  staging buffers before waiting. Merge nearby rectangles when the enclosing
  aligned rectangle is no larger than their combined area and fits DMA limits.
  Otherwise send both in top-edge order. Wait for TE once per batch.
- A fresh edge wait is bounded at nominal 45 ms; missing signal falls back
  to unsynchronized partial refresh and retries at most once per 2 s of
  active damage. No watchdog disabling, no pin output, no panel clock change.
- Serial heartbeat every 5 s reports enabled, edges, misses, fallback, period
  (CPU cycles), merged/split counts, maximum batch cycles and over_period.
- This is polling-based synchronization of the START of dirty transfers;
  it does not guarantee no tearing at all scan positions. No actual panel
  scan-line timing, TE polarity or blanking duration measured yet.
  40 MHz QSPI full screen measured ~22.9 ms at nominal 300 MHz, longer than
  a 60 Hz frame; full screen is not made atomic by TE. Initial static full
  redraw remains unchanged. Display IRQ, scheduler-driven TE and concurrent
  audio are not implemented by this probe.
- All original startup hardware regressions remain in place.

Build from ports/s31/idf_probe:
    idf.py set-target esp32s31
    idf.py build

After confirming original backup and factory partition layout, app-only flash:
    python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin
    idf.py -p COM3 monitor

Expected when signal qualifies:
    MYYK TE GPIO35 READY period_cycles=... nominal_us=...
    MYYK UI READY: drag the blue card; TE-synced damage probe
    MYYK TE enabled=1 edges=... misses=0 fallback=0 period=...
    MYYK TE BATCH merged=... split=... max_cycles=... over_period=...

If TE missing: NOT QUALIFIED or TIMEOUT, fallback increases. Report logs
plus visual dragging behavior. Do not treat software tests as on-device proof.
