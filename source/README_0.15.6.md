# MYYKernel Native 0.15.6 — guarded high-rate FLAC resident qualification

Baseline: 0.15.5 SD fast-phase candidate. User's target logs showed 32-bit/384 kHz WAV playback for 23,310,848 retired frames (~60.70 s), no underrun, CRC or IRQ faults, and SEEK cancellation (not complete EOF); service throughput 4,440,590 B/s, boot-span 2,673,729 B/s. 0.15.3 remains the prior 24-bit/384 kHz 62-second complete target qualification. This release has **no new target hardware playback result**.

## Changes

- FLAC parser accepts 352.8/384 kHz in addition to the existing rates, still 16/24-bit integer, mono/stereo. No 32-bit FLAC or 33-bit side-channel support is claimed.
- Guarded DIGITAL384 resident profile applies to 88.2, 96, 176.4, 192, 352.8, 384 kHz FLAC: STREAMINFO min/max block both 256, 512 or 1024; nonzero maximum compressed frame size <=8192 bytes. The decoder enforces the declared bound and full nonfinal block length. Final partial block is permitted. Existing <=192 kHz nonmatching FLAC retains legacy path; higher nonmatching rates are rejected before DMA start.
- Compressed file cursor tracks the decoder's input refill end, not the PCM cursor. Each PCM producer slice checks the compressed bound rounded to 4096-byte private refill windows before decoding; no sync-demand fallback while resident. A miss does not consume a PCM cursor or retire an old DMA block. CRC8/CRC16 and whole-stream MD5 verification remain; after seek MD5 is only claimed if the complete logical stream has been hashed. Stopped seek/preroll remains the existing synchronous/indexed path, not a new real-time qualification.
- Reuse the existing eight-window 128 KiB PSRAM cache, existing 16 KiB SD DMA bounce and 32 x 256-frame SRAM PCM pool. No SDHOST clock, I2S ISR, DAC driver, or partition layout changes. No high-rate analog unlock, no high-rate cross-track gapless change.
- Session telemetry for the resident high-rate WAV/FLAC path: successful fast-request byte count, request count, polls, average service time, service B/s and wall B/s. The window includes mapping/prefill/pause/drain and reports physical SD bytes (may include alignment/metadata); not an active-only media bitrate or CPU utilization measurement. Old boot counters remain. Fresh session snapshots exclude prior tracks.

## Build / flash

Same build flags as 0.15.5. For tests use DIGITAL384: `MYY_SOURCE_ANALOG=OFF`, `MYY_SOURCE_ANALOG_HIGH=OFF`, `MYY_PERSIST_FLASH=OFF`, `MYY_SD_ASYNC_PROBE=ON`, `MYY_SD_ASYNC_PLAY=ON`. PLAYER uses analog ON, high OFF, persist ON. Both built with supplied IDF 6.1.1 and GCC 15.2.0; app sizes 461152 and 479088 bytes respectively. Source package only; actual build logs, image-info and hashes in `evidence_0.15.6`. Keep the existing partition map; no full erase. Player persistence static audit passed.

## Host qualification

`sh tests/check_hires_flac_resident.sh`: 12 independently encoded noise vectors (six rates, two depths, stereo, 1 s + 13 frames); three 384 kHz mono tone vectors with compression level 8 and blocks 256/512/1024. Each contiguous and mapped exFAT (30 source-path cases total), exact PCM and I2S slots, MD5, no demand reads, injected cache miss without cursor change. Synthetic 3.5 ms SD service + a 20 ms outlier when there are enough requests. Missing, excessive and lying tiny frame size rejected. Also five-second generator media passed in both storage layouts. Host timing does not establish S31 decoder deadlines. Existing 102 FLAC vectors (UBSan), indexed seek, targeted FLAC successor, long MP3 gapless, WAV PCM32 mapped/FAT32 and hires pipeline, SD coordinator and telemetry snapshot tests passed. No new device seek/pause, target CPU load or analog measurement. Not every historical regression executed.

## Device tests (digital only)

1. Re-test existing 32-bit/384 kHz 62-second WAV to natural EOF: 23,808,000 frames, `DATA_CRC=ad138fe4 SLOT_CRC=ad138fe4`.
2. Install Xiph `flac` CLI on the computer or Termux, available in PATH. Generate deterministic 24-bit media with:

```sh
python tools/make_hires_stress_flac.py --rate 192000 --seconds 5
python tools/make_hires_stress_flac.py --rate 384000 --seconds 5
python tools/make_hires_stress_flac.py --rate 384000 --seconds 62
```

The generator validates STREAMINFO and independently verifies with `flac -t`. Uses the prior WAV deterministic PCM pattern. Optional `--compression 8` for heavier LPC workload after level 0 passes. JSON expected CRC/MD5 alongside FLAC. Real generated 384k/5s expected `DATA_CRC=8bfeaf86 SLOT_CRC=d8b62050` (1,920,000 frames), 62s `DATA_CRC=2fa36385 SLOT_CRC=a9d673b1` (23,808,000 frames). 62s FLAC generated and Xiph-tested, not run through the full target path. Copy test files to SD, do not use them as analog listening samples. Reboot before 62s 384k if a full one-shot Core1 stress test is desired, capture >=75s.

Watch:
- `MYYK 0.15.6 S31 guarded high-rate FLAC resident qualification RF off`
- `MYYK HIRES FLAC PROFILE=RESIDENT_SMALL_FRAME ...`
- `MYYK HIRES PIPE ENABLED=1 ...`
- `MYYK FLAC RESULT=PASS REASON=EOF ...` exact expected frames/CRC, zero `UNDERRUN CRC_ERR IRQ_FAULT`.
- `MYYK FLAC INTEGRITY FRAME_CRC=REQUIRED MD5=PASS ... MAX_FRAME_US=... AVG_FRAME_US=... PLANES=SRAM`
- `MYYK HIRES PIPE RESULT=EOF ... CACHE_WAITS=...`
- `MYYK SD HIRES SESSION ... SERVICE_BPS=... WALL_BPS=...`

At 384 kHz one 1024-sample frame spans ~2.667 ms; compare frame decode time and additional PCM packing/CRC/MD5 costs against that budget. A long frame or sustained CPU load can still starve despite sufficient SD bandwidth. If it fails, retain the WAV baseline and use frame/producer/poll/queue and per-session SD metrics to isolate CPU vs input starvation. No promise of arbitrary FLAC compatibility, RT performance, bit-perfect physical wire output or analog quality.
