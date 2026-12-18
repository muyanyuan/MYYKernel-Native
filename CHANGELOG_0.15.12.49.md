# .49 — MD5 owner recovery and measured decoder rollback
.48 real device: boot muted 32/384 test produced 82176/retired 79872; 208 ms, UNDERRUN=1, CRC_ERR=0, AVG_FRAME_US=7106 (worse than .47's 6513). Second 32/384 open after ordinary 16/48 playback and seeks failed SOURCE_DECODE, MD5 queue DRAIN=TIMEOUT with 76 submissions and no underrun; subsequent FLAC opens rejected by poisoned hash state.
- Roll back .48 CRC16 slicing4/Rice fast path/side LPC specialization to exact .47 decoder, retaining enhanced Rice test.
- Atomic try-lock around shared MD5 consumer ownership. Core0 helps on full queue or drain instead of waiting on rendering Core1; release/acquire maintains immutable ordered slots. Bounded timeout remains when actual hash owner is stalled.
- New FLAC session can clear the failed-track queue only while owning hash lock; old MD5 never promoted to PASS. If lock is still held, fail closed and permit later retry. No reboot required once owner releases.
- Log HELP and RECOVER. Reset wide slice counts per source open. Increase low-reserve (<16 blocks) burst cap to 12 productive slices and 4 ms, preserve 2/3 ms otherwise and stop at no progress.
- Preserve all CRC and MD5 checks, output mute, analog modes, Flash store partition, no embedded music.
- Host-only tests do not establish target scheduling or actual whole-file playback.
