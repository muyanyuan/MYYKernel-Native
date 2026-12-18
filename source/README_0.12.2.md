# MYYKernel 0.12.2 MP3 integration candidate

**Not a self-contained MP3 build**: upstream minimp3.h could not be downloaded in the development container (DNS/download failed). The existing WAV/FLAC path is buildable with MP3 off; the new integration requires the external CC0 header. Actual decoder compilation and audio correctness/real-time tests are pending. Do not treat mock tests as decoding validation.

## Prepare before building (PC)
1. Extract project. In the project root (contains `tools`, `kernel`, `ports`), run `python tools/prepare_minimp3.py --download`. Alternatively obtain https://raw.githubusercontent.com/lieff/minimp3/master/minimp3.h and use `python tools/prepare_minimp3.py /path/to/minimp3.h`.
2. Verify `third_party/minimp3/minimp3_myy.h` and `UPSTREAM_SHA256.txt` exist. The preparation script moves large decode scratch into static storage (PSRAM on S31), not the 8KiB root stack. Review the upstream source and record its version/hash. This is a single-owner non-reentrant adapter. It retains the CC0 notice. The header is not supplied in this ZIP. The script has not been run against the actual upstream file here.
3. Repack the whole project directory and import in MYY Bin Builder, clean build, pass `-DMYY_MP3_PLAYER=ON` explicitly. Without generated header the default is OFF; explicitly enabling without it fails configuration. Check `MYYK MP3 BUILD=ON BACKEND=MINIMP3 ...` in startup log.
4. Keep the original storage CRC baseline song in Kugou Box. Remove `MYYPLAY.WAV` and `MYYPLAY.FLAC` from TF root; copy a single fixture as `/MYYPLAY.MP3`. Start with 44100_cbr. Analog remains OFF. Existing suites run first.
5. Expected candidate success: `MYYK MP3 START ... RATE=44100 BITS=24 CH=2 FRAMES=133632`, `MYYK MP3 RESULT=PASS REASON=EOF ... FRAMES=133632 RETIRED=133632 ... CRC_ERR=0 UNDERRUN=0 IRQ_FAULT=0 ... WIRE=UNVERIFIED` and `MYYK MP3 INTEGRITY MPEG_FRAMES=116 GAPLESS=OFF SOURCE_CRC=UNAVAILABLE PCM_BITS=24`. This is an acceptance target, not observed output. The PCM CRC is not predetermined until actual decoder output is checked. MP3 is lossy; 24-bit output does not recover lost precision.

Scope: MPEG-1 Layer III 32/44.1/48 kHz, CBR/VBR with stable channels/rate, ID3v2 leading and ID3v1 trailing skip, strict contiguous frame scan (32 MiB file limit, synchronous startup scan, not a library scan). No MPEG-2/2.5, free-format, APE tags, arbitrary sync recovery, metadata extraction, Xing/VBRI interpretation, gapless trim, analog output, multithreaded decoder, or UI controls. All encoded frames counted, including any padding/delay and metadata frame. Uses scalar float minimp3 + native FPU, rounded and saturated to signed 24-bit PCM, no resampling. PSRAM scratch/sample memory and SRAM decoder state not yet linked on S31. For WAV/FLAC set MP3 OFF to keep their original memory footprint. Root stack usage requires actual decoder compile/measurement. The scan feeds watchdog on reads but may block UI while scanning larger files.

## Host validation with actual dependency (not performed here)
```
cc -std=c11 -O3 -ffp-contract=off -Ikernel -Ithird_party/minimp3 kernel/mp3_stream.c kernel/mp3_decoder.c tests/mp3_decode_cli.c -o mp3_decode
./mp3_decode MYYPLAY.MP3 output.s24le
```
Check output duration, compare independently decoded PCM (lossy decoder rounding may differ). For the supplied no-Xing fixtures, raw output length = logged PCM frames * channels * 3. Do not require CRC equality to WAV source. For target build inspect stack usage (`-fstack-usage`) and internal RAM/PSRAM map before flashing; static scratch patch reduces but does not prove stack bound.

## Tests actually executed
Original `tests/run.sh` with MP3 disabled exit 0, including 102 FLAC vectors and WAV tests. Three real MP3 header/length scans, UBSan, clipping/NaN/Inf tests, exFAT file adapter with MOCK decoder, failure no publication and EOF; RV32 Clang two uint32_t models, MP3 parser and source objects with stub hardware declarations. Not full Espressif SDK link or actual MP3 decoding. No physical output tests.
