# MYYKernel Native 0.13.6 — multi-frame MP3 prefix qualification
Base: 0.13.5 device startup PASS (PPA, SD async qualification, 718-track flash catalog, UI). Sustained audio playback and speculative prime hits have not yet been confirmed on device.

## Changes
- Up to four MPEG-1 Layer III frames, 4608 samples/channel, decoded in an independent cache-only context, one frame per existing >=250 ms full-PCM-pool scheduling opportunity. The source uses the existing 16 KiB input windows; no extra synchronous SD backend reads. At 32/44.1/48 kHz four frames represent 144/104.49/96 ms. Partial prefixes are valid; cache misses do not fail playback. No guarantee of four admitted frames.
- Each slot contains exact compressed frame bytes, float samples, and full post-frame decoder state (including reservoir, overlap, QMF history). Starting from a decoder reset, adopt only a contiguous prefix of exact matches. On mismatch or abandonment discard remaining speculative slots; live decoder keeps the last verified state and resumes normal decoding. Foreground samples are copied to separate existing output scratch. Existing FPU gate covers the decode path.
- Linker symbol prime: 0x10f00 bytes (67.75 KiB) PSRAM; about 50.8 KiB additional external RAM vs three previous decoder/sample/compressed-frame arrays (alignment/metadata extra). Existing SRAM PCM pool is unchanged. No new DMA or IRQ path.
- Bounds-checked Xing/Info/LAME metadata extraction from the first cached frame. Recognizes known Xing flags and LAME signature, extracts count/delay/padding. This is an unverified hint only, no change to duration/seek/PCM and no support claim for non-LAME tags. Decoder delay accounting and verified EOF trim remain future work.
- I2S/DAC still use original guarded stop/restart at track boundaries; no cross-track DMA queue or true Gapless. PPA, SD, persistence and partition files unchanged. New image memory placement still requires hardware qualification.

## Build
Import complete ZIP, clean prior build cache, use ESP-IDF 6.1.1, GCC 15.2.0 and existing S31 configuration:
```
-DMYY_NORMAL_PLAYER=ON
-DMYY_MP3_PLAYER=ON
-DMYY_MP3_NEXT_PRIME=ON
-DMYY_SOURCE_ANALOG=ON
-DMYY_SOURCE_ANALOG_HIGH=OFF
-DMYY_PERSIST_FLASH=ON
-DMYY_SD_ASYNC_PROBE=ON
-DMYY_SD_ASYNC_PLAY=ON
```
For comparison disable MYY_MP3_NEXT_PRIME; metadata telemetry remains available. APP at 0x10000; retain myy_store at 0x310000; no full erase. Use dummy load/low volume initially.

## Hardware acceptance
1. Verify banner `MYYK 0.13.6 S31 multi-frame MP3 prefix qualification RF off`, PPA, SD qualification, saved catalog and UI.
2. Play consecutive locally supported 32/44.1/48 kHz MP3 files, ideally in ORDER mode, to natural EOF. Watch `MYYK NEXT MP3 PRIME RESULT=PASS FRAMES=4608 MPEG_FRAMES=4 US=... CACHE_ONLY=1` (partial counts 1..4 are expected). At end of the subsequent track inspect `MYYK NEXT MP3 PRIME REUSED=... SCOPE=SOURCE FRAME_MATCH=EXACT`; count 0..4 is expected depending on admission and match. No latency or runtime continuity guarantee.
3. Compare prime ON/OFF with manual skip, different selection, pause/resume, seeks, and repeated tracks. Save complete `SD ASYNC PLAY PERF`, `SOURCE PERF`, `CRC_ERR`, `UNDERRUN`, `IRQ_FAULT`, `MAX_POLL_GAP_US`, `MAX_PRODUCER_US` and prime timing.
4. For LAME-tagged files inspect `MYYK MP3 GAPLESS META=LAME_HINT XING_FRAMES=... DELAY=... PADDING=... TRIM=OFF COUNT=UNVERIFIED`. Absent/unsupported tags are normal.

## Host validation
Run `bash tests/check_next_mp3_prime.sh`, `bash tests/check_mp3_gapless_hint.sh`, `bash tests/check_fast_mp3.sh`, and `bash tests/check_real_mp3.sh` (requires host compiler, ffmpeg, lame for metadata tests). Actual target build and logs included; no compiled image distributed. No full-suite or physical device qualification claimed.
