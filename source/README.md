# Current release: 0.15.11.1 — resumable wide FLAC software qualification

See README_0.15.11.1.md and top-level README_RECOVERY.txt. Historical profiles below are reference only.

# Current release: 0.15.11 — native wide FLAC software qualification

See README_0.15.11.md and top-level README_RECOVERY.txt. Historical profiles below are reference only.

# Current release: 0.15.10.5 — SRAM early decoder / optimized sliced FLAC

See README_0.15.10.5.md and top-level README_RECOVERY.txt. Historical profiles below are reference only.

# Current release: 0.15.10.4 — ordered I2S divider / guarded APLL qualification

See README_0.15.10.4.md and top-level README_RECOVERY.txt. Historical profiles below are reference only.

# Current release: 0.15.10.3 — early private bank FLAC sliced prime

See README_0.15.10.3.md and top-level README_RECOVERY.txt. Historical profiles below are reference only.

# Current release: 0.15.10.2 — guarded fast FLAC prime regression repair

See README_0.15.10.2.md and top-level README_RECOVERY.txt. Historical profiles below are reference only.

# Current release: 0.15.10.1 — cooperative FLAC prime

See README_0.15.10.1.md and top-level README_RECOVERY.txt. Historical profiles below are reference only.

# Current release: 0.15.9.6 — unified PLAYER

See [README_0.15.9.6.md](README_0.15.9.6.md) and top-level README_RECOVERY.txt. Historical profiles below are reference only, not current release options.

# Current qualification: 0.15.8

See [README_0.15.8.md](README_0.15.8.md) for extended resident FLAC, bounded decode optimization and batched qualification.

See [README_0.15.7.md](README_0.15.7.md) for bounded verbatim FLAC decode optimization and stage timing.

See [README_0.15.6.md](README_0.15.6.md) for guarded high-rate FLAC and session telemetry.

See [README_0.15.5.md](README_0.15.5.md) for the high-rate SD fast-phase candidate and throughput telemetry.

See [README_0.15.4.md](README_0.15.4.md) for native PCM32, bounded FAT run mapping, build profiles and device qualification. See [README_0.15.3.md](README_0.15.3.md) for the prior Core1 lifecycle work.

# MYYKernel Native 0.15.0 • ESP32-S31

Built with the existing v6.1-dirty SDK and GCC 15.2.0, using the 0.14.8 sdkconfig and the TRIM ON options in README_0.14.7.md. Select the analog options below explicitly. Use separate build directories for comparison. App offset 0x10000. Partition SHA256 02b6d2b3257001da7886a312e91190a82892817847a5c7e1fb95e1b6e661070d.

| Variant | MYY_SOURCE_ANALOG | MYY_SOURCE_ANALOG_HIGH | Intended use |
|---|---|---|---|
| PLAYER | ON | OFF | 32, 44.1, 48 kHz analog |
| ANALOG192 | ON | ON | Experimental additional 88.2, 96, 176.4, 192 kHz analog |
| DIGITAL384 | OFF | OFF | Digital test, headphone output off. PCM WAV up to 384 kHz |

WAV supports mono/stereo integer 16/24 bit including 352.8 and 384 kHz. FLAC limits unchanged. Only qualified rates are admitted. Reduced full-queue idle cap at high rates. Asynchronous current-file prefetch through 96 kHz subject to reserve and observed SD latency. Above 96 kHz synchronous reads remain a timing risk. Cross-track offers limited to <=48 kHz.

Long tagged MP3 successors can follow FAT links from resident sectors. The planner requests missing FAT or payload lines through the existing async path. One extra FAT sector per service, reset at unmount. Each speculative slice can advance at most eight clusters. Large initial ID3 skips, missing cache data, invalid chains or insufficient time may prevent continuous handoff. Read-only media assumed unchanged while mounted.

Run sh tests/check_hires150.sh under Linux with GCC, UBSan and Python 3. See regression150.log. The synthetic silent MP3 uses 201 physical frames and 512-byte clusters spaced three sectors apart. Preparation offers fell from 301 to 21 with the dedicated FAT cache, versus 10 for contiguous data. These are simulated offers, not SD timings. No real music listening test, on-device boot or analog measurement of 0.15.0 yet.

