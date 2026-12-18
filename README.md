# MYYKernel-Native（ESP32-S31 16MB 完整分区原生音频播放器内核）

面向 **ESP32-S31（16MB Flash + 16MB Octal PSRAM）** 的双核原生 Hi-Fi 音频播放器完整源码，包含完整的 **16MB Flash 分区定义**（Bootloader、自定义 16MB 分区表、`factory` 固件、`myy_store` 持久化分区及兼容分区布局），搭配 **CS43131** DAC、460×460 AMOLED 显示屏与 SDMMC 本地曲库存储。

---

## 系统架构说明

MYYKernel-Native 采用**原生双核非对称隔离架构**，将音频实时性、UI 毛玻璃流畅度与 Flash 持久化安全解耦：

- **Core 0（`AUDIO + UI 控制核`）**
  - 独占全部音频外设与存储总线（SDMMC IDMAC、I2S0 AHB DMA、CS43131 I2C1、触摸/PMU 按键 I2C0）。
  - 所有音频解码器与 DSP 均采用**静态内存 / 零运行时堆分配**设计，Core 0 运行栈严格控制在 8 KiB 安全边界内（实测峰值约 3.5 KiB）。
  - 仅在空闲周期执行后台曲库校验（`BACKGROUND_VERIFY`）与异步预读，避免阻塞 I2S DMA 供数。
- **Core 1（`RENDER 渲染核`）**
  - 专职负责 460×460 AMOLED 界面合成、毛玻璃背景模糊缓存与局部脏区刷新，不参与任何音频解码或 DSP 运算，保证拖动进度条、切歌、打开毛玻璃设置页时音画互不干扰。
  - 配合 GPIO35 TE（Tearing Effect）信号进行行扫同步，消除画面撕裂。
- **双核安全点持久化（`Safe-Point Flash Persistence`）**
  - 写入 `myy_store` Flash 分区前，Core 0 通知 Core 1 进入 IRAM 安全点停泊（`myy_player_flash_render_checkpoint`），并在暂停 I2S/SPI 冲突路径后执行无 OS 原子擦写，确保掉电或高负载下 Flash 缓存绝对安全。

### 双核系统架构图

```mermaid
flowchart TB
    subgraph C0["Core 0: 音频与控制核 (AUDIO / UI / STORAGE)"]
        SD["SDMMC 4-bit IDMAC\n异步双窗 / 高解析8窗预读"]
        DEC["统一零堆解码层\nWAV / FLAC / MP3 / AIFF / DSD"]
        DSP["Core 0 纯定点 DSP\n5段 Q2.30 Biquad EQ + 13档平衡"]
        I2S["I2S0 AHB DMA 环形池\nXTAL / APLL 32k-384k 精密时钟"]
        DACCTL["CS43131 I2C1 控制\n60级音量 / 5档滤波 / HPLOAD阻抗适配"]
        INPUT["I2C0 输入轮询\nCST820 触摸 + PMU 实体按键"]
        PERSIST["myy_store 持久化控制器\n安全点双核停泊写入"]

        SD --> DEC --> DSP --> I2S
        INPUT --> PERSIST
        INPUT --> DACCTL
    end

    subgraph C1["Core 1: 专职渲染核 (RENDER)"]
        MAIL["无锁渲染邮箱\nUI 状态快照"]
        GLASS["毛玻璃模糊与窗口合成器\nPSRAM 帧缓冲 + 局部脏区合并"]
        TE["GPIO35 TE 帧同步\nQSPI AMOLED 460x460 刷新"]

        MAIL --> GLASS --> TE
    end

    subgraph HW["硬件外设层"]
        SDCARD["TF / SD 卡曲库"]
        CS43131["CS43131 DAC\n耳机模拟输出"]
        AMOLED["460x460 AMOLED 屏"]
        FLASH["16MB SPI Flash\nmyy_store 1MB"]
    end

    SDCARD --> SD
    I2S --> CS43131
    DACCTL --> CS43131
    C0 -->|"状态通知 / 安全点同步"| MAIL
    TE --> AMOLED
    PERSIST <--> FLASH
```

---

## 音频解码与 DSP 数据流图

