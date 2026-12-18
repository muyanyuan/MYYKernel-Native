# Bundled CC0 minimp3 dependency
The user-provided prepared `minimp3_myy.h` is bundled unmodified. Its upstream SHA-256 record is kept in `UPSTREAM_SHA256.txt` (reported upstream hash, not independently fetched). The prepared header SHA256 is `5d89aaf085f5e3f9935035c056fd0e0b65c7fe650c53a98d17ec9b6b2edf2ab0`.
Upstream: https://github.com/lieff/minimp3 (CC0 notice retained in header).
Static scratch uses `MYY_MP3_SCRATCH_ATTR`; single foreground decoder owner only. Do not replace with an unprepared header. `MYY_MP3_PLAYER` defaults ON when the header exists. `tools/prepare_minimp3.py` remains available for reviewed updates.
