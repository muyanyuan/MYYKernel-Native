# MYYKernel Native 0.08.5 — S31 CST820 / window interaction probe

Baseline: 0.08.4 confirmed visually correct by device owner, 40 MHz LCD DMA.
All previous cold DMA2D, GDMA, PPA, AMOLED and SMP probes are retained.
After SMP PASS, Core 0 exclusively owns display and touch for a bounded UI test.
No FreeRTOS scheduler, LVGL, high-level I2C driver or watchdog configuration change.

## Build
```
cd ports/s31/idf_probe
idf.py set-target esp32s31
idf.py build
```
Preserve the original bootloader, partition table and backups. Flash factory app
only after checking image compatibility and backup:
`python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin`

## Touch
Original MYYPlayer V4.2 touch.h/touch.c and CST820 driver: GPIO47 SCL,
GPIO48 SDA, GPIO46 active-low reset, GPIO45 active-low INT, I2C address 0x15.
Shared bus with DAC and other devices: no scanning or other device writes.
Probe uses software open-drain GPIO I2C, approximately 60–100 kHz (not measured),
bounded clock stretching, register 0xA7 ID and 15-byte read starting 0x00.
CST820 coordinates are unmirrored and range 0..459. Interrupt pin is diagnostic
only. I2C failure is not treated as a release. No continuous I2C bus manager yet.

## UI
After SMP regression, expect CST820 ID/ACK, then `MYYK UI READY`.
Drag the blue rounded 96x64 card starting at x182 y198; old and new regions
are redrawn from the scene and sent separately using 40 MHz DMA.
Tap, long press and swipe events are reported (1 down, 2 move, 3 tap,
4 long, 5 swipe, 6 up). No font or formal window compositor yet.
`MYYK UI END samples=... errors=... events=... moves=...` and
`MYYK UI DRAG OBSERVED` indicate interaction. `READ OK NO DRAG` is not a
successful drag test. Visual verification is necessary.

Probe window is nominally 4 seconds at 300 MHz, possibly shortened by original
boot watchdog (around 9 s from boot). No watchdog feed/disable. Reset and try
again if needed. Touch idle NACKs or missed release need hardware follow-up.
Display DMA is still polled in this probe, not IRQ-driven. TE, 40 MHz render
overlap, multiwindow/animation, audio concurrency and long-running services
are not yet verified. It is not a player firmware.

See TEST_RESULTS.txt for actual verification.