```mermaid
flowchart LR
    A["SD 卡音频文件"] --> B{"格式识别与路由"}
    B -->|".WAV"| C1["PCM 16/24/32-bit\nIEEE Float 32-bit\n(纯整数位转换)"]
    B -->|".FLAC"| C2["FLAC 16/24/32-bit\n最高 384 kHz\n高解析常驻管线 + MD5"]
    B -->|".MP3"| C3["minimp3 24-bit\nLAME Gapless 裁剪"]
    B -->|".AIF / .AIFF"| C4["大端 PCM 16/24/32-bit\n80-bit 扩展采样率解析"]
    B -->|".DSF / .DFF"| C5["DSD64 / 128 / 256\n64阶对称 Kaiser FIR\n抽取为 88.2 / 176.4 kHz 24-bit"]

    C1 --> D["统一 32-bit 立体声 PCM 槽位"]
    C2 --> D
    C3 --> D
    C4 --> D
    C5 --> D

    D --> E{"Core 0 DSP 处理\n(Bit-Perfect 判断)"}
    E -->|"OFF 或 >=352.8 kHz"| F["Bit-Perfect 零修改直通"]
    E -->|"32k - 192k 且启用"| G["Q2.30 5段 Biquad EQ\n+ 13档 L/R 声道平衡"]

    F --> H["I2S0 DMA 输出"]
    G --> H
    H --> I["CS43131 DAC\n60级音量 / 5档滤波 / Class-H 阻抗自适应"]
```

---

## 核心特性说明

### 1. 听音与模拟输出（CS43131）
| 模块 | 能力规格 | 说明 |
| :--- | :--- | :--- |
| **音量控制** | 60 级（`0` 静音，`1..60` = `-59..0 dB`） | 1 dB 线性步进，冷启动安全默认 `12`（`-48 dB`），播放中实时平滑调节 |
| **DAC 数字滤波** | 5 档模式 | `FAST LIN` / `SLOW LIN` / `FAST MIN` / `SLOW MIN` / `NOS`，设置页实时切换 |
| **耳机阻抗适配** | CS43131 硬件 `HPLOAD` 实测 | 自动测得负载阻抗并分三档匹配 Class-H 与 HP_OUT 满幅电平（`<=50Ω`、`51-120Ω`、`121-999Ω`） |
| **手动增益覆盖** | 4 档 `HP GAIN` | `AUTO`（自动阻抗适配）/ `LOW 1V` / `MID 1.4V` / `HIGH 2V` |
| **时钟与采样率** | 32 / 44.1 / 48 / 88.2 / 96 / 176.4 / 192 / 352.8 / 384 kHz | 低采样率由 XTAL 分频，176.4k 及以上由硬件 APLL 精密锁相 |

### 2. Core 0 纯定点音频 DSP
- **5 段参量均衡器（Biquad EQ）**：纯整数 Q2.30 Direct Form I 实现，零 FPU 陷入、零堆分配；内置 `OFF / BASS / VOCAL / POP / JAZZ / TREBLE` 6 档预设，覆盖 32k–192k 全采样率系数表。
- **Bit-Perfect 直通保护**：当 EQ 与平衡均关闭，或播放 352.8 / 384 kHz 超高解析曲目时，自动完全旁路 DSP，保证原始样本逐位透传。
- **13 档左右声道平衡**：支持 `CENTER`、`L+1dB..L+6dB`、`R+1dB..R+6dB` 精细偏置补偿。
- **全状态掉电持久化**：当前曲目、播放进度、音量、主题色、增益、DAC 滤波、EQ、左右平衡及最多 16,384 首曲库索引均持久化于 `myy_store`。

### 3. 全格式本地解码支持
| 格式 | 扩展名 | 采样率 / 规格 | 特性 |
| :--- | :--- | :--- | :--- |
| **WAV** | `.wav` | 16 / 24 / 32-bit PCM & 32-bit IEEE Float（32k–384k） | 支持标准 `tag=3` 及 `WAVE_FORMAT_EXTENSIBLE` 浮点格式 |
| **FLAC** | `.flac` | 16 / 24 / 32-bit（32k–384k） | 高解析 8 窗异步预读管线、帧 CRC 与流 MD5 校验 |
| **MP3** | `.mp3` | 全码率（CBR / VBR） | `minimp3` 24-bit 输出、LAME Gapless 首尾静音精确裁剪、下一曲预加载 |
| **AIFF** | `.aif` / `.aiff` | 16 / 24 / 32-bit Big-Endian PCM（32k–384k） | 原生 80-bit IEEE 扩展精度采样率解析与直接 Seek |
| **DSD** | `.dsf` / `.dff` | DSD64 / DSD128 / DSD256（2.8 / 5.6 / 11.2 MHz） | 64 阶对称 Kaiser FIR 4 KiB 查找表抽取为 88.2 / 176.4 kHz 24-bit PCM，支持进度条 Seek，无 DoP 爆音 |

