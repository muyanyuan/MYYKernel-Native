# MYYKernel Native 0.08.7 — S31 multi-window + gestures

Base: 0.08.6 (user confirmed normal drag and animation). This is a hardware UI probe, not the complete player.

## New
- Two native 96x64 glass cards (blue and pink tint), composited in z order using the existing antialiased rounded geometry and static wallpaper blur cache. Tap/press an exposed portion to raise a card. Only the top visible card at a touch point captures the finger.
- Drag either card independently; pressing scales to 87.5%, releasing restores it. Start a horizontal swipe on empty wallpaper: swipe left (at least 55px and more than twice the vertical displacement) to dismiss card 1 (pink), swipe right to reopen it at its saved position. Both use 150ms fade and scale; reversing midway is supported.
- Dirty footprints are calculated from the previous and current scene, including z-order changes. All updated patches render the final scene, including overlapping cards. Simultaneous changes to both cards may require two sequential TE-synchronized batches. Panel even-coordinate alignment, cache writeback, 40MHz DMA, scan-avoidance model, I2C and watchdog are retained.
- No additional full-screen blur cache. The wallpaper is really blurred; lower window content is alpha-composited, not dynamically blurred. No new PPA, no live application surfaces, no audio concurrency. UI probe remains serialized on Core0 after the SMP regression.
- Touch failures are counted; after 100 consecutive failures, release the stale capture without issuing a swipe. All hardware timeout and watchdog policies remain unchanged.

## Build / flash
From `ports/s31/idf_probe` in the original ESP-IDF v6.1 S31 environment:
```
idf.py set-target esp32s31
idf.py build
```
Verify the backup, security and existing factory layout as in previous versions. Write the app only:
```
python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin
idf.py -p COM3 monitor
```

## Board checks
1. Drag the blue and pink cards separately, overlap them, release, and raise the lower card by pressing its exposed area. Verify no ghosting, stripes, or incorrect occlusion.
2. Swipe left on empty wallpaper to close pink, then swipe right on empty wallpaper to restore it. Try reversing during animation. Vertical/short gestures must not toggle the card. A swipe that starts on a card moves that card instead.
3. Observe 30 seconds of continuous runtime and send logs during interaction. `MYYK WM frames=... top=... raise=... hide=... show=... dual=...`; `MYYK WM SCALE=... ALPHA=... render_max_cycles=...`; `TE SCAN` and `UI ALIVE`. `dual` counts updates affecting two windows, not concurrent rendering.

## Verification and limitations
Host full-frame reference tests simulate the actual aligned patch updates and compare every pixel against full redraw using the same compositor (not physical DMA or independent blend reference). The S31 target objects were compiled and relocatably linked with the supplied GCC 15.2.0 and SDK register headers. Full ESP-IDF app link and board test not performed here. QEMU execution skipped because QEMU is absent. TE scan model remains experimental; no guarantee of tear-free or 60 FPS. `render_max_cycles` is per-batch CPU rendering/cache preparation, not end-to-end frame time.
