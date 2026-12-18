# MYYKernel Native 0.11.0 — Native SDHOST read-only block qualification

Baseline: 0.10.6.4.1, hardware-qualified by user. This release begins the local storage branch. No changes to the audio, UI, DAC, PIE, thread scheduler, I2C or wireless resource implementation. RF remains off, vendor wireless archive not linked. Full S31 SDK is not present in the development container; the board-level MMIO wrapper is pending actual SDK compilation and hardware qualification.

## Build / operation
Import complete ZIP into MYY Bin Builder using the existing ESP-IDF c43d665a setup. `MYY_SD_PROBE=ON` by default. Insert TF card before boot, preferably a backed-up/spare card for this first hardware probe. SD probe runs on Core0 after wireless smoke and before UI/audio; Core1 waits for the existing render start flag. On normal completion or reported error, reset SDHOST and gate its clocks, continue existing UI/audio suites. No card detect GPIO is assumed. `-DMYY_SD_PROBE=OFF` completely omits new SD sources and boot call. No hotplug or live storage service yet. The driver does not issue media write/erase/format commands. SDHOST/IDMAC hardware access remains unqualified, including clock tree, pad supply and bus addresses.

## Board and controller
- V1 board SDMMC D0..D3=GPIO20..23, CLK=24, CMD=25. Dedicated S31 SD pads / slot 0, no general GPIO matrix routing. Use internal SD IO power-control source per S31 LL. Do not change external PMU rail settings or request 1.8 V/UHS switch. Clock source is MPLL, host divider 8, initial card divider register 128 (2*128), read divider 4 (2*4). Actual clock not measured; configured ratios only. 1-bit SD native mode, no 4-bit/HS/DDR, no multi-block transfer.
- `kernel/sd_native.[ch]`: SD protocol (CMD0/8/55/ACMD41/2/3/9/7/13/16/17), SD v1/v2 negotiation, CSD v1/v2 capacity, 64-bit sector count through 2^32 sectors (no SDUC), byte vs block addressing, bounds, CRC32, boot-sector signature hints. No filesystem parsing or mounting. No unsupported eMMC/SDIO probe.
- `ports/s31/sd_host.[ch]`: native register engine, command allowlist, command/response/data error handling, W1C status, bounded polling, IDMAC single descriptor with 512B bounce. Require command done, data over, IDMAC receive interrupt status, descriptor ownership returned and both byte counters=512 before copying; errors leave caller data untouched for this backend. No IRQ delivery or SDK host/FreeRTOS calls. Failure invalidates card read state. Stop/reset on shutdown. No general concurrency or cache-off qualification.
- `ports/s31/sd_probe.c`: direct SDK register definitions for S31 clock and dedicated pad configuration. Linker-owned static buffers (descriptor 16 B aligned 64, bounce 512 B aligned 64, two 512 B samples, alignment overhead). No arena allocations. Only boot-time Core0 accesses. S31 internal SRAM direct DMA address assumption based on earlier GDMA tests, not verified for SDHOST IDMAC. Card/host timeout is bounded polling with watchdog feed, not bus-fault protection. Hardware access could still fault/hang if register mapping or clock/power is wrong; rollback build switch provided.
- Read LBA 0, midpoint and final LBA twice each, compare bytes and CRC32, report only CRC and filesystem signature hint (no raw sector contents). Boot sector hint is not partition parsing; MBR/GPT volumes may only report BOOT_OR_MBR. Repeated reads check consistency, not proof of expected on-card bytes. Actual bit rate / throughput not measured. No read-write functionality.

## Expected serial output (not measured)
```
MYYK 0.11.0 S31 native SDHOST read-only block qualification RF off
MYYK SD CONFIG SLOT=0 PINS=20,21,22,23,24,25 WIDTH=1 HOST_DIV=8 INIT_DIV=128 READ_DIV=4 MODE=READ_ONLY IDMAC=1
MYYK SD HOST VER=... HCON=... DESC=... BUF=...
MYYK SD CARD OCR=... RCA=... HC=1 SECTORS_HI=... SECTORS_LO=... CSD=...
MYYK SD READ LBA=... CRC32=... REPEAT=... MATCH=1 HINT=...
MYYK SD PROBE RESULT=PASS ERR=0 CMD=17 PHASE=6 RAW=... IDSTS=... STATUS=... CMDWORD=... READS=6 STOP=1 WRITE=0 SCOPE=BOOT_ONLY
```
3 SD READ lines, all MATCH=1. SECTORS_HI/LO are unsigned halves of 64-bit sector count; multiply by 512 for bytes. Without a card, a bounded failure is expected, not a reason to format. Error 1 timeout, 2 host/command/reset/cleanup, 3 card response, 4 capacity, 5 range/state, 6 IDMAC/data length, 7 repeated read mismatch. PHASE 1 reset, 2 clock, 3 command preflight, 4 DMA preparation, 5 command issued, 6 command completion path (may fail). RAW/IDSTS/STATUS retained before cleanup; CMD is last protocol command; CMDWORD can be last earlier issued command if preflight failed. STOP=0 means graceful stop failed, controller then force reset/gated. If boot itself fails, rebuild with MYY_SD_PROBE=OFF and send first failing logs. No changes to RF-off wireless smokes, 59s native audio concurrent workload, 60s audio regression or later managed-stack qualification. Existing hardware suite must still pass.

## References
Board V1: https://github.com/osptek/devkit-fake_pod_nano_pro/blob/main/docs/hardware_v1.md
S31 SD example: https://github.com/espressif/esp-idf/blob/master/examples/storage/sd_card/sdmmc/README.md
Pinned SDK: https://github.com/espressif/esp-idf/blob/c43d665a/components/esp_hal_sd/esp32s31/include/hal/sdmmc_ll.h
Register layout: https://github.com/espressif/esp-idf/blob/c43d665a/components/soc/esp32s31/register/soc/sdmmc_struct.h
Register definitions: https://github.com/espressif/esp-idf/blob/c43d665a/components/soc/esp32s31/register/soc/sdmmc_reg.h

## Next
After real card qualification: partition table and read-only FAT32/exFAT, persistent block driver, 4-bit/batched DMA, then file-backed playback. Local playback target remains native sample rates up to 24-bit/192k; USB DAC separate 32-bit/384k target. Wireless OSI remains partial; local SDK archive audit still needed before vendor linkage. See README_0.10.6.4.1.md for that branch.
