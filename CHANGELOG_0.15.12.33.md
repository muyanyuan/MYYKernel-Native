# MYYKernel Native 0.15.12.33
Baseline 0.15.12.32: device_0_15_12_32.log, 553613 fps triple overlap, 22012 polls, HEADROOM20=1.
- Extend verified MP3 header prefix on demand; intermediate seeks use displayed estimated duration, exact PCM at target.
- Retarget while scanning can reuse an already verified prefix. 1000-permille seek forces full scan. Gapless verification unchanged.
- MP3 index completion and seek logs expose duration state; first indexing slice included in scan telemetry.
- Correct prior gapless test's stale assumption that index reuse performs a new scan (baseline failure captured separately).
- Four real MP3 fixtures: 1 index read for 17.4% target vs 3 or 7 for full scan; exact PCM, backwards retarget and exact EOF.
- All 13 current regression scripts passed. No hardware verification of this new release yet.
- SDK HEAD fff9895c82d744c7237be8847347bdd1b07c6643; same submodule snapshot and sdkconfig.h as 0.15.12.32. Existing SDK archive and GCC extracted verification records retained from earlier recovery, not re-run wholesale in this turn.
- Image 605616 bytes; SHA256 7347d62d8184cc4b58540d3e721e57953e0c5a7328eb2b66c2dd617aa9ca297c; source digest 3699aca6deea139e6d0bb2929d7efb2805c8623b94dafdba3f18fddeff32bffb.
