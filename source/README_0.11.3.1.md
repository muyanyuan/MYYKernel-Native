# MYYKernel Native 0.11.3.1 — resident storage ABI build fix

Baseline 0.11.2 actual S31: EXFAT, 483325919-sector volume at LBA2048; 4-bit CMD18 four blocks CRC equals CMD17 `8ed4be61`. Entire 4622276-byte music file double-read CRC `ddd5d01e`, 6145 ms, 752139 logical B/s; head `97e9ff0b` tail `f70faae8`. Original native scheduler, audio and UI suites PASS. Independent PC full-file CRC not yet received.

## Build fix (0.11.3.1)
- Rename file-scope `div` to `clock_div` to avoid the C library function.
- Use exact `uint32_t` for `handle`, `expected` and `crc`; keep `unsigned` for APIs that expect it. Explicitly convert CRC values for `%08x` and check format arguments at compile time. No pointer casts or suppressed diagnostics.
- Add `tests/check_storage_abi.sh`: compile six storage sources under both RV32 `uint32_t` underlying types and both divider modes, with the standard `div` declaration injected. This models the reported ABI issue, not a full vendor SDK link.
- No changes to storage transfer, clock qualification, scheduling, UI or audio behavior.

## What changed in 0.11.3
- Keep the exact previous boot 1-bit and four-block double-read qualification and full-file CRC. Only a successful full-file test (<=32 MiB, no budget failure) publishes its entry and CRC for resident qualification.
- IDMAC supports 2–32 sectors (512 bytes each), up to eight linked 2048-byte segments. Publish all descriptors with OWN last-to-first before enabling DMA; DIC on intermediate descriptors and interrupt on final; require CD, DTO, ACD, idle, empty FIFO, exact counts, every descriptor returned with intact size/address/next/flags, no controller/DMA error. Prior 512-byte and 2 KiB paths remain single descriptor. CMD13 still checks TRAN+READY. No write, erase, format, UHS or high-speed function switch.
- After audio PASS and native preempt suite PASS, the Core0 root dispatcher calls a new low-priority storage service. First it reinitializes the card and independently double-reads 32 physical sectors starting at the first data cluster of the selected file. It compares 4-bit/div4/four blocks, then 32 blocks at div4, then 32 blocks at div2 against these bytes. Optional div1 candidate OFF by default. After candidate tests, reset and requalify selected mode, or fall back to div4/four blocks; if that fails, disable storage only. No power cycling; fallback not hardware-proven. These sectors can extend beyond a short/fragmented file and are a physical bus qualification, not a logical file check.
- Mount a separate persistent `st_service` with four round-robin cache lines (up to 16 KiB each), 64 KiB external RAM storage. Cache fills use a single SD transfer with strict hardware completion/error checks, never publish a failed fill. Four generation-checked file handles, independent positions, seek, close; old handles invalid after close/remount. `fs_root/fs_next/fs_dir_open` available on the service's volume. Synchronous owner-Core0 APIs, no cross-core or ISR access; not a POSIX VFS, no arbitrary path lookup, no concurrent thread-safe I/O. I/O failure invalidates all handles/cache; resident job disables SD on failure. No automatic normal-read retry, hotplug, or media-change recovery.
- Post-suite root service re-reads the selected file once, verifies whole-file CRC against boot double-read result, one logical chunk per UI iteration (16 KiB contiguous, 512 B fragmented). Active and wall throughput separate, `MAX_STEP_US` includes blocking I/O + CRC. `COMMANDS` counts data cache fills (including mount), not CMD13. The dispatcher includes storage service wall time in Core0 root profile. 120-second job deadline checked between steps; blocking command timeouts can extend it. Initial requalification and mount are synchronous, not guaranteed low-latency. This is not SD/audio simultaneous DMA or a dedicated storage worker thread. Root service cap 1 ms idle while benchmark pending. On success controller remains initialized with card clock enabled, and `myy_sd_resident_service()` exposes the mounted service; no ongoing benchmark after completion. Power impact unmeasured.
- Static buffer delta: SRAM DMA bounce 2048 -> 16384 (+14336 B), descriptors 16 -> 128 (+112 B), persistent host/card and service metadata. RV32 `sd_resident.c` object .bss 1800 B (stub compile); PSRAM cache 64 KiB + work 16 KiB + independent baseline 16 KiB = 96 KiB. No Arena/PCM pool size change; actual linker capacity and PSRAM placement need hardware verification.
- Original DAC/I2S/PCM, UI renderer algorithms, ISR assembly, wireless, sync, FAT32/exFAT parsing and scheduler context switch unchanged; UI service loop adds only low-priority storage task, native preempt reporter adds completion gate. No FreeRTOS.

## Build and acceptance
Clean build with MYY Bin Builder. Insert the backed-up card before boot. Keep logging through the audio and native preempt suites, then storage. Expect:
```
MYYK 0.11.3.1 S31 native resident storage ABI build fix RF off
MYYK SD FAST QUAL RESULT=PASS ... WIDTH=4 BLOCKS=4 DIV=4 ...
MYYK FS FULL RESULT=PASS ... CRC32=ddd5d01e ... VERIFY=DOUBLE_READ ...
MYYK AUDIO SUITE RESULT=PASS PASS_MASK=1ff EXPECT=1ff
MYYK NATIVE PREEMPT SUITE RESULT=PASS ...
MYYK SD RESIDENT QUAL RESULT=PASS DIV=4 BLOCKS=4 CRC32=... EXPECT=... WRITE=0
MYYK SD RESIDENT QUAL RESULT=PASS DIV=4 BLOCKS=32 CRC32=... EXPECT=... WRITE=0
MYYK SD RESIDENT QUAL RESULT=PASS DIV=2 BLOCKS=32 CRC32=... EXPECT=... WRITE=0
MYYK STORAGE RESIDENT READY WIDTH=4 DIV=2 BLOCKS=32 CACHE=65536 HANDLES=4 OWNER=CORE0 VERIFY=SINGLE_READ WRITE=0
MYYK STORAGE RESIDENT RESULT=PASS ERR=0 BYTES=4622276 CRC32=ddd5d01e EXPECT=ddd5d01e STEPS=... COMMANDS=... CACHE_HITS=... ACTIVE_BPS=... WALL_BPS=... MAX_STEP_US=... DIV=2 BLOCKS=32 WRITE=0 SCOPE=POST_AUDIO
```
Different selected files have different CRC and size; do not require the above exact values if media changed. Qualification failure at div2 should restore div4; failure at 32 blocks restores four. If initial reference failed or was limited, resident service does not start. `MYY_SD_RESIDENT=OFF` disables the resident module and restores old DMA buffer size; old boot fast test remains. `MYY_SD_CLOCK_DIV1=ON` optional, not required. `MYY_SD_FAST_PROBE=OFF` disables resident automatically; `MYY_FS_PROBE=OFF`, `MYY_SD_PROBE=OFF` retain existing rollback. With native thread suite disabled/failing, post-suite storage does not run. Original PIO remains default OFF. No true MHz claimed: divider values are hardware register settings.

## Validation boundary
Host register and filesystem models, UBSan, RV32 object compilation, UI suffix syntax check with hardware declarations only. Full S31 SDK and board hardware unavailable here, no target firmware link, no real read throughput or memory validation. QEMU unavailable. See TEST_RESULTS_0.11.3.1.txt for this build fix and TEST_RESULTS_0.11.3.txt for the previous baseline. Next: bounded asynchronous or cooperative storage transfer suitable for real-time audio, then WAV/FLAC/MP3 native playback at original rates, max local 24/192; USB DAC target 32/384 unchanged.
