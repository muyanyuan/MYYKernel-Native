# MYYKernel Native 0.09.7 — S31 Native HiFi PCM Engine (digital queue bring-up)

Based on 0.09.6. User's 0.09.6 device log: 9/9 digital IRQ tests PASS; 384kHz 60s 90000 blocks, 184320000 bytes, no SRAM errors or hang, ISR 263 permille, maximum ISR 56928 cycles; aggregate 541 render completions, 116 automatic transitions, 15 touch events, 2 keys; TE misses/late/overrun zero. Analog control slots 0 and 1 PASS, PDN_DONE=1, OUTPUT_MEASURED=NO; slot 2 only armed. No measured analog voltage, channel mapping or pop performance yet. Baseline results are not 0.09.7 device results.

## Changes

- 32 x 2048-byte aligned internal SRAM PCM pool (64 KiB; previous 16 KiB), 8 active DMA descriptors, 24 ahead. Foreground produces the deterministic mixed-width source, calculates CRC32, then publishes a sequence tag and ready counter. No source generation, CRC or per-word scan in EOF ISR. EOF ISR validates owner/descriptor/sequence and switches buffer pointer to an already prepared immutable block, then returns ownership to DMA. Retired buffers are verified by CRC32 before reuse; at stop verify remaining completed blocks. 32-bit monotonic indices with wrap-safe distance; no heap, no RTOS. No changes to UI, touch, display or DAC register code.
- New lossless 16/24/32-bit stereo packing helper for future decoder producer. It is model-tested, not yet a public integrated playback API. The existing digital test pattern exercises all 3 widths without gain, SRC, dither or rounding.
- If no new block is ready, do not recycle old PCM; fault 7 stops digital I2S and masks IRQ. CRC mismatch fault 5. Sequence-tag mismatch fault 8. No automatic restart. Existing DAC muted / HP and ASP off guards remain. These are digital-only tests, not analog underrun recovery.
- Default 9-rate suite unchanged. Optional 300s 384kHz test preserved. New optional negative test withholds foreground producer after startup to exercise fault 7. No new analog path enabled: existing 48kHz low-level manually confirmed tone remains independent, and analog arm is blocked if suite failed.

## Build and test

Use MYY Bin Builder existing ESP32-S31 / ESP-IDF 6.1 project, ports/s31/idf_probe. Default flags OFF except existing automatic UI stress ON. Clean/reconfigure when switching options; use `idf.py -DMYY_PCM_INJECT_STARVE=OFF -DMYY_AUDIO_LONG_SOAK=OFF build` for normal suite. Optional long test `idf.py -DMYY_PCM_INJECT_STARVE=OFF -DMYY_AUDIO_LONG_SOAK=ON build` expects mask 3ff, 300s 384kHz additional case. Optional *separate negative-test firmware* `idf.py -DMYY_PCM_INJECT_STARVE=ON -DMYY_AUDIO_LONG_SOAK=OFF build` should FAIL first case, REASON=PCM_UNDERRUN, FAULT=7, UNDERRUN=1; restore 48 if possible, do not arm analog. Rebuild normal firmware afterward. All digital tests with headphones disconnected.

Expected new log shape (not measured):
```
MYYK 0.09.7 S31 Native HiFi PCM Engine + queued EOF IRQ
MYYK STREAM START RATE=48000 SECONDS=15 CASE=1/9 MODE=EOF_IRQ_POOL DIGITAL_ONLY
MYYK PCM POOL BLOCKS=32 VERIFIED=... CRC_ERR=0 UNDERRUN=0 MIN_AHEAD=... PRODUCER_CALLS=... MAX_PRODUCER_CYCLES=... WIRE=UNVERIFIED
MYYK AUDIO SUITE RESULT=PASS PASS_MASK=1ff EXPECT=1ff
```
Check VERIFIED equals STREAM BLOCKS, CRC_ERR=0, UNDERRUN=0, FAULT=0, SRAM_ERR=0, HUNG=0, RESTORE_48=1 and min ready reserve. MIN_AHEAD is remaining prepared blocks not in the descriptor ring after a swap; zero is depleted reserve, not yet a failed swap. At 384kHz 24 spare blocks nominally cover 16ms; producer must refill before they run out. MAX_PRODUCER_CYCLES measures wall cycles including preemptions, not exclusive producer CPU. Compare ISR occupancy against 263 permille baseline; CPU reduction and memory/descriptor behavior must be measured on S31. Total CPU may not fall by the same amount because work is moved into foreground.

## Limitations / analog safety

No S31 SDK/toolchain in this environment: no full IDF compile, link-map SRAM placement check, physical DMA pointer swap validation or hardware tests. CRC is SRAM payload integrity, not physical I2S wire bit-perfect; it does not detect a wrong data generator or wrong serial formatting. The host model tests do not emulate DMA prefetch, cache or hardware interrupts. Existing analog tone path retained exactly from 0.09.6; see README_0.09.6.md for bench procedure. Complete slot 2 and measure 1kHz voltage, DC, channel mapping and start/stop transients with dummy load and suitable instrumentation before allowing arbitrary dynamic analog output. No new analog rate switching, DAC filter/volume features or full media playback. No headphones for digital tests or unmeasured analog bench tests. Never output digital-only deterministic stress pattern to analog.
