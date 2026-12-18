# MYYKernel Native 0.08.8.2 — exact glass cache + PPA qualification

Based on the board-verified 0.08.8.1 dual-core input/render probe. The new exact cache path reuses two horizontal interpolation rows (3072 bytes plus tags); it keeps the original 115x115 blur, center alignment, intermediate RGB888 rounding, tint and RGB565 packing. Runtime window compositing, TE, DMA, input, watchdog and independent kernel are unchanged.

## Startup checks

1. Generate wallpaper and blur exactly as before.
2. Generate the active cache with `mg_glass_cache_row`, then independently render all 211600 reference pixels using the old tile implementation. Halt if any differ.
3. In an exclusive pre-UI diagnostic, upload the blurred 115x115 RGB888 samples to a 128x128 ARGB8888 source (edge replicated), scale 4x via S31 PPA SRM to 512x512 ARGB8888, then compare the original 460x460 crop after the same tint and RGB565 conversion. Two separate aligned PSRAM buffers (1,114,624 bytes incl. guards); source and outer guards checked. Existing response/EOF/descriptor/queue checks retained. A safely parked failed operation or a pixel mismatch keeps the exact CPU cache. Unsafe failure or source/guard corruption stops the UI probe and preserves watchdog recovery. The PPA comparison is a diagnostic, NOT an active acceleration path, even if QUALIFIED=1; qualification only covers the one actual image, not all images. The old hardware fill, SRM, Blend tests remain.
4. Continue the same dual-core UI probe. No additional FreeRTOS scheduling or audio changes.

`GLASS CACHE cycles` reports active wallpaper + blur + optimized cache cost, excluding the extra startup checks; `CACHE EXACT fast/ref` report respective cache generation and reference render+compare costs (the latter includes verification). PPA `hw_cycles` includes completion diagnostics; `total_cycles` includes staging, transfer, cache sync and validation, not a pure hardware performance benchmark. Clock conversion assumes 300MHz. Extra boot checks may increase total boot time. PPA scratch memory is reserved for the probe only and will be reclaimed in later production design.

Expected diagnostic labels (not measured board results):
```
MYYK GLASS CACHE EXACT bg=... blur=... fast=... ref=... diff=0
MYYK GLASS PPA CHECK pixels=211600 hw_cycles=... total_cycles=... diff=... max_channel_delta=... source=0 guard=0
MYYK GLASS PPA QUALIFIED=0 ACTIVE=CPU-EXACT
```
QUALIFIED=0 is not a failure of the UI; different sampling/rounding is allowed for the diagnostic only, never used for display. QUALIFIED=1 means this test image is identical. If the PPA cannot complete safely, send full PPA logs. Do not flash if the original factory backup is unavailable.

## Build and flash (same original factory partition only)
```
cd ports/s31/idf_probe
idf.py set-target esp32s31
idf.py build
python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin
idf.py -p COM3 monitor
```
Full IDF link and board test have not been performed here. See TEST_RESULTS.txt for actual host and cross compilation results. Previous documentation retained in README_0.08.8.1.md.
