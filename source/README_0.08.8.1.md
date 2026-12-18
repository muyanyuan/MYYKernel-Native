# MYYKernel Native 0.08.8.1 — S31 dual-core input/render probe

Base: 0.08.8 (exact fast-row compositor). This is an experimental bare-metal
UI worker after the existing native SMP scheduler regression, not a complete
scheduler-managed UI/audio service. No RTOS scheduler is started by this path.

Core0 runs the existing boot, hardware probes, SMP regression, touch setup,
wallpaper blur, reference comparison and initial screen draw. Core1, after
passing its SMP regression, waits for ownership transfer. After transfer,
Core0 alone polls CST820, updates the window model and feeds the watchdog;
Core1 alone owns the renderer, TE polling, SPI2, GDMA and cache-sync registers.

A single SPSC mailbox publishes an immutable window scene with release/acquire
ordering. Core0 may update its local model while a scene is rendering. The next
submission uses the newest scene, and Core1 calculates damage relative to the
last scene it actually processed. No DMA buffer is recycled on failure. The
Core0 watchdog feed is conditional on progress: an outstanding request older
than 1 second or explicit render failure ends the probe without further feeds.

This is polling-based, pinned-core isolation, not an interrupt-driven or
energy-optimized worker. Core0 remains responsible for touch, not audio yet.
PPA is still exercised by the existing hardware probe, not the live compositor.
No changes to window pixels, panel clock, TE scan model or partition table.
Hardware cache/ownership behavior and full IDF firmware link remain untested.

## Build and test (existing ESP-IDF 6.1 environment)

```
cd ports/s31/idf_probe
idf.py set-target esp32s31
idf.py build
```

Only after confirming existing backup, security settings, image size and the
factory partition at 0x10000, use the previous app-only flash procedure.

```
python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin
idf.py -p COM3 monitor
```

Expected new diagnostics (illustrative; not observed):

```
MYYK 0.08.8.1 S31 dual-core input/render probe
MYYK UI READY: Core0 input / Core1 render+TE+DMA; drag either card
MYYK UI SMP issued=... completed=... coalesced=... input_while_busy=... job_max_cycles=...
```

Drag both cards, overlap them, and swipe the background to hide/restore.
`input_while_busy` should rise during interaction. `issued-completed` is
0 or 1 in healthy operation; completed catches up after stopping. Coalesced
updates are intentionally not queued as stale frames. Existing WM/TE counters
are snapshots from completed jobs; not live counters for an in-flight job.
`job_max_cycles` includes render, TE wait and DMA, possibly two dirty batches.
Check for render timeout/failure, watchdog resets, image corruption, residual
tearing and final card position. Idle CPU utilization/power, audio concurrency,
actual frame rate and visual behavior remain to be measured on the board.
