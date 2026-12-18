# MYYKernel Native 0.11.2 — 4-bit / CMD18 read-only qualification

Base: 0.11.1 real S31 EXFAT mount (MBR partition 1, LBA 2048, 483325919 sectors, 128 KiB clusters), Chinese filename and MP3 head/tail sample PASS; original IDMAC and audio suites PASS. PIO remains unqualified. No FreeRTOS, no RF, no write/erase/format commands.

## Implemented
- Preserve legacy 1-bit CMD17, repeated DMA qualification, and filesystem mount/first audio sample checks before fast qualification.
- `sd_width4`: CMD55 with RCA + APP_CMD check, ACMD6 argument 2, host CTYPE=1 readback, CMD13 TRAN+READY check. The raw host permits only no-data ACMD6 with a preceding successful APP_CMD, not ordinary CMD6 function switching. No voltage or high-speed mode switch. Existing clock divider 4 retained, no claimed MHz or throughput.
- `sd_read_multi` + `sh_multi`: 2–4 sectors, single linked IDMAC descriptor of 1024–2048 B, exact card and AHB byte counts, CD/DTO/ACD (automatic CMD12), descriptor intact and returned, FIFO empty, idle, no error flags; CMD13 confirms TRAN+READY. CMD17 retains 512 B path. Hardware auto-stop and 4-bit pad operation not yet verified on device. Caller must discard output on any returned error, including subsequent CMD13.
- Fast qualification compares four LBA0..3 sectors read via repeated CMD17 against a CMD18 burst after 4-bit switch. The full file test uses 2 KiB aligned LBA read-ahead with two independent complementary DMA fills and bytewise comparison for each burst. Cache is published only on success. The selected first audio file is read in 1024-byte chunks, incremental whole-file CRC, old head/tail CRC match, forced fresh read of tail, logical throughput at assumed 320 MHz. 32 MiB file cap, nominal 30 s budget checked on cache reads (command timeouts may extend it), 131072 data transfer command cap, watchdog feed, no media modification. A file bigger than cap or over budget is LIMIT, not PASS. DATA_CMDS counts data commands only, not CMD13. ELAPSED_MS/LOGICAL_BPS measure full-file sequential double-read+CRC window, excluding final tail check and initial qualification. Not single-pass raw card bandwidth.
- Fast failure returns to board driver, shuts down/resets and reinitializes the card at 1-bit using the original CMD0 sequence, checks LBA0 and capacity against initial block qualification, reports separate fallback status. Fallback may fail on real hardware (no power cycle); original storage PASS cannot mask failed recovery. Prior SD and FS logs are the initial legacy qualification, not the fast result. Hardware controller is shut down after all boot tests. No persistent file service or actual simultaneous SD/audio access yet.
- Static SRAM increase: DMA bounce +1536 B, two burst arrays +4096 B, minor metadata/stack/code; no new fixed arena allocation. Core0 root stack peak and linked SRAM usage need measurement. Original UI, audio/PCM, scheduler, trap, wireless resource and fs_ro file system logic unchanged.

## Build / logs
Clean build using MYY Bin Builder; insert backed-up card. Default fast probe ON; `-DMYY_SD_FAST_PROBE=OFF` restores legacy 1-bit filesystem-only operation (larger bounce remains allocated); `-DMYY_FS_PROBE=OFF` skips file qualification; `-DMYY_SD_PROBE=OFF` skips all SD. PIO default OFF. Expected:
```
MYYK 0.11.2 S31 native 4-bit CMD18 and full file verification RF off
MYYK FS MOUNT RESULT=PASS ... TYPE=EXFAT ...
MYYK FS FILE RESULT=PASS ... HEAD_CRC=97e9ff0b ... TAIL_CRC=f70faae8 ...
MYYK FS PROBE RESULT=PASS ...
MYYK SD FAST QUAL RESULT=PASS ERR=0 WIDTH=4 BLOCKS=4 DIV=4 CMD18_CRC=... CMD17_CRC=... WRITE=0
MYYK FS FULL RESULT=PASS ERR=0 SD_ERR=0 NAME=... BYTES=4622276 CRC32=... HEAD_MATCH=1 TAIL_MATCH=1 BURSTS=... DATA_CMDS=... CACHE_HITS=... ELAPSED_MS=... LOGICAL_BPS=... VERIFY=DOUBLE_READ BUDGET=0 WRITE=0
MYYK SD PROBE RESULT=PASS ... QUAL=IDMAC_ONLY
```
If fast path fails: SD FAST DIAG + SD FAST FALLBACK RESULT=PASS/FAIL; do not assume 4-bit passed when original FS PROBE passes. For unchanged first MP3 compare PC CRC with `python tools/check_music_sample.py "X:/Kugou Box/2019~予你成歌~.mp3"`. The sample size/CRCs above apply only if the same file is selected. A matching independent whole-file CRC is stronger than two device reads; no decoder or analog output tested here. Keep 59s synthetic audio/SIMD test unchanged, no storage concurrency yet.

## References / verification limits
Espressif IDF c43d665a `components/soc/esp32s31/register/soc/sdmmc_reg.h` (SEND_AUTO_STOP bit12, CTYPE, register layout), `components/sdmmc/sdmmc_sd.c` and SDMMC API docs. Host SD register engine model and sparse filesystem transport test, RV32 object compile (FS probe SDK watchdog declarations stubbed); not a full S31 SDK link or hardware run. PIO, UHS, clock increase, larger/multiple descriptors, resident file service and audio concurrency intentionally deferred to avoid simultaneous hardware changes. See TEST_RESULTS_0.11.2.txt for observed tests, not hardware results.
