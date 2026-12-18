# MYYKernel Native 0.12.0 — native WAV source PCM

Base: hardware-qualified 0.11.4. Native/no FreeRTOS, read-only media. Original desktop and existing diagnostic suites are retained.

## Run
1. Keep the previous reference music file on the card (the resident storage service requires its full-file baseline and SD qualification).
2. Put exactly one ordinary PCM WAV at the root as `MYYPLAY.WAV`. Use the separate fixture ZIP or `python tools/check_wav_pcm.py --generate fixtures`.
3. Build with the existing ESP32-S31 project and default flags, flash, then capture the serial log until after the storage/audio/preempt suites and `MYYK WAV RESULT`. The source is streamed, not loaded whole.
4. Default is digital-only (DAC ASP/HP off). For explicit low-level listening with a 48 kHz file only, build with `-DMYY_WAV_ANALOG=ON`. Use the provided low-amplitude test, initially a dummy load or headphones off-ear. The fixed DAC volume uses tone level 1 (-53 dB); no volume gain, no user-volume override. Other rates remain digital-only. Analog output is not hardware-qualified yet. Do not infer actual acoustic levels from register values.
5. Compare `DATA_CRC` and `SLOT_CRC` with `python tools/check_wav_pcm.py X:/MYYPLAY.WAV`. They cover valid source frames and left-aligned stereo 32-bit slot bytes respectively, not padding or wire signals. No `MYYPLAY.WAV` means skip. The player attempts the marker once per boot; media key cancels if the existing power-key model dispatches POWER_MEDIA. Reboot to play another file; pause/seek and track list UI are not yet connected.

## Supported
- RIFF little-endian PCM, PCM WAVE_FORMAT_EXTENSIBLE with equal container/valid bits and standard mono/stereo masks.
- 16/24-bit packed, 1/2 channels, 32/44.1/48/88.2/96/176.4/192 kHz. Mono duplicates exactly into both slots; no resampling, gain, dither or sample rounding.
- Chunk sizes, alignment, odd padding, RIFF limits, data bounds, read errors; no compressed/float/RF64/32-bit container or arbitrary channel maps.
- Reuse resident 64 KiB file cache, 16 KiB IDMAC, existing 32 x 2 KiB PCM ring. Source chunk <=256 frames; tail padded with zeros; normal EOF waits for actual retired blocks. Sample CRCs separate from synthetic suite. Source reads remain synchronous with hardware CRC/descriptor checks; no fully async SD thread. WAV refill caps at 4 data blocks per poll; active main-loop delay capped to 500 us. The worst SD access can still cause underrun; failures are reported and do not fake a pass.
- Opt-in 48k analog startup uses silence prefix, existing low-level DAC power/mute sequence, checks DMA progress while filling silence; normal end/explicit cancel soft-mutes with zero-fill, faults assert reset. Actual wire/analog output is unverified. No change to old tone behavior when WAV not running.

## Build flags
`MYY_WAV_PLAYER=ON` (default when all existing storage and native preempt gates enabled); `MYY_WAV_ANALOG=OFF` (default). `-DMYY_WAV_PLAYER=OFF` removes WAV integration. Existing `MYY_SD_AUDIO_OVERLAP`/`MYY_SD_RESIDENT` switches unchanged.

## Log examples (expected, not measured hardware)
```
MYYK 0.12.0 S31 native WAV source PCM RF off
MYYK WAV START NAME=MYYPLAY.WAV RATE=192000 BITS=24 CH=2 FRAMES=1920031 ANALOG_REQUEST=0 MODE=SOURCE_PCM
MYYK WAV RESULT=PASS REASON=EOF RATE=192000 BITS=24 CH=2 FRAMES=1920031 RETIRED=1920031 DATA_CRC=12885e08 SLOT_CRC=1097bd18 CRC_ERR=0 UNDERRUN=0 ... DMA_HZ=... WIRE=UNVERIFIED
```
Require RETIRED=FRAMES, CRCs match PC reference, no underrun/IRQ/CRC errors, and measured DMA cadence within 2% (clips >=0.5s); this is not an electrical wire verification.

## Validation
Host and declaration-only RV32 checks, not actual ESP-IDF target linking or S31 execution. See separate report.
