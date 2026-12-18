# 0.14.0 — guarded continuous PCM WAV qualification

Base: device boot-verified 0.13.9. This release adds a real live foreground
PCM handoff, not only an isolated splice simulation. Software validation
and ESP-IDF 6.1.1/GCC 15.2.0 incremental builds passed. Device boot, physical
playback, real-time margins and analog continuity are not yet measured.

## Scope and fallback

- Normal player, analog-active, 32/44.1/48 kHz PCM WAV (16/24 bit, mono/stereo),
  identical rate/channels/bit depth/alignment. ORDER or LOOP automatic EOF,
  different successor; only one handoff per playback session. The subsequent
  EOF uses normal teardown and restart. ONE, SHUFFLE, manual changes,
  MP3 and FLAC keep the earlier switch path. MP3 trim remains OFF by default.
- Successor header and the first 256 frames must be available from existing
  read-only caches. A temporary handle is opened and closed without backend
  I/O; parser is bounded to 24 cache reads. Copy the head into private storage.
  No synchronous speculative SD read, no extra DMA pool, no heap.
  Candidate selection is attempted only at full PCM reserve and >=250 ms apart.
  Existing current-track-first async prefetch can populate the successor line.
- At EOF, open and position a new WAV handle using metadata only. Append
  cached head samples to the final partial block, or start the head in the
  following block if the old track is aligned. Keep I2S DMA and DAC active.
  Later reads use the existing normal source path. No changes to the valid
  PCM slots, resampling, mixing, gain, clock, DMA ISR, or DAC registers.
- If candidate is missing, too short (<256 frames), malformed, mismatched,
  unavailable, offline, paused or a handle setup fails, keep the original
  safe stop/start path. Do not cross after a padded partial block. A fault
  after successful handoff uses the existing protected stop path (no retry).
- UI and logical position remain with the old track until the descriptor
  containing the first new samples completes; this is DMA-block completion,
  not a physical DAC-wire timestamp. Session sample/CRC accounting covers both
  tracks. Explicit seek during an unannounced boundary stops/reopens the
  UI-selected entry; explicit stop/switch discards a late boundary notification.
  A mode change cannot retract already published samples. Flash writes still
  use the existing idle-only policy. No new persistent format or partition.
- New static successor snapshot: 4440 bytes internal BSS in the linked ON build,
  plus small metadata. Existing 32-block PCM pool unchanged. Cache preparation
  and additional storage pressure have not been measured on the board.

## Build

Use README.md flags, ESP32-S31 and the existing partition table. Set
`-DMYY_WAV_CONTINUOUS=ON` explicitly for the new path (default ON in a fresh
normal-player config). `OFF` retains ordinary switching. Both built with
`MYY_MP3_GAPLESS_TRIM=OFF` and `MYY_SD_ASYNC_PLAY=ON`. No new dependencies.

## Hardware test

1. Keep HIGH=OFF. Initially use a dummy load or a low safe listening level.
   Verify normal startup and catalog restore. Do not erase myy_store.
2. Place two same-spec WAVs adjacent in actual catalog order. The optional
   tools/make_continuous_wav_test.py generates a low-level phase-continuous
   44.1 kHz stereo 24-bit pair with an intentionally nonaligned boundary.
   Directory traversal is filesystem order; verify adjacency in the UI.
   Choose ORDER or LOOP, not SHUFFLE, and play the first track from its start.
3. Let the first track finish without pressing NEXT. Capture these new logs:

```
MYYK 0.14.0 S31 guarded continuous WAV qualification RF off
MYYK WAV CONTINUOUS BUILD=ON MODE=ORDER_LOOP MAX_BOUNDARIES=1 RATE=32_44_48 CACHE_ONLY=1 WIRE=UNVERIFIED
MYYK CROSS WAV READY INDEX=... RATE=44100 FRAMES=256 CACHE_ONLY=1
MYYK CROSS WAV DMA BOUNDARY INDEX=... GEN=... I2S_RESTART=0 DAC_RESTART=0 SCOPE=DMA_BLOCK_COMPLETE
MYYK CROSS WAV ACCOUNT PREV=... CURRENT=... TOTAL=... RETIRED=... RESULT=PASS SCOPE=DMA_CRC_SESSION
```

These are expected log patterns, not hardware results. No DAC CLOSE/OPEN
should occur at the qualified boundary; the normal close occurs at the end
of the second track. `TOTAL=RETIRED` at natural EOF; check CRC_ERR, UNDERRUN,
IRQ_FAULT, WAV_ERR, SOURCE ACCOUNT FAULT, and SD ASYNC PLAY PERF. If READY
is absent, an ordinary switch is expected. If the boundary is audible or
playback fails, record the full log and use MYY_WAV_CONTINUOUS=OFF.
Test mismatched rates, manual next, stop, pause, seek and a complete MP3
track separately. For a real analog continuity measurement use a suitable
capture device, not just UART status. No high-rate extension in this build.