---

## 16MB Flash 完整分区结构

定义文件位于 `source/ports/s31/idf_probe/partitions.csv`，并在 `source/ports/s31/player_flash.c` 启动时强制校验分区布局与 MD5：

```mermaid
flowchart LR
    P0["0x002000\nBootloader\n24 KB"] --> P1["0x008000\nPartition Table\n4 KB (MD5)"]
    P1 --> P2["0x009000\nnvs + phy_init\n28 KB"]
    P2 --> P3["0x010000\nfactory (主固件)\n3 MB"]
    P3 --> P4["0x310000\nmyy_store (持久化)\n1 MB"]
    P4 --> P5["0x410000\ncdrom (预留)\n1984 KB"]
    P5 --> P6["0x600000\nfont (预留)\n6 MB"]
    P6 --> P7["0xC00000\nota_0 (预留OTA)\n4 MB"]
```

| 分区名 | 类型 / 子类型 | 起始偏移 | 大小 | 说明 |
| :--- | :--- | :--- | :--- | :--- |
| `bootloader` | 2nd stage bootloader | `0x002000` | `24 KB` | ESP-IDF v6.1 双核引导程序 |
| `partition_table` | Partition table (MD5) | `0x008000` | `4 KB` | 16MB 自定义分区表 |
| `nvs` | `data` / `nvs` | `0x009000` | `24 KB` | NVS 系统数据区 |
| `phy_init` | `data` / `phy` | `0x00f000` | `4 KB` | 射频校准区 |
| `factory` | `app` / `factory` | `0x010000` | `3 MB` | **MYYKernel-Native 主固件分区** |
| `myy_store` | `data` / `0x40` | `0x310000` | `1 MB` | **曲库索引缓存与播放器设置持久化分区** |
| `cdrom` | `data` / `66` (`0x42`) | `0x410000` | `1984 KB` | 预留只读数据分区 |
| `font` | `data` / `65` (`0x41`) | `0x600000` | `6 MB` | 预留字库分区 |
| `ota_0` | `app` / `ota_0` | `0xc00000` | `4 MB` | 预留 OTA 应用分区 |

---

## 目录结构

- `source/kernel/`：核心音频解码器（`wav_pcm`、`flac_pcm`、`mp3_decoder`、`dsd_pcm`、`audio_dsp`）、持久化与内核基础模块。
- `source/ports/s31/`：ESP32-S31 硬件移植层（`i2s_probe`、`dac_probe`、`wav_source`、`amoled_probe`、`player_flash` 及 `idf_probe` 16MB 工程配置与 `partitions.csv`）。
- `source/graphics/`：AMOLED 渲染器、毛玻璃模糊与桌面/播放器 UI。
- `source/tests/`：宿主机单元测试与回归验证脚本。
- `source/tools/`：构建与持久化静态审计工具（`audit_persistence_build.py`）。
- `sdk/`：本地 ESP-IDF v6.1 补丁与附加组件。
- `build_reference/`：复现编译所需的 `sdkconfig`、`sdkconfig.h` 与 `player_flags.json`。

---

## 编译与刷写

需先激活面向 `esp32s31` 的 ESP-IDF v6.1 编译环境：

```bash
# 1. 编译完整固件（同步生成 bootloader.bin、partition-table.bin 与 myy_s31_native_probe.bin）
python build_player.py

# 2. 静态分区布局、MD5 与持久化安全审计
python source/tools/audit_persistence_build.py output/build
```

### 首次完整刷写（16MB 分区初始化：Bootloader + 分区表 + 主固件）

```bash
python -m esptool --chip esp32s31 -p <PORT> -b 460800 --before default-reset --after hard-reset --no-stub \
  write-flash --flash-mode dio --flash-size 16MB --flash-freq 80m \
  0x2000  output/build/bootloader/bootloader.bin \
  0x8000  output/build/partition_table/partition-table.bin \
  0x10000 output/build/myy_s31_native_probe.bin
```

### 日常升级（仅更新 `factory` 主固件，保留 `myy_store` 曲库与设置）

```bash
python -m esptool --chip esp32s31 -p <PORT> -b 460800 --before default-reset --after hard-reset --no-stub \
  write-flash --flash-mode dio --flash-size 16MB --flash-freq 80m \
  0x10000 output/build/myy_s31_native_probe.bin
```
