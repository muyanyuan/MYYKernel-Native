# 0.15.12.39
- Actual 0.15.12.38 card test: 384k/32 stereo, 116735173 frames, prefill 8, 12544 produced/10240 retired, zero CRC errors, one underrun, MD5 incomplete. Core1 stress launched unintentionally.
- Move 32-bit start announcement before DMA begins, refill compressed windows after PCM startup fill, prime next wide frame when available, verify SD health.
- Live wide FLAC decode now advances at 1024-unit cooperative slice boundaries before PCM retire/publish. Preserve old suffix and descriptor until full CRC verification. Abort pending transaction on shutdown or reuse; no partial PCM or MD5 update.
- Disable synthetic audio stress thread for normal PLAYER; retain non-normal hardware suite.
- Slicing-by-four CRC32 for raw, slot, DMA payload and retired checks. Extra 3072 bytes SRAM for CRC table; same polynomial/order, independent checks retained.
- Keep muted 32-bit output, external file, SD prefill and full-file MD5 requirement; no embedded music.
- 17 regression scripts passed; tests use generated external audio and host/mocked storage, not physical playback speed. Real 5-minute SD file not accessible in build environment; device test pending.
