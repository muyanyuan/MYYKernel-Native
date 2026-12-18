# 0.13.9 — targeted successor read ahead qualification

Base: 0.13.8, boot verified on device by the user. Source-only release.
The previous single-active-source, DAC lifecycle, UI and DMA ledger
remain intact. This is NOT live cross-track PCM handoff.

## Runtime change
- Preserve the next MP3 candidate identity and parsed ID3 offset even
  before the first prime frame succeeds. A cache miss is retryable.
- Report the precise missing byte offset to the existing async SD
  coordinator; current-track prefetch remains highest priority.
- Stage one frame in the existing prime buffer in sector-bounded pieces;
  a frame split over two read-ahead windows does not lose its first half
  when the successor cache line is replaced.
- Speculative offset planning supports validated contiguous extents or
  the already mapped first cluster of a fragmented file only; no FAT
  traversal or synchronous read in the planner. Other cases fall back
  to ordinary startup. The primer itself remains cache-only.
- Report next-frame sample rate, channels, prepared samples and same-spec
  eligibility. This is advisory and does not authorize a handoff.
  Adoption still validates the full compressed frame byte-for-byte.
- No new PSRAM PCM array, no changes to sample conversion, PPA, I2S ISR,
  partition table or persistent-state handling.

## Build / test
Use README.md flags, Gapless trim OFF for the first run. On a real card,
play complete MP3 tracks including ones containing embedded cover art.
Capture `MYYK NEXT MP3 PRIME RESULT=PASS ... RATE=... CH=... SAME_SPEC=... CROSS=OFF`,
`MYYK NEXT MP3 PRIME REUSED=...` and `MYYK SD ASYNC PLAY PERF ...`.
Compare UNDERRUN, IRQ_FAULT, WAV_ERR, CRC_ERR and SOURCE ACCOUNT at EOF.
Try automatic advance, explicit next, paused seek and mode changes.
The test files are synthesized by FFmpeg from sine waves, with a
synthetic padded ID3 tag in the targeted read-ahead case.

Expected boot:
MYYK 0.13.9 S31 targeted successor read ahead qualification RF off

## Limitations
No continuous I2S/DAC across songs, no real cross-song splice activation,
no hardware timing validation, no high-rate extension. No actual speedup
claimed until playback logs are captured. No change to Gapless trim
default. The 0.13.8 boot-only 8600 us / 463 us SD measurement is not
enough to identify a regression. Existing runtime telemetry remains.
Historical build logs refer to historical releases.
