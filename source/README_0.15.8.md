# 0.15.8 — consolidated high-rate FLAC qualification candidate

Baseline: 0.15.7 (boot verified by user; real high-rate FLAC timing not yet available). This release combines decoder work, a substantially wider resident profile, and an offline batch qualification workflow. It is NOT an on-device qualification result.

## Changes
- Resident high-rate FLAC: equal STREAMINFO min/max block, 256–4608 samples, declared maximum compressed frame 1–32768 bytes, 16/24-bit mono/stereo, 88.2–384 kHz. Actual frames remain CRC checked, bounded, and fixed block size except the final frame. Admission is deliberately not universal; no 32-bit FLAC or unbounded frames. Legacy lower-rate path unchanged in admission behavior. Common 4096/4608 frames use existing PSRAM planes; <=1024 uses existing SRAM planes when enabled. No new PCM pool or SD DMA buffer.
- Fused Rice code when its unary terminator and remainder already reside in the current byte, guarded by available bits; general reader fallback preserves CRC and byte limit. Zero-width escape partitions fill zeros. Bounded narrow LPC dot product unrolled four taps; wide path remains; negative-shift scaling has explicit overflow guard. No changes to output precision/CRC/MD5.
- Decoder still processes an entire frame per call: larger frame scheduling and actual S31 decode throughput have not been proven. The host timing is noisy, not an assertion of target speedup. First attempted Rice path regressed tone performance, then guarded more tightly; logs retained.
- SDHOST, I2S ISR, DAC, thread scheduling, PCM pool size, flash partitions and analog output guard unchanged. Full 32-bit FLAC (including 33-bit stereo side channel), independent dual-core decode, >4608/variable blocks, unrestricted compressed-frame size, high-rate analog all remain future work.

## Build profiles
Use the same 0.15.7 options. DIGITAL384: MYY_SOURCE_ANALOG=OFF, MYY_SOURCE_ANALOG_HIGH=OFF, MYY_PERSIST_FLASH=OFF, MYY_SD_ASYNC_PROBE=ON, MYY_SD_ASYNC_PLAY=ON. PLAYER: ANALOG=ON, HIGH=OFF, PERSIST_FLASH=ON, async options ON. Keep original normal player, MP3, next prime, gapless trim, WAV/MP3/FLAC continuous and cross-format switches ON. No new CMake options. Existing persistence partition remains unchanged; do not erase the whole flash.
Actual incremental builds against IDF 6.1.1/GCC 15.2.0: DIGITAL384 464768 bytes, PLAYER 482688 bytes. Valid image checksum/hash and PLAYER persistence static audit; matching partition bytes with 0.15.7. Historical logs in earlier evidence directories are not results of this release.

## Batch qualification (one flash, one playlist)
On a computer with Python and Xiph `flac` installed, from project root:

```sh
python tools/make_hires_batch.py ./hires_batch
```

Generates seven numbered media files and JSON manifests (roughly several hundred MB); does not overwrite existing files. `--short-only` generates five 5-second cases. Copy **audio files only** to SD; keep the JSON on the host. Reboot DIGITAL384, play each numbered file in order to natural EOF, manually advance if needed. Capture a continuous serial log; don't seek or pause. If a case fails, still collect the remaining cases (restart the device if needed and concatenate captures in order). The long WAV first is intentional: it also allows the one-shot 59 s Core1 qualification to run before short tracks. Repeat the 62 s FLAC after fresh reboot if a dedicated FLAC concurrent qualification is desired.

```sh
python tools/check_hires_batch.py ./hires_batch/expected_batch.json serial.log
```

Offline ordered EOF/CRC check; checks format/spec, frames/retired, CRC, zero faults, 48 kHz restore, MD5 on FLAC, fixed block size and cache-only EOF. It does NOT control playback or validate wire-level output, power, concurrency qualification, unique file identity, or compression ratio. A missing/truncated/seek-only case is NOT VERIFIED; review all failures and timing manually even if subsequent retries pass. Use logs to review MIN_AHEAD, MAX_FRAME_US, AVG_FRAME_US, PACK/MD5 timing and HIRES PIPE waits. The full generated manifest is included under evidence_0.15.8; actual audio files are not packaged.

## Acceptance scope
- 102 independent FLAC vectors (UBSan), 46 resident playback scenarios (23 reference streams x contiguous/mapped), negative frame-bound cases, PCM32 mapping, indexed FLAC seek and 13 long MP3 Gapless cases (including 30 s) passed host tests.
- Seven-case batch generation passed; log auditor tested on synthetic records for complete, cancellation, CRC/fault, MD5 failure and truncation; no device playback claimed.
- Real S31 boot/playback and analog/wire measurement still pending for this candidate. Do not promote to stable until actual EOF/CRC and sustained decode timing pass.

## Development cadence
Group tightly coupled changes into larger module milestones with host regression and one batch device validation. Next audio milestone: full FLAC compatibility/precision, scheduling and power telemetry; then guarded analog qualification. USB, wireless, and UI integration can develop on separate branches without perturbing the audio baseline. Keep 0.15.3 as verified 24-bit WAV baseline; 0.15.5 has a successful 60.7 s PCM32 run stopped by seek, not an EOF qualification. Do not conflate startup PASS with playback PASS.
