# 0.15.12.30 (source candidate)

- Require 384k decoded-payload DMA qualification as well as the 48k source qualification and restoration before authorizing wide parsing in the device boot path.
- Require successful triple overlap, drained ownership and live idle async SD before admitting a muted 32-bit/384k source. Invalidate qualification on new mount or synchronous recovery; repeat admission before DMA launch after seek.
- Keep 32-bit analog disabled and identify a diagnostic muted source explicitly in the output request.
- Host regression now tests real 32-bit/384k FLAC encoded by FLAC 1.5.0, contiguous and FAT-run maps, early prime on cache miss/success/EOF, CRC, MD5 and exact packed PCM; corrected the previous wide source test's obsolete blanket no-hires expectation using independent STREAMINFO geometry.
- No hardware release: exact SDK and cross-toolchain unavailable in this container.
