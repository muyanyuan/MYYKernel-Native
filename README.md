# MYYKernel-Native（ESP32-S31 Hi-Fi 便携音频播放器内核）

面向 **ESP32-S31** 平台的双核原生音频播放器内核，搭配 **CS43131** DAC、460×460 AMOLED 显示屏与 SDMMC 本地曲库存储。

## 双核架构

- **Core 0（`AUDIO, UI`）**：协作式原生音频管线，负责 SDMMC IDMAC 异步预读、零堆分配音频解码、纯定点 DSP、I2S DMA 音频馈送、CS43131 I2C 控制、按键/触摸轮询以及 `myy_store` Flash 持久化。
- **Core 1（`RENDER`）**：专职 UI 与毛玻璃模糊渲染合成，配合 TE 信号实现无撕裂 AMOLED 刷新。

## 核心特性

### 听音与模拟输出（CS43131）
- **60 级音量曲线**：`0` 为静音，`1..60` 对应 `-59 dB .. 0 dB`（1 dB 步进，冷启动默认 `12` 即 `-48 dB`）。
- **5 档 DAC 数字滤波**：支持 `FAST LIN`、`SLOW LIN`、`FAST MIN`、`SLOW MIN`、`NOS` 实时切换。
- **硬件耳机阻抗适配（`HPLOAD`）**：启动时自动调用 CS43131 DC 阻抗检测，按 `<=50 Ω`、`51..120 Ω`、`121..999 Ω` 三档自动匹配 Class-H 与 HP_OUT 满幅输出电压，同时支持 `HP GAIN` 手动挡位（`AUTO / LOW 1V / MID 1.4V / HIGH 2V`）。
- **全采样率时钟支持**：支持 32 kHz – 384 kHz I2S 与 APLL 精密时钟输出。

### Core 0 纯定点音频 DSP
- **5 段参量均衡器（Biquad EQ）**：纯整数 Q2.30 Direct Form I 滤波器，内置 6 档预设（`OFF / BASS / VOCAL / POP / JAZZ / TREBLE`），`OFF` 档与 352.8/384 kHz 采样率自动 Bit-Perfect 直通，零 Core 1 渲染负担。
- **13 档左右声道平衡**：支持 `CENTER`、`L+1dB..L+6dB`、`R+1dB..R+6dB`。
- **掉电持久化**：当前曲目、播放进度、音量、主题色、增益、滤波器、EQ 与左右平衡均持久化保存于 `myy_store` 分区。

### 支持的音频格式
- **WAV**：16 / 24 / 32-bit PCM 与 32-bit IEEE Float（支持标准 `tag=3` 及 `WAVE_FORMAT_EXTENSIBLE`），32 kHz – 384 kHz。
- **FLAC**：16 / 24 / 32-bit，最高 384 kHz（支持常驻高解析管线与 MD5 校验）。
- **MP3**：全码率支持与 LAME Gapless 无缝衔接。
- **AIFF / AIF**：未压缩 16 / 24 / 32-bit 大端 PCM，32 kHz – 384 kHz。
- **DSD64 / DSD128 / DSD256（`.dsf` 与 `.dff`）**：零堆分配 64 阶对称 Kaiser FIR 查找表抽取为 88.2 / 176.4 kHz 24-bit 立体声 PCM，完整兼容音量、EQ、平衡、滤波器与进度条 Seek。

## 目录结构

- `source/kernel/`：核心音频解码器（`wav_pcm`、`flac_pcm`、`mp3_decoder`、`dsd_pcm`、`audio_dsp`）、持久化与内核基础模块。
- `source/ports/s31/`：ESP32-S31 硬件移植层（`i2s_probe`、`dac_probe`、`wav_source`、`amoled_probe` 及 `idf_probe` CMake 工程）。
- `source/graphics/`：AMOLED 渲染器、毛玻璃模糊与桌面/播放器 UI。
- `source/tests/`：宿主机单元测试与回归验证脚本。
- `source/tools/`：构建与持久化静态审计工具（`audit_persistence_build.py`）。
- `sdk/`：本地 ESP-IDF v6.1 补丁与附加组件。
- `build_reference/`：复现编译所需的 `sdkconfig`、`sdkconfig.h` 与 `player_flags.json`。

## 编译与刷写

需先激活面向 `esp32s31` 的 ESP-IDF v6.1 编译环境：

```bash
# 编译固件
python build_player.py

# 静态持久化与分区安全审计
python source/tools/audit_persistence_build.py output/build

# 仅刷写 APP 分区（保留 bootloader、分区表及 myy_store 曲库与设置）
python -m esptool --chip esp32s31 -p <PORT> -b 460800 --before default-reset --after hard-reset --no-stub \
  write-flash --flash-mode dio --flash-size 16MB --flash-freq 80m 0x10000 output/build/myy_s31_native_probe.bin
```
