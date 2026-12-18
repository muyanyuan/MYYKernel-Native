# 0.15.12.31 — checked high-rate prefill and admission

Baseline device: 0.15.12.30 SRC=d86788666862a4e1. The capture confirms boot qualification, 531170 frames/s compact-memory triple overlap, maximum I2S poll 546 us vs 640 us, 2048 SD reads and no errors, and cleanup. 725 tracks restored. Idle prime 4211/3894 us. No playback was requested or captured; wire and analog output are not validated by this capture.

Changes:
- Triple-overlap log result includes clean ownership; report muted FLAC32 storage admission after mount.
- Require online, non-faulted, idle async service. Count only drained high-rate prefill windows; refuse DMA launch on a failed drain or lost admission. No-plan cache-full/EOF is allowed.
- New 1440-case host test extracts the real prefill branch. Other tests cover the existing 64-case muted guard, 42 cleanup cases, 23 multirate scenarios, actual source restart/seek mocks, RV32 storage ABI, storage adapter, I2S clock ordering, 24-bit high-rate PCM and six 32-bit/384k real-file host cases.
- Same single PLAYER configuration, original SDK HEAD and submodule snapshot, analog protection and flash persistence layout. 32-bit analog remains disabled.

Build completed; actual hardware regression pending. See release_evidence for current build/host test evidence.
