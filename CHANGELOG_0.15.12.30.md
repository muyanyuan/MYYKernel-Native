# 0.15.12.30 candidate / 0.15.12.29 device evidence

Device evidence: `device_0_15_12_29.log`. Reported release stamp matched the recovered baseline before any modification. Triple overlap: 2048 SD reads, zero SD error, 526312 frames/s, DMA poll max 553 us vs limit 640 us; cleanup pass. This was compact memory FLAC + SD reference reads + static silence, not audio from SD through the wire. No user playback was captured. The actual firmware source profile remains fixed block 256..1024 and max compressed frame 32768 bytes, 384 kHz, 32 bit, muted only.

Changes: see `source/README_0.15.12.30.md`. Preserve ordinary analog player flags and persistence layout. No changes to analog output levels, clocks, or DMA descriptor geometry. The new qualification gate refuses unqualified wide playback, not normal 16/24-bit playback.

Host validation: all current_tests/*.exit are exit codes. `flac32_hires_live` is six real-file host streaming cases, with 384013 stereo frames each, 20 ms injected mock SD outlier, zero synchronous demand reads, matching raw/slot CRC and MD5. `flac32_muted_gate` tests 64 mocked predicates plus source integration audit. `wide_source` and `wide_source_unaligned` cover 36 cases each. Existing `hires_pipeline`, `hires_flac_resident`, `i2s_clock_order`, `multirate_overlap`, `storage_abi`, `storage_wait_adapter`, `source_restart`, `triple_cleanup` rerun. RV32 clang storage ABI check is not a complete ESP-IDF firmware compile. All hardware timing, full firmware linking, binary size, live audio and device regression still unverified for this candidate.

Build blocker: exact SDK + toolchain not installed; GitHub hostname resolution failed during restoration. Local build command attempted; see `current_tests/build_attempt.log`. Never treat this archive as a flashable release.


## Built release update
Full ESP-IDF build completed successfully with recovered original inputs. 604224 bytes. SHA256 82073c40db55fba7d8540d225136cb4a6f6ae2aae1509db418cee4b3184df78a. Current build and host rerun evidence in release_evidence. Previous build blocker was resolved; device verification remains pending.
