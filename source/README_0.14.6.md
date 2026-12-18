# 0.14.6 — Guarded Gapless Handoff (qualification)

Base: 0.14.5, device boot qualification reported by user. Full original source and historical test files retained. Source-only delivery. No change to PPA, SD resident driver, DAC driver, I2S IRQ, flash partition or persistence. No RF or high-rate enablement.

## Changes
- `MYY_MP3_GAPLESS_TRIM=ON` no longer excludes `MYY_MP3_CONTINUOUS`. OFF is still the default fast-open configuration. Explicit ON uses the existing full-header scan on ordinary open; a physically validated LAME/Xing plan is required for trim.
- Outgoing trimmed source: require a verified physical frame count and exact audible EOF, do not queue the padding tail. Allow same-spec WAV, FLAC or eligible MP3 next tracks. Source accounting retains raw coordinates; previous-track UI progress is converted to audible coordinates before ownership changes. New source offset is audible begin expressed in raw coordinates. Current DMA/CRC ledger counts only delivered samples.
- Incoming tagged MP3: limited to a file of at most 16384 bytes, with the entire physical header scan resident in cache (4096-byte read windows, at most 64 cached reads), validated MPEG specs, exact Xing count and supported LAME delay/padding. Require at least 256 audible samples and a prefix of sufficient length in the four independently decoded slots. The full sparse index is staged separately. Header and exact compressed bytes of each prefix frame are rechecked against the prime slots. Pack a 256-frame audible head from verified slots, including a head spanning frames. At commit adopt only required verified post-frame states and retain the raw in-frame position and sparse index. No additional synchronous SD read at prepare or takeover. Failure before transfer leaves ordinary switching in place. Untagged or unsupported-tag files preserve raw PCM behavior, as before.
- The normal long tagged-file open may still incur a full header scan. Long tagged MP3 as a successor deliberately falls back to that path; the 16 KiB limit includes metadata. The cache-only scan requires all bytes it requests to be resident and does not request a new cache-fill window. This is NOT full-library gapless. The extra index/prefix PSRAM is roughly 48.3 KiB in trim-ON builds. Audio rate/spec restrictions remain.
- Existing 0.14.5 staged FLAC code remains, except that a verified trimmed MP3 may hand off to FLAC.

## Build
Same normal-player configuration as 0.14.5, explicitly enable `MYY_CROSS_FORMAT=ON`, `MYY_WAV_CONTINUOUS=ON`, `MYY_MP3_CONTINUOUS=ON`, `MYY_FLAC_CONTINUOUS=ON` and `MYY_MP3_NEXT_PRIME=ON`. Default `MYY_MP3_GAPLESS_TRIM=OFF`; use `-DMYY_MP3_GAPLESS_TRIM=ON` for qualification. `MYY_SOURCE_ANALOG_HIGH=OFF`. RF off. Do not erase the storage partition.

## Logs / hardware tests
- `MYYK 0.14.6 S31 guarded gapless handoff qualification RF off`
- `MYYK CROSS FORMAT BUILD=ON SPEC=EXACT TRIM_BUILD=ON WIRE=UNVERIFIED`
- `MYYK MP3 CONTINUOUS BUILD=ON ... TRIM_BUILD=ON TRIM_CACHE_MAX=16384 WIRE=UNVERIFIED`
- `MYYK CROSS MP3 TRIM ACTIVE=1 VERIFIED=1 BEGIN=... END=... AUDIBLE=...` only after DMA boundary notification for a trimmed successor. Check `AUDIBLE=END-BEGIN`, `I2S_RESTART=0 DAC_RESTART=0`, `SOURCE ACCOUNT`, `UNDERRUN`, CRC and `IRQ_FAULT`.
- For a hardware qualification, use a known same-spec 24-bit WAV or FLAC at least several seconds long, followed by a short actual LAME-tagged MP3 of <16 KiB (e.g. 0.9 s, 44.1 kHz, stereo, CBR 96 kbps). Use order mode and a dummy load initially. This gives the four-frame prime time to run; the host fixture forces ready caches and cannot guarantee actual admission/timing. Check a long tagged MP3 successor falls back normally. Verify seeking, pause, mode changes and ordinary playback. `WIRE=UNVERIFIED` remains intentional.

## Reproduction
`bash tests/check_gapless_trim.sh` — standalone source trim, alignment vs FFmpeg, index/seek and invalid-tag cases.
`bash tests/check_gapless_cross.sh` — three rates/two channel counts with a 32-block producer lead; PCM compared against independently opened trimmed source; CBR default. `MYY_TEST_VBR=1 MYY_TEST_RATES=44100 MYY_TEST_CHANNELS=2 bash tests/check_gapless_cross.sh` for actual LAME VBR test. Requires cc, Python 3, ffmpeg, flac, lame.
`bash tests/check_cross_format.sh` — raw default regression. See current report for completed subset; no all-history regression claimed.
