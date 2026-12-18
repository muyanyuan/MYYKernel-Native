# MYYKernel Native 0.09.6 — S31 Analog Audio First Light

Development candidate, based on 0.09.5. User's 0.09.5 real-device log: nine EOF IRQ rates PASS (mask 1ff); 384 kHz 60 s, 90003 blocks, 25.3% ISR time, no SRAM errors, hang or IRQ fault. UI totals: 608 render completions, 136 automatic transitions, no TE misses. These are baseline results, not 0.09.6 verification.

## Build and run

Use existing MYY Bin Builder ESP32-S31 / ESP-IDF 6.1 project, `ports/s31/idf_probe`. The native IRQ suite remains unchanged, including all nine rates. Optional 300-second DIGITAL_ONLY stress: `idf.py -DMYY_AUDIO_LONG_SOAK=ON build`. Default is OFF (110 s suite), so first analog work does not require a 5 minute soak. Optional additional test requires no headphones and can be built separately. No changes to UI geometry, render core, touch or TE drivers. No FreeRTOS audio driver.

## Analog bench procedure (manual only)

1. Disconnect earphones; use suitable isolated differential/high-impedance measurement equipment and dummy load compatible with board output wiring. Never short an unknown output to earth/ground. Start with no headphones, volume 1 or lowest nonzero setting. Do not use random PCM for analog tests.
2. Boot and wait for `MYYK AUDIO SUITE RESULT=PASS PASS_MASK=1ff EXPECT=1ff` (extended suite expects 3ff). Analog action is rejected if digital suite is running, cancelled or failed.
3. Open Music, tap existing TEST TONE button once, check serial `MYYK ANALOG ARMED SLOT=0`. Tap again within 10 seconds to confirm. A new confirmation pair is required for every test. Returning to another app, touch failure or power block cancels arming.
4. Each successful pair advances slot 0, slot 1, both (2), then returns to 0. Slot order is a proposed left/right assignment, not verified physical channel mapping. 450ms commanded 1 kHz tone at 48kHz; DAC ramp and I2C timing mean actual audible duration may differ. PCM peak is 0x04000000 (~-30.1 dBFS), attenuation limited to -53..-44 dB. S32 container, no random data; immutable 192-frame / 1536-byte DMA blocks contain 4 complete periods. The other slot is zero in single-slot cases. Analog uses a distinct static tone path, NOT the IRQ refill path; intentional initial isolation.
5. Capture voltage, DC offset, frequency, channel mapping, transitions with equipment. Register readback and I2S clocks are not proof of actual output or absence of transients. Stop on unexpected DC, amplitude, noise or fault.

Expected log shape (not measured):
```
MYYK ANALOG START RATE=48000 FREQ=1000 SLOT=0 PEAK=04000000 ATTEN=...
MYYK ANALOG DAC ON ATTEN=... HP=LOW-H ASP=ON
MYYK ANALOG DAC OFF PDN_DONE=1 HP=OFF ASP=OFF MUTE=ef
MYYK ANALOG RESULT=PASS SLOT=0 EOF=... LR=... CLOCK_FAULT=0 SHUTDOWN=PDN_DONE I2S=STOPPED OUTPUT_MEASURED=NO
```
If an active digital clock fault occurs during tone playback, assert DAC reset before stopping I2S. Bus/control failure or missing PDN_DONE likewise resets DAC. No automatic restart. A failed close does not claim verified HP/ASP off. Reset is a fallback, not a guarantee of pop-free behavior.

## Design reference

CS43131 DS1155F1 sections 5.6, 5.7 and 5.8 (external VCPFILT profile inherited from previous board implementation): https://www.manualzz.com/doc/57148554/cirrus-logic-cs43131-masterhifi-audio-d-a-converter-datas...
The pop-free register preamble now precedes ASP power-up. Shut down mutes first, waits 150 ms, clears sticky interrupt status, enables PDN_DONE, powers down HP, polls fresh completion (40 attempts with 5 ms delay plus bus overhead), then powers down ASP and restores interrupt mask. Unlike datasheet final unmute, retain mute/maximum attenuation for digital-only guard. Board wiring/profile and analog limits must be verified on bench.

## Limits

Host model regression and RV32 virt bare-metal compilation/link only; no S31 full IDF build or device testing here. No physical I2S wire capture, no DAC lock/status measurement beyond I2S clock checks and register readback, no verified bit-perfect, no measured output or pop-free guarantee. Analog dynamic PCM, analog multi-rate switching, standalone production playback, adjustable filter controls, real decoding and real audio underrun recovery are subsequent work. No audio ISR changes from 0.09.5. 300 s stress remains optional, not newly verified.
