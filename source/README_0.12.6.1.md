# MYYKernel Native 0.12.6.1 — accessible player UI

## Build and run
This is a self-contained source update from 0.12.6. The user-provided prepared CC0 minimp3 header is bundled, including its upstream hash record. No download is required. Import this entire ZIP into MYY Bin Builder, clean the previous build, and use the same S31 ESP-IDF environment.

**Normal player (guarded low-rate analog qualification; use dummy load first):**
```
-DMYY_NORMAL_PLAYER=ON
-DMYY_MP3_PLAYER=ON
-DMYY_SOURCE_ANALOG=ON
-DMYY_SOURCE_ANALOG_HIGH=OFF
```
Normal mode retains initial hardware checks, DAC preparation, I2S multi-rate / short soak, independent SD block double reads, 4-bit chained DMA qualification against 32 reference sectors starting at LBA0, and filesystem mount. It skips the long audio suite, full-file reference benchmark, automatic UI stress transitions, and post-suite thread/PIE tests. It does not require a diagnostic reference song or MYYPLAY marker. A rate that failed short I2S qualification is not admitted. Normal-mode readiness is not full-suite PASS. RF remains off. No automatic playback at boot; wait for library scan completion, then open MUSIC and tap PLAY.

**Guarded analog output (normal mode fresh-cache default):** `-DMYY_SOURCE_ANALOG=ON` enables only 32/44.1/48 kHz by default, from -53 dB, cap -44 dB. `-DMYY_SOURCE_ANALOG_HIGH=ON` is separate, experimental authorization for high-rate analog; keep OFF until lower rates physically qualified. Use a dummy load first. Software DAC register and PCM logs do not verify real sound, wire, transient, amplitude or DC. WAV48k control flow was verified on 0.12.3, but no physical measurement was provided. Digital output mode remains silent. Explicit `-DMYY_SOURCE_ANALOG=OFF` remains supported. CMake preserves old cached values; clean or explicitly set ON. In normal listening mode, a high-rate track is now explicitly rejected when HIGH=OFF, not silently played as digital-only. Diagnostic mode and explicitly digital normal mode remain available. Each song restarts at the safe initial volume. DAC open/close retain their guarded silent transitions. Volume requests no longer hold PCM; short synchronous I2C transactions run only with sufficient PCM queued and live DMA IRQs. Hardware timing is not yet measured.

**Original diagnostic mode:** `-DMYY_NORMAL_PLAYER=OFF` (default) keeps original long test suite and MYYPLAY.WAV/FLAC/MP3 marker path. Only one root marker for a given test. Preserve the previous storage reference file. All existing diagnostic source files and tests remain. MP3 defaults ON when header is present; explicit ON is recommended when upgrading old CMake cache. No normal-mode flag is silently inferred from the library files.

## Local library and controls
- Read-only DFS in filesystem directory order, FAT32/exFAT, Unicode entry names retained. Supported suffixes: WAV, FLAC, MP3, case insensitive; skips empty files and other types. The parser checks supported format on open, so catalog inclusion alone does not guarantee a playable stream.
- 16384 tracks, 16 levels including root, 262144 returned directory entries. Exact filesystem locators are stored in compact fixed records; original NUL-terminated UTF-8 names use a bounded 2 MiB pool, not 766 bytes per entry. Actual maximum depends on filename lengths; limit reason 1=tracks, 2=name pool, 3=entry budget, 4=depth/cycle skip. Catalog about 2.51 MiB PSRAM (host sizeof 2631864, target linker not measured); it is statically reserved, not heap allocated. Scan advances one fs_next per foreground iteration and finishes before playback. No persistent database or hotplug. No SD writes.
- Normal-mode UI uses a 320x320 viewport on a black 460x460 canvas, with distinct large home tiles, explicit BACK and LIST buttons, 90/112/90 x 68 playback controls, four 50-pixel list touch rows, page buttons, and a 24-pixel-wide draggable rail. Vertical swipes in list rows move one or more pages; right swipe from the left edge returns. A tap must start and end in the same control. Row picks are blocked while a page is being rendered to avoid stale-row selection. Volume/key feedback is non-modal and does not replace controls. The bitmap renderer still substitutes ? for non-ASCII characters; the full UTF-8 name remains in the index and serial log. Player title previews remain 24 characters, list display truncates to 22 with ellipsis as needed. Progress remains display-only (2% increments), not a seek bar. Search, artwork, metadata and lyrics are not implemented.
- Tap left PREV, center PLAY (toggles pause/resume if active), right NEXT. Tap controls after catalog scan. Manual prev/next wraps. Successful EOF advances to next entry; last track stops. Failure/cancel does not auto-advance. Switch requests are processed at the root after UI/audio scheduling, not in ISR. No restart after failed shutdown of previous track.
- Awake: short up/down analog volume, long down pause/resume. Asleep: short up play/pause, short down next, long down stop. Both keys screen toggle, long up existing shutdown. No automatic resume after reboot.
- Initial MP3 opening still validates every compressed frame header (up to 32 MiB) before playback, now using a 16 KiB static PSRAM read-ahead window. The parser, exact sample count, constant rate/channel checks, ID3 tag handling and decode path remain unchanged. The preflight still runs synchronously, so long or fragmented files may stall UI. No gapless, seek, MPEG2/2.5, or complex FLAC realtime guarantee. The original 32-block PCM pool and decoder algorithms are preserved.

