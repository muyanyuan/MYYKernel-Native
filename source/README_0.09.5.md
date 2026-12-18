# MYYKernel Native 0.09.5 — S31 Native EOF IRQ Audio Service

Development candidate based on the user-verified 0.09.4 source. No FreeRTOS audio task, no SDK I2S/GDMA driver. Existing boot probes, pin configuration, DAC safe states, core1 renderer, TE timing, desktop geometry, touch and key models retained. The desktop loop now supervises the native interrupt service instead of refilling PCM itself. This is a digital-only deterministic test service, not a complete resident kernel scheduler or music player.

## New architecture
- AHB PDMA TX channel 0 EOF/error interrupt routed to Core0 CLIC line 20 (boot timer/IPI use 18/19). Saves/restores local route, CLIC settings and MIE. Only the service owns AHB TX channel 0; no global DMA resets. Hardware routing must be verified against the actual SDK and device.
- ISR acknowledges EOF/DONE before scanning the 8 x 2048-byte ring, uses descriptor writeback ownership (not IRQ count), validates returned descriptor metadata and the previous PCM pattern, then fills the next deterministic PCM block and fences before returning ownership. No ROM logging, I2C, timebase snapshots, heap or floating point in the ISR. Core0 foreground handles error/timeout, clock selection, case sequencing, restoration and reporting. Core1 display remains independent.
- On errors, stop digital TX and disable the interrupt, then reset the reserved channel from foreground; do not automatically resume an unqualified stream. On completion or cancellation, stop and restore DAC rate to 48kHz. DAC HP/ASP remain disabled for the entire dynamic test. The existing bounded TEST TONE remains available; requesting it cancels the suite first.
- Deadline: four descriptor durations without returned ownership (rate dependent). Interrupt execution time, gap, IRQ count, empty IRQs, worst pending count, fault code, ISR CPU permille and rate restore logged. ISR CPU permille is approximate, excludes trap entry/exit overhead and does not measure total core load. 64-bit accumulated reference ticks and cycle count handle 300s without 32-bit wrap truncation.
- Auto UI stress opens/closes the existing SETUP screen at idle, without changing settings or layout. Physical touch/key activity suspends the synthetic transition for 2s. Synthetic transitions are counted separately. Disable with MYY_AUDIO_AUTO_UI=OFF for manual-only verification.

## Cases (automatic after desktop online)
48k 15s, 32k/44.1k/88.2k/96k/176.4k/192k/352.8k each 5s, 384k 60s. Total 110s plus configuration time. Optional extra 384k 300s. Stop on first failed case. APLL used only for high rates and released on stop. Headphones disconnected during qualification; random digital test pattern is not music.

## Build with the existing S31 ESP-IDF environment
```
cd ports/s31/idf_probe
idf.py set-target esp32s31
idf.py build
# Optional extra 300s stress test, or manual-only UI:
# idf.py -D MYY_AUDIO_LONG_SOAK=ON -D MYY_AUDIO_AUTO_UI=OFF build
```
Use the existing MYY Bin Builder/compatible bootloader and partition layout. No prebuilt BIN included. See previous README_0.09.4.md for legacy app-only flash command; use your verified flashing workflow. Existing 0.09.4 should be kept as rollback baseline.

## Capture log
Expected format only, NOT new hardware results:
```
MYYK 0.09.5 S31 native EOF IRQ audio service + multirate soak
MYYK STREAM START RATE=48000 SECONDS=15 CASE=1/9 MODE=EOF_IRQ DIGITAL_ONLY
MYYK STREAM RESULT=PASS REASON=DURATION RATE=48000 MS=... BLOCKS=... BYTES=... RAW=... SRAM_ERR=0 HUNG=0 MAX_PENDING=... HP=OFF ASP=OFF
MYYK AUDIO IRQ COUNT=... EMPTY=... FAULT=0 MAX_GAP_CYCLES=... MAX_ISR_CYCLES=... ISR_CPU_PERMILLE=... RESTORE_48=1
...
MYYK AUDIO SUITE RESULT=PASS PASS_MASK=1ff EXPECT=1ff
MYYK STREAM CONCURRENT state=2 ... render_completed=... auto_transitions=...
```
Extended suite mask 3ff. For 384k/60s expect approximately 90000 blocks, for 384k/300s approximately 450000 blocks. Actual count evaluated using elapsed reference time (3 block tolerance). `RAW` normal DONE/EOF flags are permitted, error mask 0x74 must be zero. IRQ `FAULT`: 1 hardware/state, 2 near-empty ring, 3 owner/sequence, 4 descriptor metadata, 5 source corruption, 6 hardware error during refill. `NO_IRQ_WRITEBACK` means no owner-return progress by deadline. `PACE` indicates count/time mismatch or missing IRQ. `CANCEL` intentionally stops the whole suite. If a failure occurs, send logs from STREAM START through IRQ and SUITE RESULT; do not infer that the analog path works.

## Limits
Host regression suite and RV32 virt ELF build executed; no S31 SDK/toolchain in current environment, no full S31 firmware compilation/link, no QEMU runtime, no hardware test of 0.09.5. Native IRQ routing, owner timing at high rates, full interrupt ABI (including future FPU/SIMD workloads), ISR latency and stability remain to be validated. No physical I2S wire capture, Bit-perfect claim, analog-output validation, decoding, or automatic post-fault restart. See TEST_RESULTS.txt. The new code is a staged candidate; not a validated replacement for the previous working firmware.