Device checks: start with PLAYER and check version, READY, library, and MP3 LONG_SCAN, TRIM ACTIVE, underruns and CRC at natural EOF. Use DIGITAL384 for 96/192/352.8/384 kHz WAV before analog tests. Check HIRES, DMA_HZ, MIN_AHEAD, MAX_POLL_GAP_US, UNDERRUN, CRC_ERR and IRQ_FAULT. Qualify ANALOG192 with a dummy load and physical output measurements at each rate, starting at 88.2/96 kHz.

## App SHA256

- MYY_0.15.0_ANALOG192_0x10000.bin 9f9e9d96b65e4ce71331aecc421a3525cd0a996d8f52735cb03d0f86400ec27d
- MYY_0.15.0_DIGITAL384_0x10000.bin 36be92281f9157784ad97410e83abfcd893f39140fa86f094b40cb0020a29345
- MYY_0.15.0_PLAYER_0x10000.bin 04b64287797844048b14f7ca313d1631cdd4105e6ed437a96c6bd82d699f6710

## Historical release notes

# MYYKernel Native 0.14.8 - MP3 ID3v1 boundary fix

Full MP3 scans now recognize ID3v1 only at an MPEG frame boundary with
128 bytes remaining. Avoids rejecting a final frame containing TAG inside
its payload. No separate tail probe. Prefix and incremental scans already
used this rule. Long MP3 handoff policy unchanged.

Build: local ESP-IDF v6.1-dirty, GCC 15.2.0, ESP32-S31, normal player,
0.14.7 TRIM ON flags per README_0.14.7.md. App only, offset 0x10000.
474144 bytes, SHA256 68ade6832c13aad1ee18ce5a5d7e99564c146e51b4336c88f9e570d51c336e25.
Host: gcc -std=c11 -O2 -fsanitize=undefined -fno-sanitize-recover=all -I kernel kernel/mp3_stream.c tests/test_mp3_preflight.c -o preflight
Run ./preflight. Regression reproduced before patch and passed after.
Synthetic 60-frame silent MP3 decode: 69120 stereo frames identical with
embedded TAG, with both embedded and trailing TAG, and without either.
Image validation passed. No device test of this release.

## Historical notes

# MYYKernel Native 0.14.6 — guarded gapless handoff qualification

## Build and run
Based on device-boot-verified 0.14.5. See README_0.14.6.md and TEST_RESULTS_0.14.6.txt. Adds opt-in verified MP3 trim handoff, including audible-coordinate DMA accounting and cache-only bounded short successors. Default remains trim OFF. Long tagged successors fall back to ordinary verified open; no universal gapless or target playback/analog-wire verification. Historical sections describe their named releases.

**Normal player (guarded low-rate analog qualification; use dummy load first):**
```
-DMYY_NORMAL_PLAYER=ON
-DMYY_MP3_PLAYER=ON
-DMYY_MP3_NEXT_PRIME=ON
-DMYY_MP3_GAPLESS_TRIM=OFF
-DMYY_WAV_CONTINUOUS=ON
-DMYY_MP3_CONTINUOUS=ON
-DMYY_FLAC_CONTINUOUS=ON
-DMYY_CROSS_FORMAT=ON
-DMYY_SOURCE_ANALOG=ON
-DMYY_SOURCE_ANALOG_HIGH=OFF
-DMYY_PERSIST_FLASH=ON
-DMYY_SD_ASYNC_PROBE=ON
-DMYY_SD_ASYNC_PLAY=ON
```
For the opt-in gapless qualification replace `-DMYY_MP3_GAPLESS_TRIM=OFF` with `-DMYY_MP3_GAPLESS_TRIM=ON`. Both builds retain continuous MP3. Read the limits in README_0.14.6.md.

Normal mode retains initial hardware checks, DAC preparation, I2S multi-rate / short soak, independent SD block double reads, 4-bit chained DMA qualification against 32 reference sectors starting at LBA0, and filesystem mount. It skips the long audio suite, full-file reference benchmark, automatic UI stress transitions, and post-suite thread/PIE tests. It does not require a diagnostic reference song or MYYPLAY marker. A rate that failed short I2S qualification is not admitted. Normal-mode readiness is not full-suite PASS. RF remains off. No automatic playback at boot; wait for the saved catalog load or first scan, then open MUSIC and tap PLAY.

