# 0.15.12.32 — fast triple SD and realtime admission
Baseline hardware 0.15.12.31 SRC=10fe336761fd6b47; see device_0_15_12_31.log.
Hardware: 725 tracks restored, actual 16/24-bit FLAC play, three auto-next transitions, seek/resume, volume restore and pause. No CRC errors or underruns reported. Resume after final pause and acoustic output are unverified. Triple overlap completed 2048 reads, no error, 460984 frames/s and 532us DMA max poll interval (640us limit); 20% idle-time target would require 480000 frames/s.
Changes:
- Use bounded fast SD state chaining for one-sector triple stress requests, retaining original CRC/data/ownership and timing checks. Skip duplicate DMA checkpoint after the entire 2048-read workload is complete. No change to daily SD policy or DAC safe sequencing.
- Require measured >=384000 frames/s as well as successful workload/cleanup before muted FLAC32 runtime admission; log separate 480000 frames/s headroom flag. The test is still compact-memory decoding and static silence, not real SD file PCM or wire qualification.
- Update host tests with fast flag assertion and six rate boundary assertions; run eleven test scripts (see release_evidence).
- SDK exact main HEAD and previous submodule/patch snapshot unchanged; generated sdkconfig.h byte-identical to baseline. Build incremental using verified recovered environment. Hardware performance improvement not yet measured.