## 0.12.6.1 UI changes
- Normal-mode page switches are immediate (no animation gate). Eight aligned 320x40 strips use existing DMA buffers and descriptor limits; progress redraws one band (25,600 bytes), key feedback one band, larger scene changes up to eight bands in four batches. No new framebuffer or DMA allocation. Actual frame rate and panel tearing not measured; larger page transitions may take longer than progress updates. Diagnostic UI stays unchanged.
- See TEST_RESULTS_0.12.6.1.txt. No complete SDK link, full regression or on-target verification in this environment.

## Retained 0.12.6 playback engine changes
- Full header preflight is retained, but one filesystem read supplies many frame headers. The workspace is single-owner, static and cleared logically per scan; it is not used by DMA. A scan read error remains fatal. Reading whole windows may detect I/O errors in payload earlier than the old header-only scan.
- Synthetic 4096-header VBR vectors with/without ID3: callback reads 4098 -> 106 (97.4% fewer), exact metadata equal. Counts are read-at calls, not physical SD commands or a wall-time speedup. Actual SD performance must be measured.
- No change to native PCM output, volume limits, guarded DAC open/close, live volume control, source transition policy, RF, UI, or storage write policy. No gapless, seeking, high-rate analog qualification, or new decoder support.
- See TEST_RESULTS_0.12.6.txt. Targeted software tests only; no full SDK link, full regression or hardware validation.

## Expected serial logs for normal mode (not hardware results)
```
MYYK 0.12.6.1 S31 accessible player UI RF off
MYYK SOURCE CONFIG NORMAL=1 ANALOG=1 HIGH=0 LEGACY_WAV=0 START_LEVEL=1 MAX_LEVEL=10 WIRE=UNVERIFIED
MYYK MP3 BUILD=ON BACKEND=MINIMP3 PCM_BITS=24 GAPLESS=OFF
MYYK MP3 PREFLIGHT RESULT=PASS HEADERS=... READS=... WINDOW=16384 MODE=FULL_SCAN
MYYK STORAGE NORMAL RESULT=PASS QUAL=LBA0_32_DOUBLE_AND_MOUNT FULL_FILE=SKIP WRITE=0
MYYK NORMAL PLAYER RESULT=READY AUDIO_LONG_SUITE=SKIP THREAD_POST_SUITE=SKIP AUTO_PLAY=OFF
MYYK LIBRARY RESULT=PASS TRACKS=... VISITED=... LIMITED=0 SKIPPED=0 WRITE=0
MYYK LIBRARY INDEX TRACK_CAP=16384 NAME_USED=... NAME_CAP=2097152 INDEX_BYTES=... LIMIT_REASON=... DEPTH_CAP=16 VISIT_CAP=262144
MYYK LIBRARY SELECT INDEX=... TOTAL=... NAME=...
MYYK WAV/FLAC/MP3 START ...
MYYK SOURCE OUTPUT REQUEST=ANALOG REASON=GUARDED_LOW_VOLUME RATE=48000 WIRE=UNVERIFIED
MYYK SOURCE ANALOG OPEN RESULT=PASS RATE=48000 LEVEL=1 ATTEN_DB=-53 WIRE=UNVERIFIED
MYYK WAV/FLAC/MP3 RESULT=PASS REASON=EOF ... CRC_ERR=0 UNDERRUN=0 IRQ_FAULT=0 RESTORE_48=1
MYYK SOURCE TIMING OPEN_US=... CLOSE_US=... VOLUME_MAX_US=... ACTIVE_POLL_GAP_US=... MODE=LIVE_DAC_VOLUME
```
Manual switch/stop can produce CANCEL REASON=REQUEST, not a test failure. Partial CRC at cancel is not full-file CRC. Verify next track starts only after prior source teardown. For deterministic first test, use a TF card with only the three earlier WAV/FLAC/MP3 low-rate test tracks in a nested folder, arbitrary names. The fixed marker is optional. Preserve a backup of actual music if changing test files.