**Guarded analog output (normal mode fresh-cache default):** `-DMYY_SOURCE_ANALOG=ON` enables only 32/44.1/48 kHz by default, from -53 dB, cap -44 dB. `-DMYY_SOURCE_ANALOG_HIGH=ON` is separate, experimental authorization for high-rate analog; keep OFF until lower rates physically qualified. Use a dummy load first. Software DAC register and PCM logs do not verify real sound, wire, transient, amplitude or DC. WAV48k control flow was verified on 0.12.3, but no physical measurement was provided. Digital output mode remains silent. Explicit `-DMYY_SOURCE_ANALOG=OFF` remains supported. CMake preserves old cached values; clean or explicitly set ON. In normal listening mode, a high-rate track is now explicitly rejected when HIGH=OFF, not silently played as digital-only. Diagnostic mode and explicitly digital normal mode remain available. Boot always starts at safe level 1. Normal-player track changes retain the session requested level (0..10), restored through the existing silent prefix; diagnostic starts still use level 1. Seeking the same song preserves the current requested volume (including zero) and pause state. DAC open/close retain their guarded silent transitions. Volume requests no longer hold PCM; short synchronous I2C transactions run only with sufficient PCM queued and live DMA IRQs. Hardware timing is not yet measured.

**Original diagnostic mode:** `-DMYY_NORMAL_PLAYER=OFF` (default) keeps original long test suite and MYYPLAY.WAV/FLAC/MP3 marker path. Only one root marker for a given test. Preserve the previous storage reference file. All existing diagnostic source files and tests remain. MP3 defaults ON when header is present; explicit ON is recommended when upgrading old CMake cache. No normal-mode flag is silently inferred from the library files.

## Local library and controls
- Read-only DFS in filesystem directory order, FAT32/exFAT, Unicode entry names retained. Supported suffixes: WAV, FLAC, MP3, case insensitive; skips empty files and other types. The parser checks supported format on open, so catalog inclusion alone does not guarantee a playable stream.
- 16384 tracks, 16 levels including root, 262144 returned directory entries. Exact filesystem locators are stored in compact fixed records; original NUL-terminated UTF-8 names use a bounded 2 MiB pool, not 766 bytes per entry. Actual maximum depends on filename lengths; limit reason 1=tracks, 2=name pool, 3=entry budget, 4=depth/cycle skip. Catalog about 2.51 MiB PSRAM (host sizeof 2631864, target linker not measured); it is statically reserved, not heap allocated. A fresh scan advances one fs_next per foreground iteration. Current persistence builds load the saved catalog first and verify it when idle; see README_0.12.12.md. No hotplug. No SD writes.
- Normal-mode UI uses a 320x320 viewport on a black 460x460 canvas, with distinct large home tiles, explicit BACK and LIST buttons, 90/112/90 x 68 playback controls, four 50-pixel list touch rows, page buttons, and a 24-pixel-wide draggable rail. Vertical swipes in list rows move one or more pages; right swipe from the left edge returns. A tap must start and end in the same control. Row picks are blocked while a page is being rendered to avoid stale-row selection. Volume/key feedback is non-modal and does not replace controls. The bitmap renderer still substitutes ? for non-ASCII characters; the full UTF-8 name remains in the index and serial log. Player title scrolls a preview of up to 96 printable characters through the 24-character window; list display truncates to 22 with ellipsis as needed. Progress is interactive during active playback/pause; tap or drag, release to seek. Time is shown as HH:MM:SS; the preview is a target rather than actual retired samples. Search, artwork, metadata and lyrics are not implemented.
- Tap left PREV, center PLAY (toggles pause/resume if active), right NEXT. Tap controls after catalog scan. Manual prev/next wraps. Default ORDER advances on successful EOF, last track stops. LOOP wraps; ONE repeats only on successful EOF (manual next/prev still work); SHUFFLE traverses a shuffled permutation without duplicates per cycle, with previous/next on that order. The permutation is reused until shuffle is reselected. Failure/cancel does not auto-advance. Switch requests are processed at the root after UI/audio scheduling, not in ISR. No restart after failed shutdown of previous track.
- Awake: short up/down analog volume, long down pause/resume. Asleep: short up play/pause, short down next, long down stop. Both keys screen toggle, long up existing shutdown. No autoplay after reboot; explicit PLAY resumes a saved position if the persistence port qualified.
- Normal-mode MP3 opens after checking at most 16 MPEG frame headers; duration uses a provisional Xing/Info count or prefix average, is corrected at physical EOF or after an exact header index. No tail seek on open; ID3v1 is checked when reached. Strict diagnostic full scan retained. Every played frame still passes the existing header/decoder checks. No gapless, MPEG2/2.5 or complex FLAC real-time guarantee. Original 32-block PCM pool retained.

