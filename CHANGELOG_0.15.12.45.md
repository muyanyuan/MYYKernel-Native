# 0.15.12.45
- Recovered .44 complete archive, exact main SDK HEAD and archived submodule snapshot, local patch and original AAC source. Fresh SDK archive hashes verified.
- Wide refill: progress-only burst up to 8 slices, soft budget 2 ms or 3 ms below 32 queued blocks; refill up to 16; SD pump every 4 completed blocks plus entry and decode-wait paths. 64 x 2048-byte PCM pool unchanged. This is a scheduling change, not fully independent decode/production.
- Wide refill telemetry: completed fills, decode wait count, minimum post-fill depth, fill average/max wall time including retirement and CRC, pump total/max. No synchronous per-block serial log.
- MD5 drain uses 2 ms cycle deadline; fail closed permanently until reboot if worker cannot drain, no concurrent reset or finalization. FLAC fails rather than pretending success; WAV/MP3 paths preserved. Host extracted queue test runs deterministic interleaved worker, not actual parallel hardware.
- 32/384 SD music remains muted; no embedded audio; real hardware performance and timeout threshold not yet verified. 14 host checks passed.