## Verification boundary
Host tests + RV32 Clang object builds with declaration stubs; no complete S31 SDK/link/hardware in this environment. See TEST_RESULTS_0.12.5.txt. User 0.12.4 logs confirm normal startup and 512-entry scan, not playback/track switch. User 0.12.5 logs confirm 718 tracks, no scan limits; physical output and interactive playback remain unverified. 0.12.5.1 awaits hardware. No FreeRTOS, resampling, or additional PCM gain. MP3 uses the original float -> 24-bit path. See README_0.12.3.md for original diagnostic analog test instructions.

## 0.12.5.2 transition recovery
First track was reported audibly playing; subsequent track would not play, without transition logs. Root cause is not established. Normal listening mode rejects unauthorized sample rates with a distinct log. EOF or explicit NEXT/PREV skips file-format/unsupported/rate rejections, one candidate per root iteration, at most 32 candidates, no EOF wrap. Explicit PICK/PLAY does not silently change the selected track. STOP/new input cancels pending continuation. I/O, hardware, DMA and decoder runtime errors stop playback; no blind auto-retry. A new user start can rearm DAC using existing safe init only with stream idle, IRQ released and I2S TX stopped. Retains safe volume range and RF-off. New logs: LIBRARY END, LIBRARY START, LIBRARY SWITCH, SOURCE DAC REARM and DAC TRANSACTION FAIL. Source result codes: 2 EOF, 3 fatal, 4 cancel, 5 file/rate skip. CJK/UI unchanged.


## 0.12.5.3 live DAC volume
User reports normal playback in 0.12.5.2 but a pause during volume changes. Previous source_hold drained queued PCM and inserted silence for each volume change; previous DAC routine also toggled manual mute. The new control only holds PCM for explicit pause. The latest requested volume is applied once sufficient queue headroom exists: eight DMA descriptors plus at least 20 ms additional PCM. Requests before service coalesce. No PCM gain, decoder, rate, library, RF or UI changes. Core0 still owns DAC and producer; volume I2C is short synchronous work, not an asynchronous bus driver. DMA IRQs remain enabled. Faults reset the DAC and stop playback; no automatic retry. Existing tone open/close retain their stricter silent checks.

CS43131 DS1155F2 sections 7.5.3–7.5.5 (https://jp.cirrus.com/docs/ds/cs43131-datasheet.pdf), pp.128–129: existing PCM signal control 0xEC has BEQA=1 and SZC=10 (soft ramp). Verify power=0xA6 and control=0xEC, write/read back only PCM_VOLUME_A (0x090002); B follows A. 0xFF is digital mute. Level 0 does not pause the media timeline; level 1–10 remains -53 to -44 dB. No manual mute toggles during volume adjustment. Clock/IRQ/hardware errors checked before and after every live I2C operation. Track start remains at level 1, no volume persistence change.

Test on physical target with HIGH=OFF and a dummy load first. During a 44.1/48 kHz WAV, FLAC and MP3, press volume +/- repeatedly, test 0 then 1, pause/resume, then let EOF advance and switch manually. Expected during ordinary playback: `MYYK SOURCE VOLUME LEVEL=... ATTEN_CODE=... RESULT=PASS MODE=LIVE_RAMP US=... HOLD=0`. A deliberately paused track may show HOLD=1. Check progress continues during volume changes (including level 0), no pops, no audible gaps, no restart; capture EOF results and timing. No actual target analog measurements or full SDK build here; software checks do not prove no audible interruption. If it still pauses, provide VOLUME and SOURCE TIMING plus WAV/FLAC/MP3 RESULT logs. Keep safety limits and RF-off for this build.

Tests for this version: see TEST_RESULTS_0.12.5.3.txt. Targeted tests only; no full regression or complete target link claimed.