## 0.12.9 combined update
- Tap ORDER / LOOP / ONE / SHUFFLE at right of playback status to cycle playback mode. No auto advance on runtime/hardware faults. Unsupported files are skipped only in the existing bounded next/previous paths (up to 32 candidates); ONE stops if restart is rejected. Shuffle uses a static 32 KiB uint16_t permutation in PSRAM, created on entering shuffle; previous/next traverse the same order, and explicit picks align its cursor. Seed is UI touch time mixed with prior RNG state; not cryptographic randomness. Reuses same order on wrap. No SD I/O added.
- Session volume retains 0..10 across switches, repeats and stop/start; awake short keys also set volume when idle. DAC opens at level 1 and restores the requested volume during verified silent prefix. Boot reset to 1, no persistent storage writes. Analog output and safety limits unchanged. Diagnostic marker playback unchanged.
- Library returns to prior page after first open. NOW jumps to selected track's page. Player title scrolls the ASCII preview after 1.2 s; 350 ms per character, hold at end, restart. Non-ASCII remains '?'; full UTF-8 name retained in catalog. Visible preview strings are regenerated only on count/index/page changes. Mode/title/volume redraw only affected bands. No change to panel driver, framebuffer or PCM pool.
- New log `MYYK LIBRARY MODE=0/1/2/3` (ORDER/LOOP/ONE/SHUFFLE), `MYYK SOURCE VOLUME_RESTORE=... RESULT=PASS SILENT_PREFIX=1` when requested volume differs from 1. No asynchronous next-track SD read or gapless switching; no change to HIGH/RF/USB, no persistent settings, no CJK atlas. See TEST_RESULTS_0.12.9.txt for actual tests. Use dummy load first.

## 0.12.8 cache-ahead indexing (historical)
- Fast open retains the first 16 validated headers in the existing sparse index, without additional file reads. A nonzero target inside the already indexed prefix seeks directly at the sample position corresponding to the currently displayed duration; it need not scan the tail. If duration is still estimated, the actual sample offset is exact for the displayed target, but the percentage may change when the duration is corrected. A target outside the prefix still uses the existing incremental full index and exact duration correction. No approximate byte jump.
- Opportunistic indexing in normal MP3 playback: one attempt per new compressed cursor, only when at least 30 of 32 PCM blocks are queued, after live volume handling. One window up to 4096 bytes, from existing resident cache only. Copied volume and file cursor, at most eight forward FAT cluster transitions for chained files. Cache miss does not invoke SD backend, mutate live cursor/cache, increment storage counters, or offline media. No extra static PCM buffer, no new DMA or thread. Extra CPU/stack use exists; physical timing/stack margin not measured. Speculative malformed headers disable cache-ahead; actual playback/explicit seek retain normal validation and fault paths.
- When cache indexing reaches physical EOF, it corrects the total duration and makes full index available without an explicit scan. Index remains per-song, in RAM, not persisted. No promise of instant first long-distance seek: cache-ahead is limited to resident bytes and may make little progress on fragmented/uncached media. Not asynchronous disk reads, next-track prefetch, or gapless playback. Existing safe DAC shutdown/reopen remains necessary at seek. No changes to PCM conversion, I2S timing, DAC configuration, UI, volume limits or RF.
- New logs: `MYYK MP3 CACHE INDEX READY HEADERS=... DURATION=EXACT` only when the cache path completes, `MYYK SOURCE SEEK INDEX ... INDEX_PENDING=0 CACHE_HEADERS=...` for a covered target (MP3_INDEX=0 may mean a usable partial index), `INDEX_PENDING=1` for a deferred full scan. MP3 integrity log includes cache index headers and full index flag. Use low-rate known tracks and dummy load initially; test early and backward seek, repeated far seek, volume and pause, playback through EOF. Watch `UNDERRUN`, `IRQ_FAULT`, `MAX_POLL_GAP_US`, and actual latency.
- Test report: TEST_RESULTS_0.12.8.txt. Targeted host and RV32 stub compilation only; no full vendor SDK link, full uninterrupted regression, or physical S31 tests.

