# MYYKernel Native 0.08.9 — MYYOS desktop launcher probe

基于已上板的 0.08.8.2。默认启动原生桌面：MUSIC / SETUP / ABOUT 三个入口，点击后中央毛玻璃卡片滑入、淡入，右滑或点击左上角返回。SETUP 中点击 UI ACCENT 可切换蓝/粉色应用卡片色调（仅内存中保存，重启复位）。MUSIC 明确标记 AUDIO NOT LINKED，不访问 DAC、文件系统或音频输出。ABOUT 显示本设备型号、双核、16MB PSRAM（固定板卡描述）。英文位图字体不需要字体分区。

Core0 独占输入及桌面状态，Core1 独占渲染/TE/SPI DMA，继续使用 acquire/release 单槽邮箱；只提交最新场景，失败不回收缓冲。保持 0.08.8.2 CPU 精确毛玻璃缓存及硬件 PPA 诊断，不把非逐像素一致的 PPA 缩放输出用于显示。原双窗口路径保留，可在 amoled_probe.c 的 MYY_DESKTOP_MODE 改为 0 后重新编译。保留原 RTC 看门狗、分区表、40MHz DMA、TE 扫描避让。

## 显示更新

启动全屏绘制一次。动画更新固定中央 224×104 区域（x=118,y=178），分为两块 224×52，共 46592 字节，分别 23296 字节；均满足偶数窗口边界及 DMA 长度对齐、描述符数量限制。使用既有同批 TE 流程，当前实测周期附近软件模型存在安全窗口；实际屏幕扫描相位未知，不能保证完全无撕裂或指定帧率。150ms 二次缓动的状态变化时间不是实测显示完成时间。没有改用全屏动画、没有引入 FreeRTOS 或 LVGL。此为启动器探针，不是完整应用框架，原生音频和文件系统待移植。

## Windows ESP-IDF v6.1

```powershell
cd MYYKernel-Native-0.08.9/ports/s31/idf_probe
idf.py set-target esp32s31
idf.py build
```

确认既有 16MB 完整备份和 factory 备份仍可用、安全启动/加密状态及镜像符合原有分区配置后，仅烧录 factory：

```powershell
python -m esptool --chip esp32s31 -p COM3 -b 460800 write-flash 0x10000 build/myy_s31_native_probe.bin
idf.py -p COM3 monitor
```

不要擦除 Flash 或覆盖原 Bootloader、字体及分区表。

## 真机验收

等待 `MYYK DESKTOP READY`；分别进入三页，右滑返回，点击返回箭头，设置页点击 UI ACCENT，重复快速切换。观察显示是否正确、有无撕裂和重启。串口 `MYYK DESKTOP app=... progress=... accent=... opens=... backs=... accents=... frames=... render_max_cycles=...`；app=0/1/2/3 对应桌面/音乐/设置/关于，progress=0..255。原有 SMP、TE、SCAN 指标继续输出。`moves` 在桌面模式为 0 是预期的（桌面没有拖动窗口）。

## 验证

运行 `sh tests/run.sh`（主机 UBSan 回归），以及 `IDF_PATH=... CC=... sh ports/s31/verify_port.sh`（S31 目标文件和重定位链接）。实际结果见 TEST_RESULTS.txt。尚未完成完整 ESP-IDF 固件链接及真机桌面测试；本包是源代码，不是可直接烧录的 bin。
