# 0.14.5 staged FLAC successor qualification

Base: 0.14.4, device boot confirmed by owner (not playback or wire qualified).

- FLAC continuous successor preparation now stores sparse metadata reads and compressed input in a 40960-byte PSRAM staging area plus 144 bounded records. Requests split at sector boundaries; a missed successor sector produces a file-offset hint for the existing async planner. The live source, decoder and PCM pool are not modified while staging.
- FLAC metadata parser skips large PICTURE/padding payloads, retaining the metadata header reads required when the private decoder is replayed. A first frame can span multiple 16 KiB windows. The full first frame CRC8/CRC16 and exact output spec are required before handoff; the existing MD5 path and DAC/I2S handling remain in place.
- Staged data is bound to the active source handle, service and candidate entry locator/size/valid length/contiguous flag. Cancellation and source close clear validity. A cache miss can retry; an invalid header/CRC, stage-capacity or elapsed-time check failure stops the candidate. Eight stalled offers or more than 24 progressing attempts disable that candidate until cancellation or replacement. No extra synchronous SD reads are issued by the speculative path.
- The normal full-PCM-pool admission and >=250ms offer interval remain. The 20ms elapsed-time check is not a hard real-time preemption guarantee. Fragmented files whose target offset cannot be planned, very large metadata chains, unsupported blocks and cache misses safely fall back to conventional track changes.
- Supports the same 32/44.1/48kHz, exact spec and FLAC <=4096 sample block limits as 0.14.4. No new high-rate analog qualification, MP3 gapless trim integration, resampling or gain.

Build with the existing README normal player flags: MYY_FLAC_CONTINUOUS=ON, MYY_CROSS_FORMAT=ON, MYY_MP3_GAPLESS_TRIM=OFF. No new flag is necessary. Disabling MYY_FLAC_CONTINUOUS disables the new staging path. Flash factory app at 0x10000; preserve existing partition table and myy_store. Do not erase all flash.

Expected banner: `MYYK 0.14.5 S31 staged FLAC successor qualification RF off`.
Expected config suffix: `STAGE_BYTES=40960 TARGETED=ON`.
During eligible playback with a large embedded cover: `MYYK CROSS FLAC STAGE NEED OFFSET=... CACHE_ONLY=1`, followed by `MYYK CROSS FLAC READY ... FRAME_CRC=PASS` and, at the boundary, `MYYK CROSS FLAC DMA BOUNDARY ... I2S_RESTART=0 DAC_RESTART=0`. The status may fall back safely, and these messages are not a wire-level continuity measurement.

Host reproduction: `bash tests/check_flac_targeted.sh` (requires cc, Python 3, flac, metaflac; UBSan). The fixture generates test PCM and a PNG cover, encodes actual FLAC, exercises the production source, cache and offset planner with only one replaceable successor window, compares every output byte against the reference, verifies MD5 and asserts no speculative backend reads. It tests bad first-frame CRC/header, early handoff, candidate identity, missing-window retry limits and cancellation.