## 0.12.7.2 load latency (historical)
- MP3 sparse index records every 32nd verified frame header; prefix accumulated during normal playback. First nonzero seek builds the remainder of the exact index (one 16 KiB read window per control poll; one I/O can still block). Later seeks reuse it, and seek to zero need not build it. Target is recomputed using exact total once index is ready. Random entry begins 32–63 MPEG frames before the target; early reservoir-starved frames only are allowed in discarded preroll, final strict decoder history is required before publishing. Bounded per-poll preroll retained. Actual PCM equality checked for four generated files; not a proof for every MPEG file. Corrupt/unsupported frames can now be reported during playback rather than open. Index is in RAM and not persisted. First long seek may still require reading the full remaining compressed file. No approximate byte-index jumping for MP3.
- FLAC uses existing SEEKTABLE when available, otherwise a bounded search for matching CRC8 headers after first frame establishes blocking strategy. Candidate frame must pass full CRC16, channel/rate/bit-depth and sequence checks. On unavailable or invalid seek metadata/sync, use exact decode from the beginning or current cursor. A successful nonsequential jump cannot establish whole-file MD5; reports SKIPPED_SEEK, never PASS for that digest. Sequential playback retains whole-file MD5. WAV direct sample seek unchanged.
- DAC/I2S stop, silence prefix and guarded reopen, volume cap, pause state, PCM sample format, storage read-only policy, RF OFF, and UI geometry unchanged. Therefore not instant or gapless. No full SDK link or device latency measurements. Added file-open timing and index status logs.
- Logs: `MYYK SOURCE FILE_OPEN_US=... RESULT=PASS`; `MYYK MP3 PREFLIGHT RESULT=PASS HEADERS=16 READS=2 WINDOW=16384 MODE=PREFIX DURATION=ESTIMATED` (counts depend on file); `MYYK MP3 INDEX READY HEADERS=... READS=... TARGET=...` when deferred index completes; `MYYK SOURCE SEEK PREROLL_DONE OFFSET=... STEPS=...` and `MYYK SOURCE SEEK RESULT=PASS ... PAUSED=0`. See TEST_RESULTS_0.12.7.2.txt for actual host tests. Keep HIGH=OFF and test with dummy load first.

## 0.12.7.1 seek recovery (historical)
- Forward compressed seeks at or beyond the decoder cursor retain the open file, decoder history and FLAC MD5 across guarded DMA/DAC stop. Backward seeks reopen and decode from start; WAV direct seek unchanged. No approximate compressed jump or bit-reservoir reset.
- Compressed preroll consumes complete decoded frame portions rather than 256 samples per root iteration, skips MP3 PCM packing and FLAC I2S slot packing, with up to 16 steps and an 8 ms soft budget (checked between frames, not a hard deadline). Watchdog fed per step. No new PCM buffering. Retained decode cursor can be ahead of audible position. Full FLAC MD5 remains checked at EOF. MP3 discarded samples no longer undergo packing/float validation; actual decoder still validates frame status, emitted suffix unchanged.
- During pending seek UI shows actual preroll position and RESUME, repeated play requests cannot accidentally pause playback, new seek replaces target, next/previous/stop cancels it. Paused-at-request stays paused unless RESUME is requested. Existing hardware shutdown/volume limits retained. Large backward seeks still linear and can be slow; not gapless, no hardware timing claim.
- Expected new serial: `MYYK SOURCE SEEK REQUEST PERMILLE=... REUSE=...`, `MYYK SOURCE SEEK TARGET=... FROM=... MODE=REUSE_DECODER`, `MYYK SOURCE SEEK PREROLL_DONE OFFSET=... STEPS=...`, then `MYYK SOURCE SEEK RESULT=PASS OFFSET=... PAUSED=...`. On fault no automatic launch. See new test report.

