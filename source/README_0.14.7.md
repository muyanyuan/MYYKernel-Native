# MYYKernel Native 0.14.7 — incremental long MP3 Gapless

Baseline: 0.14.6 (device boot log passed, with trim enabled). This is an
experimental cache-only extension to its guarded continuous handoff, not a
claim of verified physical analog output.

## Build
Use ESP-IDF v6.1.1, GCC 15.2.0 and the existing S31 build configuration.
For the new path set `-DMYY_MP3_GAPLESS_TRIM=ON`, together with
`-DMYY_NORMAL_PLAYER=ON -DMYY_MP3_PLAYER=ON -DMYY_MP3_NEXT_PRIME=ON
-DMYY_MP3_CONTINUOUS=ON -DMYY_CROSS_FORMAT=ON -DMYY_WAV_CONTINUOUS=ON
-DMYY_FLAC_CONTINUOUS=ON -DMYY_SOURCE_ANALOG=ON -DMYY_SOURCE_ANALOG_HIGH=OFF
-DMYY_PERSIST_FLASH=ON -DMYY_SD_ASYNC_PROBE=ON -DMYY_SD_ASYNC_PLAY=ON`.
Default trim remains OFF as in 0.14.6. Factory/app and myy_store partitions
are unchanged. No image files are delivered.

## Scope
- Short tagged MP3 <= 16384 bytes retains previous verified path.
- Tagged contiguous MP3 above 16384 bytes can be verified incrementally up to
  the existing 32 MiB MP3 scan cap. No full-file RAM copy.
- Verify each primed compressed frame against resident storage, then scan
  physical MPEG frame headers, count and sparse offsets to EOF (or ID3v1).
  This validates framing/count, not the compressed payload of every frame.
- Each offer examines at most 32 new headers and at most 8 prefix slices;
  resume at the precise missing offset. The current playback's existing
  full PCM reserve admission remains required. A pending offer may run
  every 25 ms rather than the ordinary 250 ms offer interval.
- Reuse the existing sparse index and 4-frame prefix arrays. Cache identity
  is bound to the live source handle and next candidate generation, with
  exact prefix verification. No persistent file fingerprint or cross-session
  index cache is implemented; storage assumed unchanged within the read-only
  mounted session. Cancel on invalid candidate/hold/format change.
- Fragmented files, incompatible specs, insufficient prefix/PCM headroom,
  rejected count and unfinished verification use the existing fallback.
  Same-rate/bit-depth/channel rules remain. No high-rate output changes.

## Device test
Boot with TRIM_BUILD=ON. Play suitable same-spec tracks (next file >16 KiB,
contiguous exFAT entry, Xing/Info + LAME tag) to natural EOF. Observe:
`MYYK CROSS MP3 LONG_SCAN RESULT=PASS FILE_BYTES=... HEADERS=... OFFERS=...
MISSES=... MAX_CYCLES=... CACHE_ONLY=1`, then `CROSS MP3 READY`,
`CROSS MP3 TRIM ACTIVE=1 VERIFIED=1` and the DMA boundary with
`I2S_RESTART=0 DAC_RESTART=0`. Also obtain source account, SD performance,
underrun and listening evidence. Boot alone is not a playback test.

## Evidence
See TEST_RESULTS_0.14.7.txt and actual logs. Historical logs from the baseline
are retained and are not results of this release.
