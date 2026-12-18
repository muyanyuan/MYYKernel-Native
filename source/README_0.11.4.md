# MYYKernel Native 0.11.4 — cooperative storage/audio overlap

Baseline: 0.11.3.1 (user's S31 log: resident 16 KiB chained IDMAC, 4-bit DIV=2, 64 KiB PSRAM cache, 4,622,276 bytes CRC ddd5d01e, 1,509,936 B/s wall, all audio/native suites passed). No changes to card clock qualification, register/DMA engine, file-system core, PCM/DAC/I2S, render algorithms or interrupt/scheduler implementation. Read-only; RF remains off. No FreeRTOS.

## New overlap qualification

- Default `MYY_SD_AUDIO_OVERLAP=ON` when resident storage and native preempt support are built. Qualify and mount the resident storage before audio starts, with the original independent CMD17 reference / clock fallback. Startup boot full-file double-read test remains intact.
- In the 384 kHz synthetic PCM suite only (DMA completion count + 1 between 1500 and 74999), run one entire reference file in the existing low-priority Core0 storage service. Card width/clock/burst unchanged. Core1 retains UI and native PIE worker. This tests actual TF reads overlapping audio DMA, not music decoding.
- While polling SDHOST, a Core0 foreground hook checks every approximately 100 us (32000 cycles) and runs the already-existing high-priority audio callback through `nr_post` / nested `nr_run`. No audio ISR entry, no SD recursion, no cross-hart ownership change. CRC processes at most 512 B between checkpoints. A separate count records dispatched audio callbacks in CMD17/18 data-wait phase with DTO clear at the preceding live status sample. Hook removed at every step exit. The scheduler accounts nested work as child wall time.
- Qualification fails on lost 384k window, progress regression, no progress, no actual data-wait audio checkpoints, per-step checkpoint gap >3 ms, storage/CRC error, or failure of the complete audio suite. A failed gap check does NOT stop servicing audio while the current SD command completes. On failure, close/invalidate storage and reset SD domain. Audio suite continues if it has not independently failed. Complete file and overlap logs are deferred until the audio suite has ended to avoid printing in the real-time storage step.
- This is cooperative polling, NOT an interrupt-driven asynchronous host or an independent background storage thread. UI/root return can still wait for a DMA transfer or a fault timeout; measured gap is within storage steps, not the entire UI or PCM scheduling gap. Existing SD wait iteration budgets remain; elapsed timeout may increase when nested service runs. No audio decoder, double-buffered streaming consumer, or actual headphone music playback yet. Next: validate overlap and its bandwidth, then WAV source at original rate (local <=24/192) and FLAC/MP3.

## Hardware log acceptance

`MYYK 0.11.4 S31 cooperative storage and audio overlap RF off`

Before audio suite: unchanged FS FULL and SD RESIDENT QUAL / READY. After `AUDIO SUITE RESULT=PASS`:

```
MYYK STORAGE RESIDENT RESULT=PASS ... BYTES=4622276 CRC32=ddd5d01e EXPECT=ddd5d01e ... WALL_BPS=... MAX_STEP_US=... SCOPE=CONCURRENT_384K
MYYK STORAGE AUDIO OVERLAP RESULT=PASS RATE=384000 DMA_FIRST=... DMA_LAST=... DMA_DELTA=... STEPS=... CHECKPOINTS=... DMA_WAIT_AUDIO=... MAX_STEP_GAP_US=... WINDOW_OK=1 WRITE=0 MODE=COOPERATIVE_WAIT PCM_SUITE=SEPARATE
MYYK STORAGE AUDIO CONCURRENT RESULT=PASS OVERLAP=PASS AUDIO_SUITE=PASS SCOPE=FULL_FILE_384K WRITE=0
```

The original PCM pool test still must show CRC_ERR=0, UNDERRUN=0, and the full native preempt suite and Core1 long window PASS. Compare file CRC with PC using tools/check_music_sample.py. Require positive DMA_DELTA and DMA_WAIT_AUDIO. MAX_STEP_GAP_US <=3000. WALL_BPS under load should be compared to 1,152,000 B/s for packed stereo 24/192, but is NOT itself a gate or proof of playback. An overlap pass covers the time the full file was being read, not the whole 59s window. Old 59s Core1 PIE stress remains unchanged.

Options: `-DMYY_SD_AUDIO_OVERLAP=OFF` restores original post-audio resident storage benchmark, `-DMYY_SD_RESIDENT=OFF` disables resident storage, `-DMYY_SD_PROBE=OFF` disables all SD tests. No need to format or modify the card. Use a clean build.

## Verification limits

See TEST_RESULTS.txt: host tests, RV32 object builds including both uint32_t typedef models, actual UI service suffix and SD wait adapter with hardware stubs. Full regression command hit execution time limit after boot FS fast probe PASS; tail rerun completed exit 0. No full Espressif GCC SDK or S31 hardware here; no target link, no real overlap measurements. Full source includes prior versions' documentation and test records.
