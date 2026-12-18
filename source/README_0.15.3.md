# MYYKernel Native 0.15.3 — high-rate WAV concurrent window lifecycle

Base: MYYKernel_Native_0_15_2_HiRes_Pipeline.zip, user-confirmed DIGITAL384 short-file playback.

## Device baseline (user log, not new 0.15.3 device test)

| Rate | Frames decoded / produced / retired | DATA_CRC | SLOT_CRC | Underrun / IRQ / CRC faults |
|---|---:|---|---|---|
| 352800 | 1764000 | bf01cedc | c1ebbe64 | 0 / 0 / 0 |
| 384000 | 1920000 | ad478d78 | 6729dc4d | 0 / 0 / 0 |

Both ended naturally. 1348 asynchronous requests started and completed, with zero errors. The 384 kHz test also reported `NATIVE AUDIO CONCURRENT ... RESULT=FAIL ERR=3 ... DMA_DELTA=7448 ... SCOPE=384K_WINDOW_59S_TARGET`. The original qualification required at least 87000 completed blocks and target block 88500 (approximately 59 s). The original routine treated any closed DMA window as a fault and did not let the workload exit normally in that case.

## Actual firmware change

- Core0 publishes the final validated 384 kHz stream outcome and completed block count as a single release/acquire atomic word. This happens after EOF/cancel integrity checks and restoration of the 48 kHz rate. A subsequent idle or new stream cannot overwrite the terminal event for this one-shot qualification.
- Core1 consumes the explicit EOF, cancellation or failure. It requests a voluntary worker exit, resumes the worker until `NT_DONE` (bounded stop attempts), checks stack and exit state, then calls the existing `nt_reap` to clear architecture references. No live/unreaped qualification stack is handed to the post-suite thread probe. The fault path is not falsely marked reaped.
- Short EOF -> `RESULT=SKIP REASON=SHORT_EOF ERR=0`; user cancellation -> `RESULT=SKIP REASON=CANCEL ERR=0`. A stream fault, unexplained disappearance, counter regression or detected timeout/stall remains `FAIL`. EOF with enough progress still requires all original full workload checks to pass.
- Full qualification is still 88500 blocks, at least 87000 block delta, at least 64 forced slices, actual computation, stack guard and exit checks, and PIE when enabled. The short-mode 64-slice configuration is also retained. `SKIP` does NOT count as 59-second qualification. Extremely short streams ending before Core1 starts show `SKIP` with no worker to reap (`REAPED=0`).
- This is a one-shot qualification per boot, not a new background stress service for every song. Reboot before each independent long qualification. Real fault outcomes are not converted to success.
- The existing 128 KiB eight-window high-rate storage pipeline, 32 x 256 frame PCM pool, DMA ISR, DAC, PPA, SDHOST, PCM packing/CRC and partitions are unchanged. Fragmented high-rate WAV is still unsupported by the new cache-only path; high-rate FLAC, 32-bit sample admission, analog high-rate qualification and measured power/CPU remain future work.

## Build and flash

Exactly the 0.15.2 flags in `README_0.15.2.md`; use DIGITAL384 (`MYY_SOURCE_ANALOG=OFF`, `MYY_SOURCE_ANALOG_HIGH=OFF`, `MYY_PERSIST_FLASH=OFF`) for the following tests. Keep asynchronous probe/play ON. PLAYER uses analog ON, persistence ON, HIGH OFF. ESP-IDF 6.1.1 / GCC 15.2.0 incremental builds for both passed. Partition table SHA256 is unchanged: `02b6d2b3257001da7886a312e91190a82892817847a5c7e1fb95e1b6e661070d`. App-only offset 0x10000; do not erase Flash or overwrite myy_store. Source archive contains no app/bootloader binaries. Build logs were generated using the prior local build directory (0.15.2 path), after copying the exact 0.15.3 firmware source edits into it.

## Device qualification

1. Boot the 0.15.3 DIGITAL384 build; verify the banner `MYYK 0.15.3 S31 high-rate WAV concurrent window lifecycle qualification RF off`, PPA/SD/UI. Play the original 5 s 352800 and 384000 WAV files to natural EOF. Expect the baseline CRCs and no faults, plus `NATIVE AUDIO CONCURRENT ... RESULT=SKIP ... REASON=SHORT_EOF END=1 REAPED=1` after the first 384k window if the worker started. If reporting is delayed, continue capture for a few seconds. Do not infer full concurrent PASS from SKIP.
2. Generate the deterministic 62 s DIGITAL-ONLY test on PC or Termux with Python 3 (no additional dependencies):

   ```sh
   python tools/make_hires_stress_wav.py --rate 384000 --seconds 62
   ```

   Copies are approximately 143 MB, and the generator also emits a JSON expected-CRC manifest. Place the WAV on a contiguous extent on the card without deleting existing files. If the log reports `HIRES PIPE ENABLED=0`, the eight-window path was not exercised. Do not format the card just to force contiguity; use a backed-up test card if needed.
3. Reboot before selecting the long 384 kHz file (the first 384 kHz window must be the long one). Capture at least 75 s of logs including EOF; use digital mode and leave the analog protection in place. Require all frames and both CRCs, no underrun/IRQ/CRC failures, `HIRES PIPE RESULT=EOF`, `CACHE_ONLY=1`, `NATIVE AUDIO CONCURRENT ... RESULT=PASS ERR=0 ... REASON=TARGET REAPED=1` and DMA delta >=87000. Record actual measured DMA pace and maximum producer/poll gap. If the concurrent test started too late, a SKIP is not a long-test PASS.

   Expected for the exact generated default test:

   - 384000 Hz, 24-bit stereo, 62 s, 23,808,000 valid frames, 142,848,000 PCM bytes.
   - DATA_CRC `2fa36385`, SLOT_CRC `a9d673b1`.
   - `DECODED=PRODUCED=RETIRED=23808000`, `UNDERRUN=0`, `CRC_ERR=0`, `IRQ_FAULT=0`.

4. On separate boots, stop or seek during 384 kHz playback; cancellation is SKIP, not PASS. Confirm ordinary PLAYER playback/seek/pause too. No analog listening test is implied by digital CRC.

## Reproducible host checks

- `sh tests/check_hires_pipeline.sh` (generated short fixtures) or pass the two original WAV paths; `sh tests/check_hires_pipeline.sh --long` (60 s + 13 samples, actual planner and decoder/packer, synthetic transfer schedule). All passed. Host simulation does not execute real DMA/IRQ or establish physical throughput.
- Native lifecycle mock command: for `long` in 0 and 1, compile `tests/test_resident_preempt_mock.c` with `-DMYY_NATIVE_AUDIO_LONG=$long -DMYY_TEST_NATIVE_BACKEND -DNT_HOST -D_XOPEN_SOURCE=700 -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31`, linking `kernel/thread.c kernel/service_sync.c kernel/arena.c`; execute. Actual runtime code, simulated timer/PIE, not target execution. Explicit short EOF, cancel, fault, close during simulated IRQ slice, no-observed-window, counter/liveness, resource reap and original full target tests passed.
- `sh tests/check_resident_preempt.sh`, `sh tests/check_hires150.sh`, `sh tests/check_wav_integration.sh`, `sh tests/check_playback_ahead.sh`, `sh tests/check_source_restart.sh` passed. Two older fixtures needed declaration-only updates for the 0.15.2 high-rate interfaces (not production behavior changes); the low-rate restart fixture asserts if high-rate prefill is reached. Initial fixture failure log retained for restart.
- Actual build, image-info and persistence audit evidence in `evidence_0.15.3/`. No full historical regression or new physical 0.15.3 test has been performed.
