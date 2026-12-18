# MYYKernel Native 0.13.3 — cooperative audio read-ahead

Base: 0.13.2, user device qualified single and 32-sector split-phase reads (30/360 us max driver poll, both PASS, no fallback), persistence and 718 track restore. New runtime mode is experimental and deliberately opt-in; no new vendor dependency. Retain the existing partition table and myy_store; do not erase the data partition.

## Build
-DMYY_NORMAL_PLAYER=ON
-DMYY_MP3_PLAYER=ON
-DMYY_SOURCE_ANALOG=ON
-DMYY_SOURCE_ANALOG_HIGH=OFF
-DMYY_PERSIST_FLASH=ON
-DMYY_SD_ASYNC_PROBE=ON
-DMYY_SD_ASYNC_PLAY=ON

Use the same S31 SDK; clean CMake configuration. Setting MYY_SD_ASYNC_PLAY=OFF restores synchronous playback (boot qualifier can remain enabled). Runtime admission requires both successful boot comparisons and normal-player mode. HIGH and RF remain off. First test with a dummy load, low level, known low-rate files.

## Implementation
- Two 16 KiB PSRAM physical read-ahead windows, separate from the 64 KiB resident LRU and two idle prefix windows. A=one current-track range; B=one next-track prefix range. This is not dual full decoder buffers. Existing hardware DMA bounce remains single-owner, one pending SD request. No DMA directly into PSRAM. The qualified transfer size is used (max 32 sectors).
- Plan from the live file position and validated contiguous extent or already traversed FAT cluster. Never walk a FAT chain or read directory entries speculatively. Restored track locators are used for next-track prefetch only after verified in the current mount; if unavailable, skip next-track prefetch. Predicted track is from existing playback order without advancing it. Same-track repeat does not prime a separate next track. Raw aligned cache lines may cover neighbor sectors as in normal fetch; still read-only and bounded by card capacity.
- Admit one request only with 30..32 queued PCM blocks, nonpaused active source, <=48 kHz, no prefix/EOF or hardware fault. Poll at root safe points and cap idle interval to 100 us while pending. If pending and 24..32 blocks are queued, the producer can defer; below that water level normal demand can join the pending transfer. No concurrent sync commands. Cache misses still use synchronous filesystem/decoder paths, so no hard realtime deadline guarantee. The driver itself has finite phase timeouts, but a demand join can still be slow enough to underrun.
- Completed and verified transfer publishes the physical cache line. No partial failed data published. Seek/stop/EOF drains an in-flight request after audio stop, rather than forcibly resetting the controller mid-command. Matching demand joins can copy completed data rather than reread. Nonmatching demand joins then uses the original sync path. If boot qualifier fails, original reset and qualified sync fallback retained. If a runtime request fails, invalidate storage handles and caches and stop playback; do not retry a faulted card or reset while live. Rebuild with MYY_SD_ASYNC_PLAY=OFF for synchronous rollback. Automatic runtime remount/recovery not implemented.
- PCM samples, decoder algorithms, sample rate, DAC volume/limits, Flash persistence format, partition, and UI layout unchanged. No SD writes. Existing guarded DAC close/reopen retained; no gapless, MP3 encoder-delay trim, independent decoder core, or high-rate analog changes.

## Device checks
Boot: `MYYK 0.13.3 S31 cooperative audio read ahead RF off` and the prior two SD ASYNC QUAL PASS lines, then `MYYK SD ASYNC PLAY ENABLED=1 WINDOWS=2 WINDOW_BYTES=16384 MODE=COOPERATIVE WRITE=0`. ENABLED=0 (when compiled with both flags) indicates sync boot fallback. Use known 44.1/48 kHz WAV/FLAC/MP3, allow idle catalog verification, play through at least two EOF transitions in ORDER or LOOP, manual next/prev, seek both ways, pause/resume, volume, shutdown/restart. End/switch report `MYYK SD ASYNC PLAY PERF ENABLED=... STARTED=... DONE=... NEXT=... DEFER=... DEMAND_JOIN=... HITS=... ERR=... MAX_POLL_US=... SCOPE=BOOT_COUNTERS WRITE=0`. NEXT counts next-prefix starts, DEFER counts producer deferrals, MAX_POLL_US now includes terminal copy. Counters cumulative, not throughput. STARTED/DONE positive and ERR=0, CRC_ERR/UNDERRUN/IRQ_FAULT=0 desired; HITS/NEXT depend on file layout and already cached data. Single-track loop may keep NEXT=0. Monitor actual gaps, sound and performance; no timing claim based on software mocks. Failure logs include SD ASYNC PLAY RESULT=FAIL; stop test, keep myy_store, use sync option or known 0.13.2 baseline. No high-rate or simultaneous RF qualification.

## Verification boundary
Targeted host/UBSan and RV32 declaration-only regression batches, not a full tests/run.sh nor a complete S31 SDK build/link. See TEST_RESULTS_0.13.3.txt for commands and raw logs. No hardware tests of runtime mode performed here.
