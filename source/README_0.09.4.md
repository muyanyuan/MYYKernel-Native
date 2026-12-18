# MYYKernel Native 0.09.4 — dynamic PCM refill + concurrent desktop probe

Baseline: 0.09.3.3, user logs confirm nine DAC/I2S rates, 384 kHz static ring 1 s soak, restore to 48 kHz, touch and PMU initialization.

- Preserve all previous boot probes, DAC safe output settings, display/desktop and power controls.
- After desktop and Core1 renderer are online, automatically start a 15-second 48 kHz digital-only PCM stream. Each of eight 2048-byte descriptors has its own SRAM buffer (16 KiB additional BSS). Use AHB TX auto write-back and owner checking. Only refill returned descriptors, in order, with changing deterministic PCM words; fence before handing ownership back. Never use the sticky EOF count as the sole completion authority. Source contents and descriptor metadata are checked before recycling. No arbitrary test data is sent to the analog path: HP/ASP remain off.
- Core0 polls the audio stream before and after input processing; Core1 still handles graphics. During streaming, shorten the idle delay to 500 us and suppress periodic serial bursts. Stop on hardware error, unexpected write-back, invalid descriptor, missed service deadline, or lack of progress. Stop before test tone, shutdown, or slow input recovery. Sleep/wake can be tested while the stream continues. The existing short 48 kHz analog tone remains available; pressing TEST TONE cancels the digital test first.
- This is a bounded cooperative probe, not an interrupt-driven audio scheduler or file playback. High rates retain the static boot probe only. No wire capture, no analog high-rate verification, no full firmware link, no actual device run performed here.

## Build
```
cd ports/s31/idf_probe
idf.py set-target esp32s31
idf.py build
python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin
```
Use existing compatible bootloader/partition. No complete BIN supplied. Keep headphones disconnected during this digital-only test. Capture serial from boot, and once STREAM START appears, open/close SETUP and ABOUT, use both physical keys to sleep/wake, and change volume. Do not trigger TEST TONE or shutdown until the stream result appears. Reboot to repeat. Routine heartbeat is deferred during the 15-second probe.

## Expected log (not measured)
```
MYYK STREAM START 48000 15s DIGITAL_ONLY; interact with desktop now
MYYK STREAM RESULT=PASS REASON=DURATION RATE=48000 TICKS=... BLOCKS=... BYTES=... RAW=... SRAM_ERR=0 HUNG=0 MAX_GAP_TICKS=... MAX_PENDING=... HP=OFF ASP=OFF
MYYK STREAM CONCURRENT state=2 samples=... events=... render_completed=... screen_asleep=... key_events=...
```
Expected ~2812 completed blocks over 15 seconds, ~5.76 MB; counts evaluated using elapsed independent timer ticks. RAW may contain normal EOF/DONE flags; error mask 0x74 must be zero. State 3 means failure, 4 means intentional cancellation. `NO_WRITEBACK` indicates the owner-return behavior was not observed, `DESC` indicates metadata changed unexpectedly, `SERVICE_GAP`/`RING_EMPTY`/`REFILL_DEADLINE` indicate the cooperative service is too slow or hardware stalled. `render_completed>0` is needed to demonstrate concurrent actual redraw. Test results do not establish physical I2S bit-perfect output.
