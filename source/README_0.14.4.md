# 0.14.4 — guarded cross-format continuous qualification

Based on device-boot-verified 0.14.3. `MYY_CROSS_FORMAT=ON` (normal-player default) permits dispatch by successor format instead of current format. WAV/FLAC/MP3 are eligible only when rate, native bits, channels and alignment are identical; MP3 outputs packed 24-bit, so 16-bit PCM cannot join to MP3. Existing 32/44.1/48 kHz limits, cache-only preparation, one pending boundary and safe fallback remain. No resampling, bit-depth conversion, gain or mixing. MP3 trim is still OFF for continuous MP3. Larger FLAC first frames or metadata outside cache may fall back.

- `wav_source.c`: separate successor context may be prepared from a different active format; old decoder ownership is released only after successful successor setup. Existing FLAC CRC/MD5 checks and MP3 exact prefix matching retained. Entering MP3 from another format explicitly checks the FPU gate. No physical SD reads during cache-only preparation.
- `i2s_probe.c`: cross-format offer and PCM handoff through existing track-span ledger. Verify exhausted source, reject active trim or pending/failed FLAC MD5. Emit prior format and FLAC MD5 status on DMA-boundary notification.
- `MYY_CROSS_FORMAT=OFF` retains same-format-only behavior. `MYY_WAV_CONTINUOUS`, `MYY_FLAC_CONTINUOUS`, `MYY_MP3_CONTINUOUS`, `MYY_MP3_NEXT_PRIME` and `MYY_SD_ASYNC_PLAY` remain enabled for normal playback; keep `MYY_MP3_GAPLESS_TRIM=OFF` and `MYY_SOURCE_ANALOG_HIGH=OFF`.
- No PPA, SD low-level, I2S IRQ, DAC, flash partition or persistence source changes. Preserve myy_store (0x310000); do not erase whole flash.

Startup: `MYYK 0.14.4 S31 guarded cross-format continuous qualification RF off`

`MYYK CROSS FORMAT BUILD=ON SPEC=EXACT TRIM=OFF WIRE=UNVERIFIED`

On a DMA-acknowledged transition: `MYYK CROSS FORMAT FROM=1 TO=2 PREV_FLAC_MD5=0 BOUNDARIES=1`. Format 1=WAV, 2=FLAC, 3=MP3; FLAC MD5 2=pass, 0=absent, 4=skipped after seek; the previous FLAC may not have MD5 pending (1) or failed (3). Existing `CROSS <format> DMA BOUNDARY ... I2S_RESTART=0 DAC_RESTART=0` still applies.

Test with same-rate/same-depth/same-channel WAV, FLAC and MP3 in ORDER or SHUFFLE, allow natural EOF; collect boundary/account, underrun, CRC, integrity and SD performance logs. Mixed-format host tests use 24-bit WAV/FLAC and VBR MP3; all 6 directed pairs and five-track chains. Physical analog output remains unverified. Gapless metadata trimming and higher-rate paths are not qualified by this release.
