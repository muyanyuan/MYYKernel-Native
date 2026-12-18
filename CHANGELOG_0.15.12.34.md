# MYYKernel Native 0.15.12.34
- Device 0.15.12.33: verified 78.3% cold seek 1545893 us; subsequent other track 41.7% 272455 us, 82.5% 279701 us, end 115685 us. Triple overlap 524974 fps, 14891 polls, HEADROOM20=1.
- Independently retain recent complete and demand-verified partial MP3 indices; correct mount/file identity guards. Sequential physical EOF with exact frame count can save complete index. Partial index keeps estimated duration. Complete index preferred; no flash writes or cold-boot acceleration claimed.
- Clarify request scan time vs cumulative counters in MP3 INDEX READY. Extra sparse index PSRAM 43712 bytes; no analog changes.
- See release_evidence/regression_summary.txt for split stress test and test results.
- Image 605344 bytes; SHA256 141faa86ba8388d2d61066460e969650700fbc95e519dc3776ab626dca4b136e; source digest d6b99f1cc6607b5a43e97b9889eb029a08ca5ad96f07d502f99b78960def8d00. Hardware regression pending.
