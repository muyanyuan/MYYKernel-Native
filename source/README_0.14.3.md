# 0.14.3 — guarded continuous FLAC qualification

Baseline: user device-boot-qualified 0.14.2. This release adds same-spec native FLAC to the actual continuous path. WAV and MP3 retain their existing behavior. This is not a claim of wire-level gaplessness.

## Scope
- Normal player, analog 32/44.1/48 kHz, 16/24-bit, mono/stereo, same rate/channels/bits/align on both tracks. ORDER/LOOP/SHUFFLE; one pending DMA boundary, repeat allowed after UI acknowledgement and CRC retirement.
- Private candidate `flac_decoder` plus 2x4096 int32 sample planes in PSRAM. Parse STREAMINFO and metadata using a temporary read-only cached handle, then verify complete first frame CRC8/CRC16 into the private planes. The active decoder, MD5, compressed input and live handle are untouched. The reader is capped at 32 calls and 16384 requested bytes. The first decoded block must be >=256 samples; max_block <=4096; reject a file whose first block is its entire PCM. A target-cycle post-check rejects preparation exceeding 6,400,000 cycles (~20 ms at 320 MHz); this is NOT a hard preemptive deadline. Preparation is attempted only at full PCM reserve and existing 250 ms rate limit. Real timing is unverified.
- EOF handoff requires previous raw decoder and sample position to agree, and previous per-track MD5 status to be complete, absent, or explicitly skipped after indexed seek. Reopen successor handle, release old handle, copy verified decoder snapshot and planes into active storage, preserve unread compressed input, bind reader to the active source and seed next-track MD5 with exactly the already queued head. Subsequent reads continue the same frame and digest. CRC and sample/accounting paths remain intact. This does not predecode the entire next track.
- Missing prefix (including large metadata, picture or fragmented/cache boundary cases), spec mismatch, short or oversize block, bad frame, missed budget or ownership mismatch falls back to normal switching. The existing ahead coordinator still prioritizes the live file; no extra blocking SD read is added by candidate preparation. A later bad frame or whole-file MD5 mismatch still fails playback using original semantics. A first-frame CRC is not a whole-file guarantee.
- No change to PPA, low-level SD, I2S ISR, DAC driver, partitions, or persistence. Cross-format continuity, high-rate continuity, and MP3 trim + continuous handoff are NOT implemented in this version. Keep `MYY_MP3_GAPLESS_TRIM=OFF` for existing MP3 continuous playback.

## Build
ESP-IDF 6.1.1, GCC 15.2.0. See normal flags in README.md; `-DMYY_FLAC_CONTINUOUS=ON` (normal-player default; requires WAV continuous infrastructure). OFF keeps ordinary FLAC switching. Both were built incrementally with the previously validated SDK/toolchain and identical source files. Build artifacts not included. Existing factory partition at 0x10000 and persistence at 0x310000 are unchanged.

## Device qualification
Use a low volume/dummy load first. Boot and verify existing self-tests. Test five native FLAC tracks of the same spec with a small first-frame prefix (e.g. `flac --no-padding --no-seektable --blocksize=4096`), each long enough for prep; try ORDER and SHUFFLE. Test cancellation, pause, seek and mismatched rate fallback. Check:
```
MYYK 0.14.3 S31 guarded continuous FLAC qualification RF off
MYYK FLAC CONTINUOUS BUILD=ON MODE=ORDER_LOOP_SHUFFLE PENDING_BOUNDARIES=1 REPEAT=ON MAX_BLOCK=4096 CACHE_ONLY=1 FRAME_CRC=REQUIRED WIRE=UNVERIFIED
MYYK CROSS FLAC READY INDEX=... RATE=44100 FRAMES=256 CACHE_ONLY=1 FRAME_CRC=PASS
MYYK CROSS FLAC DMA BOUNDARY INDEX=... GEN=... I2S_RESTART=0 DAC_RESTART=0 BOUNDARIES=1 SCOPE=DMA_BLOCK_COMPLETE
MYYK CROSS FLAC ACCOUNT PREV=... CURRENT=... TOTAL=... RETIRED=... RESULT=PASS BOUNDARIES=... SCOPE=DMA_CRC_SESSION
MYYK FLAC INTEGRITY FRAME_CRC=REQUIRED MD5=PASS ...
```
BOUNDARIES should increase on subsequent qualified transitions. On completed session TOTAL=RETIRED, sample FAULT=0, CRC_ERR=0, UNDERRUN=0, IRQ_FAULT=0. MD5=ABSENT or SKIPPED_SEEK may be expected for those inputs. Check real output and latency, not merely the boot logs. Host test exercises actual extracted PCM production functions and production storage/decoder code using memory-backed storage, but cache priming, DMA and UI events are simulated. No measured device-side continuous playback is claimed.
