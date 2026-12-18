# MYYKernel-Native (ESP32-S31 Hi-Fi DAP Firmware)

Bare-metal / native dual-core audio player kernel for **ESP32-S31** paired with **CS43131** DAC, AMOLED 460×460 display, and SDMMC local library storage.

## Architecture

- **Core 0 (`AUDIO, UI`)**: Cooperative native audio pipeline (SDMMC IDMAC async read-ahead, zero-heap decoders, pure-integer DSP, I2S DMA feeder, CS43131 I2C control, input polling, `myy_store` flash persistence).
- **Core 1 (`RENDER`)**: Dedicated UI & frosted-glass compositor with TE-synchronized AMOLED refresh.

## Key Features

### Listening & Analog Output (CS43131)
- **60-level Volume Curve**: `0` = mute, `1..60` = `-59 dB .. 0 dB` (1 dB/step, cold-boot default `12` = `-48 dB`).
- **5-Mode DAC Digital Filter**: `FAST LIN`, `SLOW LIN`, `FAST MIN`, `SLOW MIN`, `NOS`.
- **Hardware Impedance Adaptation (`HPLOAD`)**: CS43131 DC impedance measurement with automatic 3-tier Class-H / HP_OUT full-scale gain selection (`<=50 Ω`, `51..120 Ω`, `121..999 Ω`) plus manual `HP GAIN` override (`AUTO / LOW 1V / MID 1.4V / HIGH 2V`).
- **Multi-rate Output**: 32 kHz – 384 kHz I2S + APLL clock support.

### Core 0 Audio DSP
- **5-Band Parametric Biquad EQ**: Pure-integer Q2.30 Direct Form I biquad engine (`OFF / BASS / VOCAL / POP / JAZZ / TREBLE`, Bit-Perfect bypass when `OFF` or at 352.8/384 kHz).
- **L/R Balance**: 13-step balance (`CENTER`, `L+1dB..L+6dB`, `R+1dB..R+6dB`).
- **Persistence**: Settings and playback state persisted in the `myy_store` flash partition.

### Supported Audio Formats
- **WAV**: 16 / 24 / 32-bit PCM & 32-bit IEEE Float (`tag=3` and `WAVE_FORMAT_EXTENSIBLE`), 32 kHz – 384 kHz.
- **FLAC**: 16 / 24 / 32-bit up to 384 kHz (with resident hi-res pipeline and MD5 verification).
- **MP3**: Full bitrate support with gapless LAME trim.
- **AIFF / AIF**: Uncompressed 16 / 24 / 32-bit Big-Endian PCM, 32 kHz – 384 kHz.
- **DSD64 / DSD128 / DSD256 (`.dsf` & `.dff`)**: Zero-heap 64-tap symmetric Kaiser FIR decimation to 88.2 / 176.4 kHz 24-bit stereo PCM with direct seek.

## Repository Layout

- `source/kernel/`: Core audio decoders (`wav_pcm`, `flac_pcm`, `mp3_decoder`, `dsd_pcm`, `audio_dsp`), persistence, and kernel primitives.
- `source/ports/s31/`: ESP32-S31 port (`i2s_probe`, `dac_probe`, `wav_source`, `amoled_probe`, `idf_probe` CMake project).
- `source/graphics/`: AMOLED renderer, frosted-glass blur, and UI components.
- `source/tests/`: Host unit & regression test suites.
- `source/tools/`: Build and persistence audit scripts (`audit_persistence_build.py`).
- `sdk/`: Local ESP-IDF v6.1 patch and untracked component overlay.
- `build_reference/`: Reference `sdkconfig`, `sdkconfig.h`, and `player_flags.json`.

## Build & Flash

Requires an activated ESP-IDF v6.1 environment targeting `esp32s31`:

```bash
# Build
python build_player.py

# Static persistence audit
python source/tools/audit_persistence_build.py output/build

# Flash APP partition only (preserves bootloader, partition table, and myy_store)
python -m esptool --chip esp32s31 -p <PORT> -b 460800 --before default-reset --after hard-reset --no-stub \
  write-flash --flash-mode dio --flash-size 16MB --flash-freq 80m 0x10000 output/build/myy_s31_native_probe.bin
```
