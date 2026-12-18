# 0.15.12.38
- Removed firmware-resident FLAC performance/audio fixture workload, including synthetic triple overlap. Keep hardware clock, DMA, SD read integrity and SD/I2S overlap qualification. These do not assert decoder success.
- Actual card-backed 32-bit/384 kHz stereo FLAC uses existing resident pipeline, async prefill and DMA CRC/accounting; up to 4096-sample fixed block and 32768-byte compressed-frame bound. Hardware gate only permits muted validation.
- Opt-in root MYYTEST.FLAC scan (first 256 entries, 8 per poll); one test per boot, regular playback request cancels; preserve track/position, no auto-advance.
- Full EOF with correct MD5, DMA sample accounting and no faults is required for SD MUSIC VERIFY PASS. Missing MD5 or suffix playback is UNVERIFIED.
- Host-only tests use synthetic files and simulated card, not measured hardware throughput. Published samples not downloaded or redistributed.
