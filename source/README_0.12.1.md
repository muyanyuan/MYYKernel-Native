# MYYKernel Native 0.12.1 — native FLAC / WAV PCM source

Base: 0.12.0 hardware-qualified WAV digital PCM. Native/no FreeRTOS, read-only media. Original UI and existing diagnostic suites retained. FLAC decoder is original bounded integer code following RFC 9639, no external decoder library at runtime.

## Run
1. Keep the previous reference music file on the card. Remove any old root `MYYPLAY.WAV` before testing FLAC. Put exactly one explicit root `MYYPLAY.FLAC` (or `MYYPLAY.WAV` for the old path); first matching marker in the first 256 entries is used. No arbitrary music auto-selection.
2. Import this complete source ZIP into MYY Bin Builder and build with existing ESP32-S31 project. Capture logs until the source RESULT after storage, audio and preempt suites. No card formatting or writes needed.
3. Use the provided 48k/16-bit FLAC first, then 192k/24-bit FLAC (1024 samples/frame). Both are losslessly encoded from the previous diagnostic WAVs. Default digital-only; FLAC analog output remains disabled even if MYY_WAV_ANALOG=ON. Existing WAV 48k opt-in DAC low-level path is retained.
4. Compare DATA_CRC / SLOT_CRC, RETIRED=FRAMES, CRC_ERR=0 UNDERRUN=0 IRQ_FAULT=0 WAV_ERR=0. `MYYK FLAC INTEGRITY ... MD5=PASS` is expected for fixtures. STREAMINFO all-zero MD5 is logged ABSENT, not PASS. Frame CRC8 and CRC16 are always checked. `MAX_FRAME_US` measures full frame decode including reads at 320 MHz assumed clock. `MAX_BLOCK` is STREAMINFO maximum, `BLOCKS` is decoded FLAC frame count (not I2S blocks).
5. Independent reference on PC: install Xiph flac executable (on PATH), `python tools/check_flac_pcm.py X:/MYYPLAY.FLAC`. WAV checker remains unchanged. Reboot to select another file; pause/seek and library UI not connected yet.

## Supported and limits
- Native fLaC, STREAMINFO, bounded skipping of other metadata. 16/24-bit, mono/stereo, 32/44.1/48/88.2/96/176.4/192 kHz. Known nonzero total sample count <= UINT32_MAX. Max 16384 samples per FLAC frame, <=256 KiB compressed frame; metadata <=16 MiB and 128 blocks; bounded unary quotient <=1048576. Reject malformed headers, wrong sequence, invalid sizes, arithmetic overflow/out-of-range samples, CRC errors, short I/O or trailing data. No Ogg-FLAC, other rates/depths, multichannel, unknown total, ID3 prefix/trailer, metadata display, cuesheet or seeking. Not full FLAC format coverage.
- Constant/verbatim, fixed 0–4, LPC 1–32, Rice4/Rice5 partitioned residual and escape, wasted bits, independent/left-side/right-side/mid-side. Fixed/variable blocking code supported; test suite exercises common reference encoder streams (not exhaustive conformance suite).
- Verify complete frame CRC before releasing samples. Stream MD5 over native interleaved little-endian PCM if present; mismatch prevents final chunk publication and fails playback; earlier verified frames may already have played. No resampling, gain, dither or rounding. Mono duplication as existing WAV path.
- Additional static sample planes 128 KiB PSRAM; ~4.8 KiB additional internal state/input including 4 KiB compressed read buffer. Actual final linker map required. Same 16 KiB SD IDMAC, 64 KiB file cache and PCM DMA ring. Synchronous frame decode on Core0, no PIE/SIMD optimization or cross-core decode yet. Long/complex frames or SD delay may underrun; report fault rather than silent sample drop. First high-rate test uses 1024-sample frames. Actual S31 runtime throughput and physical I2S/analog wire remain unverified.
- `MYY_WAV_PLAYER=OFF` disables both file source paths. `MYY_WAV_ANALOG=ON` still applies only to explicit 48 kHz WAV. Existing storage flags retained.

## Expected (not hardware results)
```
MYYK 0.12.1 S31 native FLAC and WAV source PCM RF off
MYYK FLAC START NAME=MYYPLAY.FLAC RATE=192000 BITS=24 CH=2 FRAMES=1920031 ANALOG_REQUEST=0 MODE=SOURCE_PCM
MYYK FLAC RESULT=PASS REASON=EOF RATE=192000 BITS=24 CH=2 FRAMES=1920031 RETIRED=1920031 DATA_CRC=12885e08 SLOT_CRC=1097bd18 CRC_ERR=0 UNDERRUN=0 ... WIRE=UNVERIFIED
MYYK FLAC INTEGRITY FRAME_CRC=REQUIRED MD5=PASS BLOCKS=... MAX_BLOCK=1024 MAX_FRAME_US=...
```
48k fixture: FRAMES=192013 DATA_CRC=c8f40498 SLOT_CRC=1ecba9e5 MAX_BLOCK=4096.

## Validation
`sh tests/run.sh` includes the Xiph reference vectors when flac is available. Full host script exited 0. Final telemetry change reran actual PCM publisher, dual ABI RV32 integration and FLAC reference + exFAT tests with exit 0. Full S31 SDK not present; no actual target linking, no hardware decode or analog claim. See report.
