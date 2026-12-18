# 0.15.12.47 — FLAC hot decoder

Device .46: 67584 frames retired, 176 ms at 384 kHz; CRC errors 0, underrun 1; refill mean 196 us; FLAC frame mean 7462 us. MD5 queue drained but whole-file MD5 incomplete.

- Non-header bitreader batches the entire resident field (1–4 bytes), including the final partial byte, with one bounds/cursor commit; two-byte CRC16 lookup retains original polynomial and header/refill/limit fallback.
- Aligned 16/24/32-bit verbatim runs reuse the two-byte CRC16 path.
- Signed side samples already validated at <=32 bits bypass the 33-bit correction; full 33-bit path retained.
- Wide sliced residual loop hoists invariants, accumulates sample cursor locally, and performs exact unsigned interval validation before storing samples. Transactional frame CRC and cancellation unchanged.
- Independent CRC32 retirement, ordered Core1 MD5, 128 KiB PCM, original analog low-rate settings and muted SD-only 32/384 gate retained. No embedded audio.
- Host regression is not target timing or physical audio verification. Full-file 32/384 qualification still pending.
