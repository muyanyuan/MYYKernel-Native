# MYYKernel Native 0.12.12 — automatic persistence qualification

This is the enabled integration test source, not a hardware-qualified release or a prebuilt firmware. The actual S31 SDK/toolchain and board are not present here. Do not flash if the full SDK build or partition audit fails. Preserve a full flash backup and a working recovery image, and use stable power. The source contains the prepared minimp3 dependency. No PC-generated music index and no TF-card write operations are used.

## First installation: partition migration (once only)
The 16 MiB layout has no free region of the required size. The default `ports/s31/idf_probe/partitions.csv` shrinks the factory application from 4 MiB to 3 MiB; it reserves 1 MiB (`myy_store`, 0x310000–0x40ffff inclusive) with two qualification sectors. NVS, phy_init, cdrom, font and ota_0 retain their former offsets. `partitions_legacy.csv` preserves the old layout for rollback. **Back up the current entire internal Flash first and verify the actual board uses the matching original layout.** This project does not automatically repartition a live device. On the initial migration, install the SDK-built bootloader, new partition table at 0x8000, and new factory app at 0x10000 together using your normal IDF flashing workflow. The new app must fit entirely below 0x310000; do not flash only the app against the old partition table or only the partition table against the old app. Never erase the full chip or write a padded 16 MiB merged image to perform an update: it may destroy font/CDROM/other data, including the saved catalog. For later firmware updates using the unchanged new layout, app-only flashing preserves the store if the app fits.

Import the full ZIP into MYY Bin Builder. Clean old generated CMake and sdkconfig state before building with the same ESP-IDF `c43d665a` / ESP32-S31 target:
```
-DMYY_NORMAL_PLAYER=ON
-DMYY_MP3_PLAYER=ON
-DMYY_SOURCE_ANALOG=ON
-DMYY_SOURCE_ANALOG_HIGH=OFF
-DMYY_PERSIST_FLASH=ON
```
`MYY_PERSIST_FLASH` defaults ON for a fresh normal-player build, OFF for diagnostic builds; passing it explicitly avoids the previous cached OFF. For recovery, build with `-DMYY_PERSIST_FLASH=OFF`; this does not itself restore the original partition table. The source requires the SDK no-OS SPI flash interface, non-ROM driver, IRAM flash functions, and no auto-suspend. A custom or cached incompatible sdkconfig may fail intentionally. Restore the backed-up image to revert the partition migration if necessary.

After a full SDK build, from the source root run `python tools/audit_persistence_build.py ports/s31/idf_probe/build` (or supply the real build directory; requires toolchain readelf or GNU readelf). It checks the generated flash manifest, exact partition table + MD5, app size, overlap with the store, and selected ELF symbols in IRAM/DRAM. It does not certify all linked vendor routines, cache behavior or stack high water. The audit is only a static preflight, not a flash command.

## Runtime qualification and persistence
- At early boot (before Core1 release), reject encrypted Flash, unexpected memory placement, flash initialization failure, configured flash size other than 16 MiB, or any unexpected partition/MD5/tail. No writes on these failures. The native port uses SDK no-OS functions, not the RTOS/NVS runtime.
- Core1 announces readiness from its render root. When DMA is idle, it acknowledges the park request in IRAM with interrupts masked and branch prediction disabled. Core0 masks its interrupts during each SDK flash call. Internal DRAM bounce buffer avoids external-RAM access while cache is disabled. A park timeout or I/O failure closes the persistence port for the remainder of this boot. Flash calls are not made during playback, seek or audio DMA active. The watchdog is fed between operations, not within an unbounded failing operation.
- First qualification writes/reads two pages in a dedicated scratch sector, checks the whole sector after erase, then commits a separate qualification marker. Journal I/O cannot access either qualification sector. Later boots verify the marker and blank scratch without extra erase wear; a torn marker retries the qualification. Qualification cannot prove electrical Flash reliability or eliminate every possible SDK-level hang. If the device hangs, use your existing recovery method; do not keep repeating the write test without diagnosing it.
- First use with a card: automatic read-only DFS, automatically save full paths and sizes to Flash. A card fingerprint binds cache/state to the actual card/volume. At next boot load the catalog directly; an incremental idle verification checks file additions/deletions/order/size and rebuilds only if different. This is still background directory traversal, not guaranteed zero SD reads. It is done once per boot; no live hotplug support. Open re-resolves the path against current TF metadata, never persists raw cluster addresses. No on-device FAT/exFAT writes.
- Double catalog banks (0x7d000 each, max payload 511,968 bytes each) and four 4 KiB state slots; final two sectors reserved. For very large or long-path libraries the in-memory catalog may exceed the persisted bank capacity: it falls back to scanning; 718-track fixtures fit. This layout replaces the experimental 0.12.11 journal geometry; there is no migration of a manually provisioned 0.12.11 experimental store.
- Normal idle saves changed settings after a two-second stable window, and STOP/normal shutdown commit the latest available state. No writes while paused audio DMA remains active. Sudden power loss while continuously playing can only restore the last completed idle/stop/shutdown record, not the most recent uncommitted position. Playback resumes on explicit PLAY, not automatically on boot; progress uses existing permille seek (not sample-exact across reboot), with the saved elapsed and total time displayed while stopped. Volume retains 0–10, safety limit unchanged. No added PCM gain, DAC changes, RF, or changed sample-rate authorization.

