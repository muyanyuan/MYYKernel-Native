# MYYKernel Native 0.09.1 — S31 native I2S1/AHB DMA digital qualification

Based on 0.09, whose DAC identity and safe-control readback passed on the user's actual device.
No changes to the DAC register sequence, PMU rails, panel, keys, or display AXI DMA.

## Probe
Core0 performs a single bounded digital probe after DAC preparation and before the desktop worker starts.
Uses register definitions from the supplied ESP-IDF 6.1 S31 SDK; no IDF I2S or GDMA driver and no FreeRTOS.
I2S1 master Philips stereo 32-bit slots, GPIO50 data, 51 WS, 52 BCLK; no external MCLK pin.
XTAL 40 MHz, divider 6+49/96, internal MCLK nominal 6.144 MHz, BCLK divisor 2, nominal BCLK 3.072 MHz and WS 48 kHz.
Clock division arithmetic matches the supplied SDK's S31 fractional coefficient procedure and original V4.2 audio.c settings.
AHB DMA TX channel 0, I2S1CH0 trigger 5, eight 12-byte descriptors, each representing 256 stereo frames (2048 bytes).
All descriptors point to the same immutable zero-filled SRAM block; no runtime refill, ownership writeback or dynamic allocation.
Poll EOF and descriptor sequence, raw DMA error status and physical GPIO51 rising edges for a nominal 120ms.
Rate estimate uses CPU cycles assuming 300MHz, and compares DMA EOF spacing and LRCLK edge spacing to 48kHz ±2%.
PASS requires at least 18 EOF, zero sequence errors, no DMA error and both pace estimates in range.
Stops and resets TX and the reserved AHB TX channel after measurement; pins return to GPIO low. No global DMA controller reset.
If DAC prepare fails, skip I2S. On probe failure continue desktop, still silent.
All analog output and ASP domains remain off; this is not playback or proof of serial bit order/bit-perfect PCM.
No I2S streaming while UI is active, no audio interrupt, no concurrent audio/video qualification, no measured jitter or analog validation.
Known limitation: GPIO polling may miss edges, or DMA EOF semantics may require additional board calibration; failure logs are diagnostic.
The 120ms interval and frequency estimate rely on assumed 300MHz mcycle, not an independently calibrated frequency counter.

## Build
cd ports/s31/idf_probe
idf.py set-target esp32s31
idf.py build
Flash the application at the same 0x10000 offset used by 0.09 only if the original partition layout is unchanged.

## Logs
MYYK I2S CONFIG XTAL=40000000 RATE=48000 BCLK=3072000 N=6 FRAC=49/96 DMA=AHB0 TRIG=5
MYYK I2S DMA EOF=... SEQERR=... RAW=... LINK=... CYCLES=...
MYYK I2S PACE DMA_HZ=... LR_HZ=... LR_EDGES=... RESULT=PASS/FAIL STOPPED=1 HP=OFF ASP=OFF
MYYK AUDIO prepared=1 i2s_qualified=... playback=0 HP=OFF ASP=OFF
The DMA DONE/EOF bits are not errors. Descriptor/FIFO/AHB response errors are tested with mask 0x74.
See TEST_RESULTS.txt for actual compile and host results; complete ESP-IDF link and hardware execution have not been performed.
