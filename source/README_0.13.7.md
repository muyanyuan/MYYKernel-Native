# 0.13.7 — sample ledger and guarded gapless qualification

Base: 0.13.6, device boot verified by user. Normal playback has not been
physically verified for this revision. Import this entire source archive into
MYY Bin Builder and select ESP32-S31 / ESP-IDF 6.1.1 / GCC 15.2.0.

## Normal build
Use the README.md flags with `-DMYY_MP3_GAPLESS_TRIM=OFF` (default).
All formats use the new Core0 sample ledger. A DMA block has a sequence tag and
valid frame count; silence/padding blocks contribute only their valid audio
frames. UI progress uses a bounded snapshot of completed DMA descriptors,
rather than waiting for the producer to recycle the buffer. CRC-verified
retirement remains separate. DMA descriptor completion is not a physical
DAC-wire timestamp. No ISR changes and no cross-track queue yet.

## Experimental MP3 trim
Set `-DMYY_MP3_GAPLESS_TRIM=ON` explicitly and clean/reconfigure before
building. Uses the existing MPEG-1 Layer III / minimp3 raw stream, requires a
recognized LAME hint, complete physical MPEG header count equal to Xing count
+ one metadata frame, supported delay/padding and a nonempty kept range.
Raw crop begins at 1152 + LAME delay + 529; raw exclusive end is
physical_frames * 1152 - (LAME padding - 529). The 529 offset was checked
against FFmpeg using real CBR/VBR LAME vectors. If count mismatch or
unsupported hint, play raw. I/O/format failure during opt-in scan is an
ordinary open failure. Count validation does not authenticate metadata or
validate all audio payloads, and no promise is made for non-LAME variants.
The current source retains raw coordinates for decoder/index and exposes
audible duration and position to UI. Seek uses the audible range; decode
preroll remains raw. Producer enqueues only the kept samples. Skipped tail
padding is not decoded/CRC-verified. The final partial DMA block is still
zero padded; DAC and I2S still stop/restart between tracks.
Full indexing is synchronous at source open, with existing per-read watchdog
feed; it may increase startup/cutover latency. Therefore default is OFF.
Do not claim true inter-track gapless or measured sound/latency.

## Hardware check
Expected banner: MYYK 0.13.7 S31 sample ledger and guarded gapless qualification RF off
Check PPA / SD / persist / UI first. Then play WAV, FLAC, MP3 from start to EOF;
seek, pause, resume, change volume, and skip. Watch:
MYYK SOURCE ACCOUNT DECODED=... PRODUCED=... RETIRED=... HIGH=... BLOCKS=... FAULT=0 SCOPE=DMA_CRC_VERIFIED_NOT_WIRE
At normal EOF all three sample totals must agree; on cancellation RETIRED may
be smaller than PRODUCED. The totals are relative to the starting source
offset. HIGH gives the upper 32-bit words in the same order.
MP3 GAPLESS META=... TRIM=OFF/ON COUNT=... BEGIN=... END=...
For a recognized one-second 44.1 kHz LAME test file with delay 576, padding
1404, 40 encoded frames and one tag frame, begin=2257 and end=46357, expected
audible frames=44100. Test ON separately only after default playback passes.
No changes to partition CSV, PPA, SD driver, DAC setup, decoder algorithm,
or persistent storage implementation; the changed progress coordinate affects
saved position in experimental trim mode, so a saved permille from OFF mode
will map to a slightly different raw sample after switching ON.
No BIN included. Build logs and regression scripts are included.
