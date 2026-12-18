# 0.15.12.48 — FLAC CRC16 slicing-by-four and fused Rice codes

Real .47 device: 141568 retired / 143872 produced at 384 kHz (368.67 ms), PCM underrun 1, CRC_ERR=0, FLAC average frame 6513 us, maximum 6782 us, fill mean 185 us. SD session CACHE_WAITS=0; ordered MD5 queue 562 submissions, no fallback, drained, whole-file MD5 incomplete. Normal 48 kHz/24-bit track retired 375552 with no underrun, user cancel and next 16-bit track opened. Library restore 718 tracks, volume 9.
- FLAC CRC16 slicing-by-three/four independently combines original polynomial tables for 24/32-bit fields and aligned verbatim PCM; identical input semantics and bounds checks.
- For Rice codes whose unary terminator starts in the next resident byte, single bounded field read when the complete code fits 32 bits; longer codes retain the original bounded unary path. No speculative cursor advance.
- Side LPC <=32-bit and orders 1–4 use exact signed products without the general loop. Wider side correction unchanged.
- No change to DAC safety gate, PCM pool, verification, storage format, analog path or partition. 32/384 SD diagnostic remains muted. No embedded audio.
- New independent polynomial checks and 63488 Rice differential cases, existing full-length host fixtures and mixed-format transitions. Physical target speed and complete real-file MD5 are not yet verified.
