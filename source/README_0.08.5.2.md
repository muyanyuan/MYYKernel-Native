# MYYKernel Native 0.08.5.2 — aligned AMOLED UI damage

Based on 0.08.5.1 persistent touch/window probe. Fix for green stripes during
dragging, suspected cause: missing panel damage alignment.

Original MYYPlayer V4 source `main/core/ui/lvgl_port.c`, `lvgl_rounder_cb()`,
rounds x1/y1 down to even and inclusive x2/y2 up to odd. The native probe
previously sent arbitrary x/y on dragging. The new `ui_damage.h` expands
old and new window damage to even boundaries, keeps row bytes divisible
by 32, shifts inward near the right/bottom edge and preserves all required
pixels. Touch/window positions are unmodified. Both rectangles are rendered
from the final scene; identical expanded rectangles are transmitted once.
The SPI DMA submission path also rejects odd rectangle parameters.
Maximum local patch 112x66 (14784 bytes), aligned to 64 bytes; only actual
payload is synchronized and sent. Full screen/40 MHz/watchdog are unchanged.

## Build
From ports/s31/idf_probe: `idf.py set-target esp32s31`, `idf.py build`.
Use original backed-up 16 MiB factory layout; flash only the application
at 0x10000 after verifying image and existing safety/backup checks.
Expected boot tag: `MYYK 0.08.5.2 S31 aligned UI damage probe`.
Drag the blue card slowly and quickly, including screen edges.
`MYYK UI DAMAGE old=x/y/w/h new=x/y/w/h flush=N` reports real aligned
windows; `MYYK UI DAMAGE TOTAL` reports cumulative expanded updates.
Check visually for stripes, residual pixels, tearing and reboot.

## Validation limitations
Cross-compiled with actual S31 GCC 15.2.0, relocatable linking and host
regression passed. 144905 window positions and 69 mock screen transitions
were checked. Complete IDF application link and actual LCD output have
not been tested here; alignment is a confirmed omitted original behavior,
not yet proven to be the sole cause of the reported stripes. TE sync
and production display interrupt scheduling remain future work.
