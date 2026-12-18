# MYYKernel Native 0.12.5 — compact catalog and paged track selection

## Build and run
This is a self-contained source update from 0.12.4. The user-provided prepared CC0 minimp3 header is bundled, including its upstream hash record. No download is required. Import this entire ZIP into MYY Bin Builder, clean the previous build, and use the same S31 ESP-IDF environment.

**Normal player (experimental, recommended first with digital-only output):**
```
-DMYY_NORMAL_PLAYER=ON
-DMYY_MP3_PLAYER=ON
-DMYY_SOURCE_ANALOG=OFF
-DMYY_SOURCE_ANALOG_HIGH=OFF
```
Normal mode retains initial hardware checks, DAC preparation, I2S multi-rate / short soak, independent SD block double reads, 4-bit chained DMA qualification against 32 reference sectors starting at LBA0, and filesystem mount. It skips the long audio suite, full-file reference benchmark, automatic UI stress transitions, and post-suite thread/PIE tests. It does not require a diagnostic reference song or MYYPLAY marker. A rate that failed short I2S qualification is not admitted. Normal-mode readiness is not full-suite PASS. RF remains off. No automatic playback at boot; wait for library scan completion, then open MUSIC and tap PLAY.

**Optional guarded analog output:** `-DMYY_SOURCE_ANALOG=ON` enables only 32/44.1/48 kHz by default, from -53 dB, cap -44 dB. `-DMYY_SOURCE_ANALOG_HIGH=ON` is separate, experimental authorization for high-rate analog; keep OFF until lower rates physically qualified. Use a dummy load first. Software DAC register and PCM logs do not verify real sound, wire, transient, amplitude or DC. WAV48k control flow was verified on 0.12.3, but no physical measurement was provided. Digital output mode remains silent. Each song restarts at the safe initial volume. DAC open/close and volume sequences remain synchronous with PCM checkpoints; they are NOT nonblocking. Measured durations are now separated in logs.

**Original diagnostic mode:** `-DMYY_NORMAL_PLAYER=OFF` (default) keeps original long test suite and MYYPLAY.WAV/FLAC/MP3 marker path. Only one root marker for a given test. Preserve the previous storage reference file. All existing diagnostic source files and tests remain. MP3 defaults ON when header is present; explicit ON is recommended when upgrading old CMake cache. No normal-mode flag is silently inferred from the library files.

## Local library and controls
- Read-only DFS in filesystem directory order, FAT32/exFAT, Unicode entry names retained. Supported suffixes: WAV, FLAC, MP3, case insensitive; skips empty files and other types. The parser checks supported format on open, so catalog inclusion alone does not guarantee a playable stream.
- 16384 tracks, 16 levels including root, 262144 returned directory entries. Exact filesystem locators are stored in compact fixed records; original NUL-terminated UTF-8 names use a bounded 2 MiB pool, not 766 bytes per entry. Actual maximum depends on filename lengths; limit reason 1=tracks, 2=name pool, 3=entry budget, 4=depth/cycle skip. Catalog about 2.51 MiB PSRAM (host sizeof 2631864, target linker not measured); it is statically reserved, not heap allocated. Scan advances one fs_next per foreground iteration and finishes before playback. No persistent database or hotplug. No SD writes.
- MUSIC panel keeps original viewport, glass, transition, gestures and render mailbox. Tap LIST (upper right of MUSIC) to show three entries; vertical swipes change page, tap/drag right rail to jump across the library, tap a row to select and start playback. Back/right swipe returns to MUSIC. Only visible row previews are copied through the render mailbox. The current bitmap font does not have CJK glyphs; non-ASCII codepoints appear as ?, names truncated to 24 display characters. Full UTF-8 names and selected indexes are printed over serial and retained for exact file opening. No new font assets. Progress is derived from verified valid retired PCM frames (2% UI increments); display-only, not a seek bar. Search, sorting, full-screen list, metadata, art and lyrics are not implemented.
- Tap left PREV, center PLAY (toggles pause/resume if active), right NEXT. Tap controls after catalog scan. Manual prev/next wraps. Successful EOF advances to next entry; last track stops. Failure/cancel does not auto-advance. Switch requests are processed at the root after UI/audio scheduling, not in ISR. No restart after failed shutdown of previous track.
- Awake: short up/down analog volume, long down pause/resume. Asleep: short up play/pause, short down next, long down stop. Both keys screen toggle, long up existing shutdown. No automatic resume after reboot.
- Initial opening MP3 performs full compressed-frame scan (up to 32 MiB) before playback, so UI may stall while opening long MP3s. No gapless, seek, MPEG2/2.5, or complex FLAC realtime guarantee. The original 32-block PCM pool and decoder algorithms are preserved.

## Expected serial logs for normal mode (not hardware results)
```
MYYK 0.12.5 S31 compact music index and paged selection RF off
MYYK MP3 BUILD=ON BACKEND=MINIMP3 PCM_BITS=24 GAPLESS=OFF
MYYK STORAGE NORMAL RESULT=PASS QUAL=LBA0_32_DOUBLE_AND_MOUNT FULL_FILE=SKIP WRITE=0
MYYK NORMAL PLAYER RESULT=READY AUDIO_LONG_SUITE=SKIP THREAD_POST_SUITE=SKIP AUTO_PLAY=OFF
MYYK LIBRARY RESULT=PASS TRACKS=... VISITED=... LIMITED=0 SKIPPED=0 WRITE=0
MYYK LIBRARY INDEX TRACK_CAP=16384 NAME_USED=... NAME_CAP=2097152 INDEX_BYTES=... LIMIT_REASON=... DEPTH_CAP=16 VISIT_CAP=262144
MYYK LIBRARY SELECT INDEX=... TOTAL=... NAME=...
MYYK WAV/FLAC/MP3 START ...
MYYK WAV/FLAC/MP3 RESULT=PASS REASON=EOF ... CRC_ERR=0 UNDERRUN=0 IRQ_FAULT=0 RESTORE_48=1
MYYK SOURCE TIMING OPEN_US=... CLOSE_US=... VOLUME_MAX_US=... ACTIVE_POLL_GAP_US=... MODE=SYNC_PCM_CHECKPOINTS
```
Manual switch/stop can produce CANCEL REASON=REQUEST, not a test failure. Partial CRC at cancel is not full-file CRC. Verify next track starts only after prior source teardown. For deterministic first test, use a TF card with only the three earlier WAV/FLAC/MP3 low-rate test tracks in a nested folder, arbitrary names. The fixed marker is optional. Preserve a backup of actual music if changing test files.

## Verification boundary
Host tests + RV32 Clang object builds with declaration stubs; no complete S31 SDK/link/hardware in this environment. See TEST_RESULTS_0.12.5.txt. User 0.12.4 logs confirm normal startup and 512-entry scan, not playback/track switch. No 0.12.5 hardware results yet. No FreeRTOS, resampling, or additional PCM gain. MP3 uses the original float -> 24-bit path. See README_0.12.3.md for original diagnostic analog test instructions.