## Expected serial (not a measured hardware result)
First boot:
```
MYYK 0.12.12 S31 automatic persistence qualification RF off
MYYK PERSIST PARTITION=PASS BASE=00310000 SIZE=1048576 JOURNAL=1040384
MYYK PERSIST QUAL RESULT=PASS MODE=PROGRAM_ERASE DUAL_HART=1
MYYK PERSIST LIBRARY LOAD=MISS AUTO_SCAN=1
MYYK LIBRARY RESULT=PASS TRACKS=718 ...
MYYK PERSIST LIBRARY SAVE=PASS TRACKS=718 BYTES=... TF_WRITE=0
```
After playing and stopping or normal power-off:
```
MYYK PERSIST STATE SAVE=PASS TRACK=... POS=... VOL=... MODE=...
```
Second boot:
```
MYYK PERSIST QUAL RESULT=PASS MODE=SAVED_MARKER_READ DUAL_HART=1
MYYK PERSIST LIBRARY LOAD=PASS TRACKS=718 BACKGROUND_VERIFY=1
MYYK PERSIST STATE RESTORE TRACK=... POS=... VOL=... MODE=... AUTO_PLAY=0
MYYK LIBRARY RESULT=PASS TRACKS=718 VISITED=0 ...
MYYK PERSIST VERIFY DONE VISITED=... CHANGED=0 ERROR=0
```
`WRITE=0` in old SD/library logs means no TF write; the new `PERSIST` logs describe internal Flash. If `PERSIST DISABLED ...`, `QUAL RESULT=FAIL`, `SAVE=FAIL`, or the boot hangs, the persistence functionality has not passed physical qualification. Capture the first error and boot/build logs rather than overriding checks.

## Physical verification (one combined cycle)
1. Back up internal Flash, verify layout and static build audit. With stable power, flash new bootloader + partition table + factory app; do not erase the full chip.
2. Boot, verify PARTITION/QUAL PASS and initial catalog SAVE PASS, check 718 songs. Stop playback or power off normally after playing a song, moving progress and changing volume/mode.
3. Reboot, verify `LOAD=PASS`, `VISITED=0`, `STATE RESTORE`, selected song, position, volume, mode, browse location; PLAY resumes. Check normal volume, seek, consecutive tracks.
4. Power off, add/remove a test song on the TF card, boot, allow idle verification/rebuild and SAVE PASS, reboot again. Do not do a deliberate power-cut test on the only copy of data. Use a backed-up device/secondary card and qualified stable recovery method first.

## Source verification boundary
See TEST_RESULTS_0.12.12.txt. Host-emulated NOR read/write/erase and fault injection, actual extracted player controller, RV32 object syntax with declaration stubs, and partition parser are not real SDK link or target execution. The audit tool's binary partition parser is host tested; actual ELF and flash manifest require your real build. SDK source checked at c43d665a: `components/spi_flash/esp_flash_spi_init.c`, `spi_flash_os_func_noos.c`, `esp_flash_api.c`, `include/esp_private/esp_flash_internal.h`, `components/esp_hw_support/include/esp_cpu.h`. No claim of full hardware qualification.
