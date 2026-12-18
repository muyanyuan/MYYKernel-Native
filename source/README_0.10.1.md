# MYYKernel Native 0.10.1 — Memory & CPU Profiler

基线：0.10 Resident（用户实机九组通过；384kHz/60s: 90005 blocks, 543 max ISR cycles, 2 permille, MIN_AHEAD=20, CRC_ERR=0, UNDERRUN=0; 612/612 render, TE faults=0）。此次只增加诊断，不改变 DMA 描述符、PCM 内容、DAC 时序、UI 布局、时钟或调度优先级。不新增 FreeRTOS，不打开模拟输出。

## 构建/测试
用 MYY Bin Builder 导入完整 ZIP，项目 `ports/s31/idf_probe`；第一次保持原默认配置（9 个数字测试、自动 UI、关闭故障注入和 300 秒额外测试）。保留 0.10 作回退。不要接耳机进行数字压力测试。测试套件结束后手动打开/返回应用、按键、息屏/亮屏，收集启动到套件后至少两次心跳的完整串口日志。

### 新增日志（格式，非实测值）
- `MYYK MEM PHYS ...` 芯片报告的 PSRAM 字节数、标称 SRAM、链接 EXT_BSS 范围及大小；`HEAP=UNINITIALIZED FREE=UNKNOWN LARGEST=UNKNOWN` 是当前设计的真实限制。未初始化 SDK heap，PSRAM 用 MEMMAP 映射。绝不能把芯片容量减静态数组之和当可分配堆内存。
- `MYYK MEM LINK ...` 弱链接符号 BSS/DATA 范围，VALID=0 表示符号不存在或范围无效。必须结合 ELF 链接报告；这些区间不是完整 SRAM 占用。
- `MYYK MEM BOOT ...` 2MiB PSRAM 测试池、两核 IRQ 栈和测试任务栈预留。没有栈高水位测量。测试池目前未回收。
- `MYYK MEM AUDIO ...` PCM 缓冲池、DMA 描述符、静音缓冲、CRC 表和元数据 sizeof。
- `MYYK MEM DISPLAY ...` 显示帧、patch、矩形暂存、玻璃背景/缓存、描述符和 tile 的 sizeof。各行只是分类的静态子集，勿与 EXT_BSS 相加；对齐填充与其他静态对象由链接报告反映。
- 每个数字测试增加 `MYYK AUDIO PROFILE RATE=... POLLS=... ACTIVE_POLL_MAX_GAP=... PRODUCER_WALL_PM=... PRODUCER_NET_PM=... ISR_PM=... MEASURED_COMBINED_PM=... SCOPE=PRODUCER_AND_ISR_ONLY`。
  - 活跃 poll 间隔在每个采样率启动时重置，不含测试完成后的空闲心跳；周期换算以 320MHz 为前提。
  - producer 包括无数据可生产的检查、生成和 CRC，累计墙钟时间，减去窗口内已测得的 ISR 函数体周期得到 NET 近似值。COMBINED = NET + ISR；未包括异常入口/退出的所有成本、调度器、音频状态检查、初始化、结束尾部校验、TF 卡及真实解码。不可称为整个播放器的 CPU 使用率。
  - 各 PM 为千分比，10=1%，小数截断；失败案例的 ISR 统计可能不完整。
- 非活跃状态周期日志 `MYYK CPU PROFILE CORE0_SERVICE_PM=... CORE1_SERVICE_PM=... LAST_ACTIVE_CORE0_PM=... CORE1_PEAK_PM=... VALID_MASK=... WINDOW=APPROX_1S SCOPE=ROOT_CALLBACK_WALL_NOT_IDLE_RESIDENCY`。
  - 使用每核 mcycle、常驻调度器最外层回调累计墙钟时间，避免 UI 中嵌套音频回调重复计算。包含回调内部阻塞/IRQ，不含回调之外的调度开销和忙等。现有 ROM delay 是忙等，并非 WFI，所以不能把其余时间称为真正硬件空闲或省电。
  - CORE0/1 为各自最近完成的约1秒窗口；不同核窗口非同步。LAST_ACTIVE_CORE0 为最近一个连续活跃套件窗口（可能跨采样率切换）；CORE1_PEAK 为渲染工作线程启动以来最大窗口。VALID_MASK 位0/1/2/3 对应四个字段；0 值且对应位未置位意味着未取样。打印动作保持在原非活跃日志中，避免额外活跃期串口干扰。

### ELF 链接审计（在完整构建环境运行）
```
cd ports/s31/idf_probe
idf.py size
idf.py size-components
python ../../../tools/memory_audit.py build/myy_s31_native_probe.elf --map build/myy_s31_native_probe.map
```
保存输出。脚本只读 ELF32 little-endian 的 SHF_ALLOC sections 和 GNU map Memory Configuration，不进行错误的虚拟地址别名求和，也不自动推导剩余可分配空间。若构建路径不同，指定实际 ELF/map 路径。

### 验收
PASS_MASK=1ff，VERIFIED==BLOCKS，CRC_ERR=UNDERRUN=SRAM_ERR=HUNG=FAULT=0，TE misses/late/overrun=0；ISR 占用及 MIN_AHEAD 与 0.10 比较；附上全部 MEM/AUDIO PROFILE/CPU PROFILE 和链接报告。下一版再根据实测决定测试池回收、SRAM 分配器、真正的栈水位和抢占式调度。未改变 64KiB PCM 池，也未增加无线/TF/解码器。

### 当前测试边界
主机回归、UBSan、调度与统计模型、S31 服务层后缀语法检查、RV32 virt ELF 构建及 ELF 审计脚本通过。缺少 ESP32-S31 专用 SDK/工具链，未编译完整 S31 固件；没有 QEMU 可执行程序或实机测试。硬件相关新统计仍需要实机验证。实际 SRAM 剩余及最大连续块仍未知。
