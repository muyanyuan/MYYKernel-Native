# MYYKernel Native 0.11.1 — native read-only filesystem

Base: 0.11.0.3 real S31 IDMAC=PASS, six reads, RI_READS=6, PIO=FAIL. Card 483328000 sectors. Service gate and existing audio/UI tests passed. This version advances the verified DMA backend rather than trying to fix PIO. No new SD commands, no writes, no FreeRTOS, RF off.

## Implemented
- `kernel/fs_ro.{h,c}`: bounded device abstraction and one-sector cache, 512-byte logical sectors, FAT32 BPB and active FAT selection, exFAT 1.00 main boot checksum and active FAT selection, MBR primary partitions and superfloppy, common primary GPT (128-byte entries, at most 128, header and entry-array CRC32). Select first mountable supported volume. 64-bit offsets and sizes.
- Root and child directory iterators, FAT32 short names and checksum-verified LFN, exFAT file/stream/name sets with set checksum, UTF-16 to UTF-8 including surrogate pairs. FAT chain and exFAT NoFatChain contiguous allocation; bounded cluster geometry and incremental cycle checks. Read/seek by directory entry; exFAT bytes beyond ValidDataLength returned as zero, not raw disk data. No allocation bitmap verification or repair.
- `ports/s31/fs_probe.c`: boot-only single-owner Core0, invoked on successful six-read IDMAC qualification before closing controller. Every new cached sector obtained by sd_read_pair with complementary DMA prefill and exact comparison. 768 physical reads maximum (384 pairs), nominal 8s cycle budget at 320 MHz checked before each pair, watchdog feed. Per-command timeouts still apply; budget is not a strict hard real-time bound. Scan at most 128 entries, 4 directory levels including root, print up to 24 entries, stop on first nonempty recognized audio extension. Read first up to 1024 bytes and last up to 512 bytes, seek back to start and re-read first up to 512 bytes; log CRCs. A passing file sample is not a whole-file verification or decoder test. `tools/check_music_sample.py` computes corresponding PC file CRCs for independent content comparison.
- PIO diagnostic disabled by default, retained with `-DMYY_SD_PIO_PROBE=ON`. SD PROBE reports `QUAL=IDMAC_ONLY` in default build; `CROSS_CRC=UNVERIFIED` is expected, not a dual-backend pass. FS mount and file results are separate from block qualification. No change to underlying SD protocol, host register engine, clock, DMA descriptor, service synchronization, audio/UI or thread code except version banner/integration.

## Build and expected logs
Use the full ZIP in MYY Bin Builder; clean build recommended. Insert backed-up TF card before boot. No need to reformat. Default filesystem boot test is on; `-DMYY_FS_PROBE=OFF` disables it without disabling IDMAC qualification; `-DMYY_SD_PROBE=OFF` disables SD; `-DMYY_SD_PIO_PROBE=ON` restores dual diagnostic. `-DMYY_SD_IDMAC_PROBE=OFF` only disables IDMAC; to run PIO alone also enable PIO.

```
MYYK 0.11.1 S31 native read-only FAT32 exFAT filesystem RF off
MYYK SERVICE PROBE RESULT=PASS ... MUTEX_COUNT=512 ...
MYYK FS MOUNT RESULT=PASS ERR=0 TYPE=EXFAT|FAT32 PART=... BASE=... TOTAL_HI=... TOTAL_LO=... SPC=... ROOT=... CLUSTERS=... READS=... WRITE=0
MYYK FS ENTRY DEPTH=... DIR=... CLUSTER=... SIZE_HI=... SIZE_LO=... NAME=...
MYYK FS FILE RESULT=PASS ERR=0 NAME=... SIZE_HI=... SIZE_LO=... HEAD_BYTES=... HEAD_CRC=... TAIL_BYTES=... TAIL_CRC=... SEEK_REPEAT=1 SIGNATURE=... CONTIG=...
MYYK FS PROBE RESULT=PASS ERR=0 ENTRIES=... FILES=... DIRS=... MUSIC=1 READS=... BUDGET=0 LIMITED=... WRITE=0 SCOPE=BOOT_ONLY
MYYK SD PROBE RESULT=PASS PIO=SKIP IDMAC=PASS CROSS_CRC=UNVERIFIED PIO_READS=0 DMA_READS=6 WRITE=0 SCOPE=BOOT_ONLY QUAL=IDMAC_ONLY
```
`PART=0` superfloppy, otherwise 1-based partition index. FS ERR=0 success, 1 end, 2 I/O/budget, 3 invalid format/checksum, 4 out of range, 5 bad cluster chain, 6 unsupported. `NO_MUSIC` means no matching file in completed scan; `LIMIT` means incomplete scan due to bounded depth/count/time/read limits. Signature UNKNOWN is possible for supported extensions, not proof of corrupt file. For easy validation use a small ordinary WAV/FLAC in root. Compare `python tools/check_music_sample.py /path/to/the/same/file` with HEAD_CRC and TAIL_CRC on device. Check original audio suite and service gate as before.

## Limits and next step
Read-only, no GPT backup recovery, no EBR, no FAT12/16, no logical sectors >512, no exFAT backup boot recovery, no TexFAT transactional validation, no upcase table/name hash/bitmap validation, no case-insensitive path lookup, no full filesystem consistency checking. FAT32 short OEM names outside ASCII shown as '?'; Unicode LFN supported. No write/format, hotplug, persistent VFS, multiblock DMA, 4-bit switch, decoding or concurrent file I/O. Corrupt metadata may lead to a rejected read/unsupported format; not a filesystem repair utility. Keep RF off and retain real-time audio tests. Next verify actual card mount/file sample against PC CRC, then broaden filesystem compatibility and 4-bit multiblock DMA, actual streaming/decoding.

## References
Microsoft exFAT File System Specification: https://learn.microsoft.com/en-us/windows/win32/fileio/exfat-specification
UEFI GPT layout: https://uefi.org/specs/UEFI/2.10/05_GUID_Partition_Table_Format.html

## Actual local verification
See TEST_RESULTS_0.11.1.txt. Synthetic sparse fixtures, host ASan/UBSan, RV32 objects. S31 SDK not installed; board integration not fully compiled/linked or flashed. No QEMU runtime available. Full regression invocation hit execution time limit after printing all prior SDHOST checks; new final tests separately passed. Do not interpret as full-script exit 0.
