# MYYKernel Native 0.13.2 — split-phase SD DMA qualification

Base: 0.13.1. Device supplied boot and idle logs confirm 718 cached tracks, nondefault track/position/mode restored, zero recursive startup visits, UI and touch alive. Playback throughput and actual 0.13.1 prefetch timing were not supplied.

## Build and test on S31
Use the same project entry and compiler parameters as 0.13.1:
```
-DMYY_NORMAL_PLAYER=ON
-DMYY_MP3_PLAYER=ON
-DMYY_SOURCE_ANALOG=ON
-DMYY_SOURCE_ANALOG_HIGH=OFF
-DMYY_PERSIST_FLASH=ON
-DMYY_SD_ASYNC_PROBE=ON
```
The last option defaults to the normal-player option on a fresh CMake cache. Set it OFF to skip the new hardware qualifier. Keep the previous partition table and do not erase myy_store. RF remains off. No SD writes are introduced. No change to output level/rate safety limits or decoder algorithms.

New startup banner:
`MYYK 0.13.2 S31 split phase SD DMA qualification RF off`

The normal-player boot qualifier runs after the existing read-only LBA0..31 qualification and before mounting. It reads one sector twice, then the qualified burst (4 or 32 sectors) twice and compares every byte against the existing independently qualified reference. Every asynchronous transfer must pass descriptor ownership, link, byte-count, idle, FIFO, response and error checks. Multi-block requests must also pass CMD13 ready-state validation before data publication. New example logs (illustrative, not measured):
```
MYYK SD ASYNC QUAL RESULT=PASS BLOCKS=1 READS=2 POLLS=... US=... MAX_POLL_US=... ERR=0 WRITE=0 SCOPE=BOOT_ONLY
MYYK SD ASYNC QUAL RESULT=PASS BLOCKS=32 READS=2 POLLS=... US=... MAX_POLL_US=... ERR=0 WRITE=0 SCOPE=BOOT_ONLY
```
If it fails, it reinitializes and reidentifies the card, reapplies the last qualified width and clock, and compares the original 32-sector reference again before allowing mount. Expect `MYYK SD ASYNC FALLBACK RESULT=PASS MODE=SYNC WRITE=0` or FAIL; failed fallback prevents mount. Please capture both qualifier lines (or failure/fallback), persistence load and playback logs. MAX_POLL_US is the maximum observed duration of one poll call, not end-to-end seek time; preparation can still take time for 16KiB prefill and final collection has its own copy. The cycle-clock conversion uses the existing 320 MHz assumption. The boot qualifier itself schedules polling synchronously, so this is not yet a runtime asynchronous file pipeline.

## New interface and safety boundaries
`sh_async_begin`, `sh_async_poll`, `sh_async_cancel`, `sh_async_finish` implement a single-owner cooperative raw SDHOST IDMAC request. No delay calls or blocking hardware wait loops in these functions. Time is caller-supplied monotonic modulo-32-bit microseconds. 100ms per short hardware wait, 500ms for data completion; caller must keep polling. Prepare and finish use bounded copies of up to 16KiB; this is not a hard real-time guarantee. No new DMA buffers. Legacy commands/clock/reset/width/stop cannot run while a split request owns the controller, including before result collection. Faults and conservative cancellation mark the card not ready, prohibit further commands until reset, and never publish partial output; caller must reset/reidentify before reuse. Failed reset means the board must force controller reset, not reuse its buffers. No cross-core/IRQ ownership, no simultaneous SD reads. Existing normal playback and filesystem still use the previous synchronous driver. The new interface is used only by boot qualification; actual asynchronous playback prefetch, gapless, dual-core decode, and high-rate analog qualification remain pending. Do not interpret simulated success as physical qualification.

## Validation
See TEST_RESULTS_0.13.2.txt. Actual host register-state mock and strict GCC/UBSan tests, legacy regression, actual resident qualifier with stub request backend (success/timeout/mismatch), RV32 storage objects for two typedef models, relevant cache/controller/persistence and actual decoder/publisher regressions. No full uninterrupted tests/run.sh, full ESP-IDF link, or physical device test. Test script now includes the async resident path. The existing SDK-specific hardware layer remains unchanged.