## 0.12.7 seek changes (historical)
- Release-only seek, 44 px tall touch target (x76..383, y230..273); preview follows the finger and is clamped. No seek while idle, scanning, or pending. Existing playback buttons remain unchanged. The slider maps to a target in 0..1000 permille; sample position is exact for that target, not arbitrary sample selection. Right edge selects the last valid sample.
- Stop and close prior stream using existing guarded DAC shutdown and retired DMA verification; never restart after a failed close. WAV performs a frame-aligned file seek. FLAC/MP3 reopen and decode/discard from the beginning in chunks of at most 256 sample frames per root poll, with watchdog service and no DMA playback. This preserves FLAC MD5 and frame CRC, and MP3 reservoir/filter history. MP3 preflight remains synchronous and can block initially; large compressed seeks are O(target) and can be slow. This is not instant/random access, nor gapless. PREV/NEXT/STOP cancels a pending seek; PLAY toggles desired pause. Existing rate and volume safety limits stay unchanged.
- Only after exact target is reached is a new PCM ring primed and DAC opened. Previous requested volume is restored during silent prefix (including zero); failure stops. EOF checks verified retired suffix length rather than whole file length. CRC after seek is suffix only (SOURCE SEGMENT OFFSET), FLAC MD5 still covers full decoded file including preroll. Elapsed time is target offset + CRC-verified retired frames; this can lag audible playback by buffering. MP3 timing includes codec padding (gapless OFF).
- Test with dummy load first: WAV/FLAC/MP3 low-rate tracks, tap midpoint, drag backward, seek while paused and at volume zero, near-end seek, cancel compressed seek by NEXT/STOP. Verify no pop, no wrong song, no progress jump during drag, no failure after EOF. Expected `MYYK SOURCE SEEK REQUEST PERMILLE=...`, `MYYK SOURCE SEEK TARGET=... MODE=PCM_DIRECT/PREROLL`, `MYYK SOURCE SEEK RESULT=PASS OFFSET=... PAUSED=...`, `MYYK SOURCE SEGMENT OFFSET=... CRC_SCOPE=PLAYED_SUFFIX`. `CANCEL REASON=SEEK` is expected for old stream.
- No new Wi-Fi/Bluetooth, CJK fonts, loop/random, cross-track volume memory, metadata or seek index. No full S31 SDK link or hardware verification. See TEST_RESULTS_0.12.7.txt for actual checks.

## 0.12.6.1 UI changes (historical)
- Normal-mode page switches are immediate (no animation gate). Eight aligned 320x40 strips use existing DMA buffers and descriptor limits; progress redraws one band (25,600 bytes), key feedback one band, larger scene changes up to eight bands in four batches. No new framebuffer or DMA allocation. Actual frame rate and panel tearing not measured; larger page transitions may take longer than progress updates. Diagnostic UI stays unchanged.
- See TEST_RESULTS_0.12.6.1.txt. No complete SDK link, full regression or on-target verification in this environment.

## Retained 0.12.6 playback engine changes
- Full header preflight is retained, but one filesystem read supplies many frame headers. The workspace is single-owner, static and cleared logically per scan; it is not used by DMA. A scan read error remains fatal. Reading whole windows may detect I/O errors in payload earlier than the old header-only scan.
- Synthetic 4096-header VBR vectors with/without ID3: callback reads 4098 -> 106 (97.4% fewer), exact metadata equal. Counts are read-at calls, not physical SD commands or a wall-time speedup. Actual SD performance must be measured.
- No change to native PCM output, volume limits, guarded DAC open/close, live volume control, source transition policy, RF, UI, or storage write policy. No gapless, seeking, high-rate analog qualification, or new decoder support.
- See TEST_RESULTS_0.12.6.txt. Targeted software tests only; no full SDK link, full regression or hardware validation.

## Expected serial logs for normal mode (not hardware results)
```
MYYK 0.12.7 S31 exact seek and playback time RF off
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

## 0.12.10 read-only catalog manifest
See README_0.12.10.md. Optional PC-generated MYYLIB.IDX avoids recursive boot scan; no new writes on device and no automatic power-off playback state retention.

## 0.12.11 automatic persistence candidate
See README_0.12.11.md. Host-tested automatic cache and player-state journal; experimental S31 flash adapter remains OFF by default pending SDK and hardware qualification. No new partition installed by default.

## 0.12.12 automatic persistence qualification
See README_0.12.12.md for the current installation procedure. Supersedes the OFF-by-default 0.12.11 candidate. No change to RF or the audio path.
