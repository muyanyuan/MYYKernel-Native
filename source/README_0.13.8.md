# 0.13.8 — track span ledger and splice qualification

Base: 0.13.7, device boot verified by the user. This is a source-only
qualification revision. No real cross-song I2S handoff is enabled.

## What changed
- The existing Core0 sample ledger now also records a playback generation
  and up to two consecutive generation spans per DMA block. It retains
  both a produced cursor and a CRC-verified retired cursor.
- A DMA completion snapshot can return the generation and sample position
  within that generation, including when a block contains the end of one
  generation and the beginning of the next. Descriptor completion is
  NOT a DAC-wire timestamp. The production path uses one generation per
  playback/seek session; this is not yet a stable library track identifier.
- Track IDs and DMA block tags wrap safely; generation zero is reserved
  for silence. Silence never changes generation. Invalid counts, stale tags,
  out-of-order operations and overflows are rejected without retiring them.
- `myy_track_splice` copies already-packed stereo slots unchanged into
  a DMA-sized block. Only unused tail slots are zeroed. Two-span PCM
  splicing is host-tested only; the real producer still uses the existing
  one-source fill and zero-padded final block.
- Normal source progress now checks the generation cursor; end-of-source
  accounting validates both generation and total. Gapless logs now report
  actual trim activation and physical-count status, rather than always OFF.
- ISR, DMA descriptor configuration, PCM payload pool, decoder algorithms,
  PPA, DAC, SD and persistent storage implementation remain unchanged.
  The only bringup.c change is the banner.

## Build
Use the README.md normal player flags. Keep MYY_MP3_GAPLESS_TRIM=OFF
for the first test. ON is still a separate full-index MP3 qualification;
it can increase initial loading time. No new flags for the track ledger.

## Hardware validation
Expected banner:
MYYK 0.13.8 S31 track span ledger and splice qualification RF off

Check PPA/SD/persist/UI; then actually play an MP3, WAV and FLAC to EOF,
pause/resume, drag progress while paused and while playing, and auto-skip.
New end-of-segment log:
MYYK SOURCE TRACK GEN=... PRODUCED_GEN=... RETIRED_GEN=... PRODUCED=... RETIRED=... HIGH=... CROSS=OFF RESULT=PASS

GEN, PRODUCED_GEN and RETIRED_GEN should agree in this revision; for normal
EOF produced and retired frames must agree. On a seek or user cancellation,
RESULT=CANCEL with retired <= produced is expected; a new playback or seek
session receives a different generation. HIGH contains upper 32 bits of
the two sample totals. Compare SOURCE ACCOUNT and CRC_ERR/UNDERRUN too.
The existing boot-only logs are not sufficient to qualify actual playback.

## Limits
This does not implement seamless live handoff: next-source lifetime,
independent full decoder contexts, source identity/UI mapping, exact
terminal fill and DAC lifecycle still need integration. No claim of
measured gap reduction. No implicit resampling, gain or quantization
changes. MP3 trim is still opt-in; see README_0.13.7.md for its limitations.
No BIN/ELF is included. Historical build reports refer to older revisions;
see the 0.13.8 files for this revision's actual test results.
