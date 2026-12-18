# 0.14.2 — shuffle and repeated continuous output qualification

Baseline: device boot-qualified 0.14.1. The actual WAV/MP3 continuous path now permits multiple boundaries per session. There is still at most one pending boundary: the UI must consume the previous DMA boundary notification, and the CRC-verified retired-track cursor must have reached the current source generation before another successor may be prepared or joined. Very short tracks or insufficient reserve/cache can therefore fall back to a normal restart. This does not promise seamless playback for every playlist.

- SHUFFLE (MODE=3) uses the same non-mutating automatic successor prediction as the normal EOF path. Preparation never changes the RNG or shuffle cursor. `media_poll` aligns the permutation cursor on `cross_take`, after DMA completion. Manual commands and mode changes invalidate a pending candidate using the existing path. The existing permutation is reused on wrap; ONE still uses normal replay. Invalid shuffle state cannot be offered for speculative cross-track playback.
- The ledger accumulates complete earlier tracks and retains the immediately previous track's frames, seek offset and duration. During a pending boundary, UI progress still belongs to the previous track. Cancel is valid if retirement is on the immediately previous or current generation with correct aggregate and local counts. A new boundary cannot overwrite the previous ledger until UI and retirement conditions both pass.
- While a DMA boundary is pending, prefetch may refill the current file but cannot select a successor from the stale visible track index. Existing current-file priority, 32-block pool, PCM packing, DAC/IRQ, PPA, SD low-level and persistence mechanisms remain unchanged.
- Same-format, same-rate, same-channel and same-bit-depth eligible PCM WAV or MPEG-1 MP3, 32/44.1/48 kHz, cache-only handoff. MP3 is 24-bit output from the existing minimp3 path. MP3 CBR and VBR fixture tests included. Codec padding is not trimmed on this continuous path. FLAC, rate/format mismatches, short/uncached/ineligible successors and ONE replay fall back. No change to high-rate analog qualification or RF OFF.

## Build
Use ESP-IDF 6.1.1 / GCC 15.2.0, normal-player flags from README.md. Keep MYY_MP3_GAPLESS_TRIM=OFF, MYY_WAV_CONTINUOUS=ON, MYY_MP3_CONTINUOUS=ON, MYY_MP3_NEXT_PRIME=ON. The MP3 OFF build preserves repeated WAV. Source only; no BIN included. Preserve partition at 0x310000.

## Device qualification
Use a low volume/dummy load as in earlier releases. Test normal boot first. Then play at least five compatible WAV or MP3 tracks naturally in ORDER and SHUFFLE, with enough time for prefix preparation. Inspect:
```
MYYK 0.14.2 S31 shuffle and repeated continuous qualification RF off
MYYK WAV CONTINUOUS BUILD=ON MODE=ORDER_LOOP_SHUFFLE PENDING_BOUNDARIES=1 REPEAT=ON ...
MYYK MP3 CONTINUOUS BUILD=ON MODE=ORDER_LOOP_SHUFFLE PENDING_BOUNDARIES=1 REPEAT=ON ...
MYYK CROSS MP3 READY INDEX=... RATE=... FRAMES=256 CACHE_ONLY=1 TRIM=OFF
MYYK CROSS MP3 DMA BOUNDARY INDEX=... GEN=... I2S_RESTART=0 DAC_RESTART=0 BOUNDARIES=1 SCOPE=DMA_BLOCK_COMPLETE
MYYK CROSS MP3 DMA BOUNDARY ... BOUNDARIES=2 ...
MYYK CROSS MP3 ACCOUNT PREV=... CURRENT=... TOTAL=... RETIRED=... RESULT=PASS BOUNDARIES=... SCOPE=DMA_CRC_SESSION
```
WAV has corresponding logs. PREV now means sum of earlier tracks in the session, not only the immediately previous track. On complete EOF, TOTAL=RETIRED; SOURCE ACCOUNT high fields are available for 64-bit counts. Test manual NEXT/PREV, pause/resume, seek, mode change, cancellation and incompatible sample rate. A CANCEL result on explicit stop is normal. A skipped/ordinary transition is allowed. Any nonzero CRC_ERR, UNDERRUN, IRQ_FAULT, or SAMPLE_ACCOUNT fault needs investigation. DMA block completion is not an analog output timestamp. Boot logs alone do not establish continuous playback or wire-level gaplessness.
