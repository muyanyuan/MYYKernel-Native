MYYKernel Native 0.13.3.1 — PPA boot progress qualification
Observed by user: 0.13.3 stops after PPA PSRAM-FULL/RECT descriptor print; 0.13.2 boots. Raw serial logs not available here; user excerpt used. PPA and GDMA cache source unchanged between 0.13.2 and 0.13.3; added 32 KiB PSRAM ahead_cache changes memory layout. Exact hardware reset cause unknown. Candidate mitigation: bounded 16 KiB PPA cache sync calls, progress-only RWDT feeds, full pixel/guard validation retained, stricter DMA queue-empty/reset-available completion check, diagnostic markers around post-invalidate and verification. No watchdog disable, no skipping PPA, no changes to audio, SD, or persistence logic. Async playback still ON. No claim of real device boot success.
Full actual ESP-IDF v6.1.1 + GCC 15.2.0 build, 625/625 steps, exit 0. Image size 441440 bytes, factory 0x300000. Partition binary byte-identical to 0.13.3. APP only at 0x10000; do not erase myy_store at 0x310000. Host tests only targeted; no full host regression or physical test.
PASS exact 460928-byte range, 29 chunks, all 29 failure points stop without feeding
PASS PPA color encoding: observed 0xf81f -> 0x07c3 reproduced in model; all 65536 RGB565 codes round-trip
PASS DMA2D AXI policy: all 4096 error-field values + 14 queue bits

2f042400 00000200 b rx
2f045c00 00000018 b rx
50000000 A _ext_ram_bss_start
50780880 00070900 b fg_big
507f1180 00070900 b bg_big
50861a80 00070900 b big
508da580 00008000 b ahead_cache
5093c3c4 A _ext_ram_bss_end

esptool v5.7.0
Image size: 441440 bytes

ESP32-S31 Image Header
======================
Image version: 1
Entry point: 0x2f000a58
Segments: 5
Flash size: 16MB
Flash freq: 80m
Flash mode: DIO

ESP32-S31 Extended Image Header
===============================
WP pin: 0xee (disabled)
Flash pins drive settings: clk_drv: 0x0, q_drv: 0x0, d_drv: 0x0, cs0_drv: 0x0, hd_drv: 0x0, wp_drv: 0x0
Chip ID: 32 (ESP32-S31)
Minimal chip revision: v0.0, (legacy min_rev = 0)
Maximal chip revision: v0.99

Segments Information
====================
Segment   Length   Load addr   File offs  Memory types
-------  -------  ----------  ----------  ------------
      0  0x0fa40  0x40050020  0x00000018  DROM, IROM
      1  0x005b0  0x2f000000  0x0000fa60  DRAM, BYTE_ACCESSIBLE, IRAM
      2  0x4a32c  0x40000020  0x00010018  DROM, IROM
      3  0x0e490  0x2f0005b0  0x0005a34c  DRAM, BYTE_ACCESSIBLE, IRAM
      4  0x03450  0x2f00ea80  0x000687e4  DRAM, BYTE_ACCESSIBLE, IRAM

ESP32-S31 Image Footer
======================
Checksum: 0xef (valid)
Validation hash: 4ef11bd20bb760c70b610d7a2d89e3c92777e0a9aedba9b5e699934c7f39639c (valid)

Application Information
=======================
Project name: myy_s31_native_probe
App version: 1
Compile time: Dec 14 2026 11:03:48
ELF file SHA256: 1f223050a3ffa5614f1f8dcdfcb08b11beed479bfe5019ee5f614d714c500328
ESP-IDF: v6.1.1
Minimal eFuse block revision: 0.0
Maximal eFuse block revision: 1.99
MMU page size: 64 KB
Secure version: 0
