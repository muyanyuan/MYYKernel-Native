# MYYKernel Native 0.15.7 — bounded FLAC bitreader qualification

Baseline: 0.15.6. User supplied successful 0.15.6 boot self-tests only; no target FLAC playback timing yet. This is an incremental optimization/measurement candidate, not a hardware-qualified FLAC release.

## Changes

- Byte-aligned VERBATIM subframes with effective width 16 or 24 bits use bounded runs of complete samples in the existing 4096-byte private input buffer. Each run is limited by available bytes, remaining samples and the frame byte limit. Every consumed byte contributes to CRC16. At window boundaries, unaligned positions and other effective widths, use the original signed bit reader. Header CRC8, residual/LPC decoding, frame validation, final EOF and MD5 checks are retained.
- Stereo reconstruction and range checks use 32-bit arithmetic: admitted 16/24-bit samples and 25-bit side channel bound intermediate sums well inside int32. No 32-bit FLAC or 33-bit side-channel support. No change to PCM data or format gates.
- High-rate resident playback measures pack and MD5 update cycles independently, without serial logging on the producer hot path. At stream end `MYYK FLAC STAGE PERF PACK_SLICES=... PACK_MAX_US=... PACK_AVG_US=... MD5_SLICES=... MD5_MAX_US=... MD5_AVG_US=... SCOPE=RESIDENT_SLICES CLOCK_ASSUMED_MHZ=320`. Pack slices are individual portions of a FLAC frame; MD5 slices are PCM producer requests. MD5 finalization not included. Counts/cycles scoped to source open, not a CPU utilization measure. Timing conversion assumes 320 MHz as existing frame telemetry; preemption can be included. Existing MAX_FRAME_US/AVG_FRAME_US and SD session stats remain.
- No new large buffer, no changes to I2S ISR, SD driver, PPA, DAC, persistence layout or analog guard. Same 256/512/1024 fixed blocks and 8192-byte bound for the high-rate resident profile. No new high-rate cross-track support. No speculative dual-core decoder changes.

## Host verification and build

- `python tests/test_flac_vectors.py`: 102 independent encoded vectors, exact PCM and CRC/truncation/trailing rejection (UBSan), source MD5 checks.
- `sh tests/check_hires_flac_resident.sh`: 30 contiguous/mapped source cases, exact PCM/slots, MD5, no demand reads, invalid frame-bound rejection.
- `check_fast_flac.sh`, `check_flac_targeted.sh`, `check_pcm32_mapped.sh` completed successfully. Long MP3 gapless: 12 four-second cases logged as PASS; full script timed out before 30-second case completed, not claimed as complete regression.
- Host x86-64 decoder-only benchmark: 1-second 384 kHz 24-bit stereo noise (FLAC -0) and tone (FLAC -8), block 1024, 20 repetitions per invocation, three alternating old/new invocations. Median noise 0.182704 -> 0.176582 s (~3.4% decrease), tone 0.104361 -> 0.100464 s (~3.7% decrease). Identical checksums. Not a target performance guarantee. Initial generic bitreader experiment was slower on tone and was reverted; logs clearly marked. The optimized verbatim path remains. No timing claim for every stream.
- Actual incremental builds with supplied ESP-IDF v6.1.1 / GCC 15.2.0 using cached build tree and updated sources: DIGITAL384 462192 bytes; PLAYER 480112 bytes. Partition table byte-identical to 0.15.2 baseline and both profiles. Image information, SHA256, static persistence audit and logs under evidence_0.15.7. No binaries in release ZIP. Not all historical tests rerun. No new device measurements.

## Device tests

Same build flags as 0.15.6: DIGITAL384 analog OFF, high OFF, persist OFF, SD async probe/play ON. PLAYER analog ON, high OFF, persist ON. Do not erase myy_store. Test digital mode first. Existing 0.15.6 generated FLAC files can be reused.

```sh
python tools/make_hires_stress_flac.py --rate 192000 --seconds 5
python tools/make_hires_stress_flac.py --rate 384000 --seconds 5
python tools/make_hires_stress_flac.py --rate 384000 --seconds 62
```

First test 192k/5s, then 384k/5s. Repeat 384k/5s with `--compression 8` (if generator accepts the profile) to exercise a different decoder workload. Only after short files pass run 62s and capture at least 75s after reboot. Keep device in digital mode. Expected 384k/5s raw/slot CRC 8bfeaf86/d8b62050, 62s 2fa36385/a9d673b1. Exact sample counts 1920000 and 23808000. Verify MD5 PASS, UNDERRUN=0, IRQ_FAULT=0, CRC_ERR=0, natural EOF. Record FLAC INTEGRITY, FLAC STAGE PERF, HIRES PIPE RESULT, SD HIRES SESSION, SOURCE ACCOUNT. Use existing 32-bit WAV 62s for full EOF qualification. No new analog tests approved.
