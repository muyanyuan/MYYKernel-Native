# 0.15.12.37

Device baseline 0.15.12.36 SRC=4eb688334cc5e22c: two MP3 prefix slots reused after switching; no CRC/underrun in completed segments. ROM reset reasons 1/1 correspond to chip power-on. Triple muted fixture 473651 FPS, realtime pass, 20% headroom fail, 2048 reads, 13317 polls, no SD errors. Max I2S poll 537us. No full 32-bit SD-to-wire analog qualification.

- Align resident SD work/reference buffers, compare 32-bit words when both addresses are aligned, preserve byte fallback and remainder, exact equality (may_alias for byte-backed buffers).
- Any triple reference mismatch explicitly invalidates card readiness before existing reset/recovery path, including after cleanup.
- Report SD_WORK_US, cumulative wall time within successful triple SD callback bodies (not card-only latency; excludes surrounding DMA checkpoints). Preserve 2048 reads, existing safety checks, realtime threshold, and 20% indicator. No changes to production audio gating or MP3 behavior.
- 14 host regression scripts and native SDHOST state-machine test passed. Long-duration stress not rerun. Target performance improvement remains unverified until device test.
