# MYYKernel Native 0.08.8 — S31 exact fast-row compositor probe

Base: 0.08.7 (board log: 142 updates, 142 TE edges, no fallback, 4,839,905 max render cycles). This is an intermediate performance probe before dual-core UI and PPA integration, not a finished operating system.

## Changes
- `ports/s31/ui_wm_fast.h`: prepare the scaled geometry once per scene, clip each layer to the current scan row, restore background in a contiguous row pass, and composite only visible spans in z order. Rounded antialias coverage uses a 2,940-byte SRAM lookup table. Integer RGB565 blend keeps the reference rounding exactly; zero/full alpha are fast paths. No new full-screen buffers or reduced visual quality.
- `amoled_probe.c`: both full-screen initial drawing and local patch rendering use the new row renderer. SPI DMA, cache writeback, TE scan model, touch, gestures, watchdog, wallpaper blur and underlying scheduler unchanged.
- Before displaying UI, the S31 compares a 128x80 overlap/fade scene against the old renderer. `MYYK WM FAST CHECK pixels=10240 ref_cycles=... fast_cycles=... byte_err=0` must show zero byte errors. The probe does not display the benchmark image. A mismatch stops the probe instead of sending inconsistent pixels. The two cycle counts exclude comparison and cache-cleaning, but are sequential (cache warmth may differ).
- Existing `render_max_cycles` remains per-batch render + cache preparation. No promise of real-time 60 FPS; TE waiting, input, and DMA are still serial. Core1 remains halted after the SMP regression. PPA hardware acceleration of live windows and asynchronous double-core rendering are deliberately deferred until the fast CPU baseline is measured. No actual audio concurrency test.

## Build / flash
From `ports/s31/idf_probe` in the same ESP-IDF v6.1 S31 environment:
```
idf.py set-target esp32s31
idf.py build
```
Keep the verified backups and security checks, use only the existing factory application partition (4 MiB), do not overwrite bootloader or partition table:
```
python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin
idf.py -p COM3 monitor
```

## Board checks
- Send `WM FAST CHECK` and subsequent `WM SCALE ... render_max_cycles`, `WM frames`, and `TE SCAN` logs while dragging either window. Repeat overlapping, raising, hiding and restoring the pink card. Compare to 0.08.7's 4,839,905 max render cycles, keeping workload similar (not a controlled benchmark).
- No visual change is intended. Look for stripes, incorrect color, lost edges, flicker or ghosting. If anything regresses, restore 0.08.7.

## Verification
Host regression and an independent reference comparison of the new renderer against `myy_wm_pixel` passed. The supplied S31 GCC and SDK headers were used to compile and relocatably link all target objects. Complete ESP-IDF link and hardware run not performed. See TEST_RESULTS.txt.
