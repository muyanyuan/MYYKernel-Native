# MYYKernel Native 0.08.6 — S31 native glass + animation probe

Based on 0.08.5.4 (user confirmed acceptable visual behavior, not zero tearing).
This is a native UI probe, not the complete player firmware.

## What changed
- Reuses graphics/render.c: 4x downsample to 115x115, two horizontal and two vertical box-blur passes (radius 3), bilinear sampling and glass tint.
- Generates a deterministic procedural wallpaper and caches a precomputed full-resolution glass background.
- The draggable 96x64 card samples that cache at its actual screen location, has antialiased rounded edges and highlights. Press animates from 100% to 87.5% over 150ms, release reverses to 100%, with continuous easing.
- Keeps the prior fixed outer damage footprint and panel alignment, TE/scan timing, 40MHz DMA, CST820 and watchdog logic. No per-frame full-screen blur.
- Added 925750 bytes of logical PSRAM arrays (two RGB565 460x460 images and two RGB888 115x115 caches; excludes alignment).
- Logs GLASS CACHE and GLASS ANIM; render_max_cycles is local preparation time including cache writeback, not end-to-end frame time.

## Test
Build from ports/s31/idf_probe in the original ESP-IDF v6.1 S31 environment.
`idf.py set-target esp32s31` then `idf.py build`.
After verifying existing backup/security and factory partition, write app only:
`python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin`
Monitor with `idf.py -p COM3 monitor`.
Look for GLASS CACHE, UI READY, GLASS ANIM and existing TE SCAN logs.
Drag across the wallpaper, hold, release and repeat. Check if blurred content follows the background, corners stay clean, animation returns to size, no trails or stripes, no resets. Send logs while actually dragging.

## Limitations
This is still the serialized Core0 UI probe after the SMP regression, not a running SMP GUI scheduler.
The glass is of a static wallpaper, not a general live multi-window compositor; no new PPA path is used for this glass animation, no audio playback or concurrent audio deadline validation.
Scan timing is an approximation; TE fallback remains enabled. Actual panel FPS, visual quality and tearing need hardware verification.
Cross-compiled and relocatably linked with S31 GCC 15.2.0; host regression and generic RV32 ELF link passed. Full ESP-IDF application link, QEMU execution and board tests not performed here.
