# 0.15.12.40
- Device .39: 116735173 source frames at 32/384 stereo, 16384 produced / 14336 retired, underrun=1, CRC_ERR=0, MD5 incomplete. SD max poll gap 1123 us; producer max 2370 us (previous metric omitted slice-only calls); active poll gap 2806 us; wide slice max 1265 us. SD service throughput 4686020 B/s. Full recording not available to host.
- Prefer existing 64 KiB SRAM arena for both int32 primary sample planes and int64 side scratch; retain 32 KiB stereo-only fallback, and PSRAM fallback. Restore pointers before releasing the lease.
- Productive wide decode slices can continue within same producer invocation under four-attempt and soft 1 ms admission budget, stop immediately on cache wait. Low-water wide playback idle cap 25 us. Include slice-only work in producer profiling (metric now more inclusive).
- Use alias-safe aligned word CRC loads and unroll wide LPC dot products for orders >4. Keep independent raw, slot and DMA CRC checks, frame CRC and complete-file MD5.
- Fix literal newline escapes in two diagnostic lines. Preserve DAC mute, user SD file path, and ordinary player config. No embedded music.
- All 18 selected host regression scripts PASS; build and image validation PASS. Actual playback speed and full-device music result still unverified.
