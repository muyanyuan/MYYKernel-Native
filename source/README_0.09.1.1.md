# MYYKernel Native 0.09.1.1 — I2S independent XTAL timebase

User's 0.09.1 hardware log: EOF=21 SEQERR=0 RAW=0, DMA_HZ=45000 LR_HZ=44999, LR_EDGES=5400, CYCLES=36000029. The previous conversion hardcoded 300 MHz. Supplied S31 SDK describes CPLL at 320 MHz; 48000*300/320=45000 exactly. This is a hypothesis pending board measurement, not proof of the CPU frequency or divider.

## Change
Keep original XTAL/6+49/96 divider, I2S pin routing, DAC safe register configuration and immutable zero DMA ring unchanged. Do not tune the divider to compensate for an unverified measurement.
Use existing native bringup SYSTIMER unit0 after timer comparator tests have stopped and before Core1 desktop rendering starts. Check XTAL source, clock enable, counter enable and stall flags. Do not change global timer or clock registers. SDK files `components/esp_hw_support/port/esp32s31/systimer.c` and `components/esp_hal_systimer/esp32s31/include/hal/systimer_ll.h` confirm the fixed 2.5 divisor and 16 MHz tick rate.
Timestamp LR rising edges and DMA EOF with bounded snapshots, compare intervals with the 16MHz reference. Low-word wrap safe for this short interval. Run 120ms by reference ticks; a 64M mcycle escape bounds a stalled reference. A failed snapshot or invalid window cannot qualify I2S. Check final DMA raw errors before stopping.
Print observed CPU cycles per reference interval and raw clock divider/TX/CPU status registers. PASS requires valid reference window, >=18 EOF, zero sequence errors, no DMA errors, DMA pace within 2% of 48k and LR within 0.2%. This is a coarse qualification, not a calibrated audio-frequency or jitter measurement.

## Expected
MYYK 0.09.1.1 S31 I2S1 independent XTAL timebase qualification
MYYK I2S REG CLK=... DIV=... TX=... CPU_STATUS=...
MYYK I2S REF XTAL=40000000 TIMER_HZ=16000000 TICKS=... CPU_HZ=... VALID=1
MYYK I2S DMA EOF=... SEQERR=0 RAW=... LINK=... CYCLES=...
MYYK I2S PACE DMA_HZ=... LR_HZ=... LR_EDGES=... RESULT=PASS STOPPED=1 HP=OFF ASP=OFF
MYYK AUDIO prepared=1 i2s_qualified=1 playback=0 HP=OFF ASP=OFF

If the original error is due to a 320 MHz CPU, expect CPU_HZ near 320000000 and DMA/LR near 48000. A genuine 45000 Hz measurement still fails; do not enable analog output. If reference reports invalid, inspect timer and raw clock logs. Both probes share the board XTAL as reference, not an independent calibrated laboratory instrument. No PCM bit order, analog output, continuous audio, or jitter qualification.
Desktop/UI mcycle-based nominal timing has not been changed, pending real CPU frequency confirmation.

## Build
cd ports/s31/idf_probe
idf.py set-target esp32s31
idf.py build
Only flash at 0x10000 if the verified previous factory partition layout is unchanged. No bootloader or partition changes.
See TEST_RESULTS.txt for actual local results. Full ESP-IDF application link and hardware execution remain unverified.
