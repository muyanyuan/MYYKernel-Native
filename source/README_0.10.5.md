# MYYKernel Native 0.10.5 — Resident Event & WFI Qualification

## 基线
用户 0.10.4 真机：9/9 音频通过，384 kHz / 60 s 90002 blocks、CRC/UNDERRUN=0、MIN_AHEAD=21，IRQ 主体最大544 cycles、扩展 trap 最大726 cycles，双核 FPU PASS，常驻栈 guard 均1。Core0 活跃服务52.3%、静态服务11.2%，静态 DELAY_PM=887（原忙等）。本版建立 WFI 路径，不承诺功耗下降比例。

## 变更
- 两核启动抢占测试和内存归还完成后，Core0 单独重新配置已经实机验证的 SYSTIMER 16 MHz、两个1ms周期比较器。保留原 CLIC 18/19 timer/IPI 路由。常驻阶段 timer/IPI 只确认并返回当前 trap 帧，不会进入已退役的启动调度器，也不计入启动测试计数。各核只写自己的 CLIC enable 和 SYSTIMER W1C 位；无共享寄存器 RMW 竞争。
- Core0 音频套件 active 时保持 0.10.4 的 500us 短延时和 PCM 服务，不使能运行时 timer CLIC 线；非 active 状态下，原 2/10ms 等待改为 WFI + 1ms 周期唤醒，按独立墙钟时间达到旧延时目标。Core1 原100us无任务轮询改为一次 WFI + 事件/定时器唤醒，再检查 render/panel mailbox。Core0 发布 render/panel job 后发 Core1 IPI；若 IPI 提前到达、被合并或恰好在 WFI 前消耗，mailbox 仍保留，下一1ms timer tick 兜底。渲染中的 Core1 不启用新 timer/IPI 线。不是 tickless，也不是完整事件驱动内核。
- 进入 WFI 前先在 CPU 醒着时证明常驻 timer ISR 实际到达，最多4ms（且有迭代上限）。未通过即保留 ROM delay。每次 wait 保存/恢复原 MIE；退出后关闭本核对应 IRQ 线，清本核 timer 状态；保留可能新到达的 Core1 IPI。无 RTOS 新依赖。若 WFI 快速无中断返回连续8次，或 Core0 有界循环未达到延时目标，则本核持续回退。若 WFI 硬件彻底无法唤醒，软件本身无法在停机状态执行回退；保留原 watchdog，提供编译级关闭选项。
- UI 时间基准和 CPU profile 的窗口分母改用独立 SYSTIMER（16 MHz *20，32位回绕），避免 mcycle 在 WFI 时暂停导致时间变慢。任务/ISR 主体计算仍使用原 mcycle，音频自身时间基准不变。SYSTIMER 读取失败时本核 sticky fallback 到连续 mcycle epoch，同时禁用 WFI。没有动态调频或深度睡眠。
- 新增每核 WFI 路径墙钟、路径内 mcycle 变化、ROM忙等墙钟及累计 timer/IPI/异常/回退计数。每核三个千分比一次32位原子发布；约1秒窗口独立。WFI_PATH_PM 包含入口/出口附近及唤醒 IRQ，不是精确硬件休眠率；WFI_MCYCLE_PM 是路径内周期数相对墙钟的比值，不代表真实 CPU busy。DELAY_PM 仍为调度等待墙钟，但本版包含 WFI，不可再全部称为忙等。需要外部电流测量确认功耗。
- 不改变 PCM、DAC、I2S、DMA、TE、图形、触摸解码、输入期限、arena 和 FPU trap 文件。新增小型计数结构与代码，无大型缓冲；实际 ELF 增量待用户审计。硬件 I2C、GPIO 唤醒、音频 DMA 唤醒、运行时独立任务抢占、SIMD 及无线仍未接入。

## 构建、回退
MYY Bin Builder：导入此完整 ZIP，入口 `ports/s31/idf_probe`，保持以前 S31 SDK 及编译选项。默认两核启用 WFI。若卡在 UI/音频测试或息屏亮屏异常，清 CMake 缓存，用下列选项隔离：
- `-DMYY_RESIDENT_WFI=OFF`：两核回到 ROM delay 和原 mcycle UI 时基，不重启比较器。
- `-DMYY_WFI_CORE_MASK=1`：仅 Core0 WFI；Core1 旧轮询。
- `-DMYY_WFI_CORE_MASK=2`：仅 Core1 WFI；Core0 旧延时。
- `-DMYY_WFI_CORE_MASK=3`：默认；0 等同关闭 WFI。
原 0.10.4 是已验收稳定回退包。

## 实机验收
启动日志（示例，不是实测）：
```
MYYK 0.10.5 S31 Resident WFI + timer/IPI wake qualification
MYYK IDLE CONFIG WFI=1 CORE_MASK=3 TIMER_US=1000 CORE0_ACTIVE=LEGACY CORE1_WAKE=IPI_TIMER_FALLBACK
MYYK AUDIO SUITE RESULT=PASS PASS_MASK=1ff EXPECT=1ff
MYYK IDLE CORE=0 QUAL=1 WFI_PATH_PM=... WFI_MCYCLE_PM=... BUSY_DELAY_PM=... VALID=1 CALLS=... TIMER=... IPI=... SPURIOUS=... MAX_PATH_US=... FALLBACK=0 FAST_FAIL=0 CLOCK_FAIL=0 SCOPE=WFI_BRACKET_INCLUDES_IRQ_NOT_POWER_RESIDENCY
MYYK IDLE CORE=1 ...
```
- QUAL=0 尚未验证（例如 Core0 active）；1 timer ISR 资格通过；2 自动回退。QUAL=1 不足以证明 WFI 真正降功耗，还需 CALLS/TIMER 增长、路径墙钟以及硬件电流测量。关闭/排除本核时 FALLBACK 会增长，属预期。VALID=0 未完成或统计无效，不据此作性能判断。
- 九组 audio 全 PASS；384k/60s 的 CRC/UNDERRUN/FAULT/SRAM_ERR/HUNG/EMPTY=0、VERIFIED==BLOCKS、RESTORE_48=1；对比 MAX_ISR、IRQ TRAP、MIN_AHEAD、ACTIVE_POLL_MAX_GAP、TE 和 render 数量。Core0 active 不使用 WFI；Core1 可在帧间 WFI。活跃 WFI/BUSY 统计窗口不与音频 suite 窗口强行拼接。
- 测试完成后至少记录三次 5秒心跳，检查两核 QUAL、VALID、WFI_PATH_PM、WFI_MCYCLE_PM、BUSY_DELAY_PM、CALLS/TIMER/IPI、CLOCK_FAIL、FAST_FAIL、FALLBACK、SPURIOUS、MAX_PATH_US。再连续操作触摸、快速滑动、长按、上下键、息屏/亮屏和 USB 供电状态，检查 TE、UI timeout、栈 guard；没有真实输入日志不可判定交互已通过。
- 工程目标：空闲 WFI 路径取代原88.7%忙等的大部分；Core0 软件 I2C 仍存在，不能指望本版静态服务直接降至3%。Core1 静态 WFI 路径比例可较高。实际比例/整机耗电均待验证。
- ELF 审计：在 ports/s31/idf_probe 执行 `python ../../../tools/memory_audit.py build/myy_s31_native_probe.elf --map build/myy_s31_native_probe.map`。

## 本次实际测试
`sh tests/run.sh` 退出0，见 TEST_RESULTS.txt。含全套原模型回归、新时钟/回绕/快速回退单元测试、实际 idle C 的定时器/IPI mock、RV32 ON/OFF 目标文件编译（硬件函数为声明）、服务层语法/类型/格式检查、FPU trap 汇编、virt ELF 编译链接。没有完整 S31 SDK，未完成 S31 固件编译链接；QEMU 未安装；mock 不代表 S31 WFI 硬件验证。保持 0.10.4 回退方案。下一阶段根据日志决定硬件 I2C 迁移、GPIO IRQ、DMA 事件唤醒及真正 tickless，随后 SIMD / 无线兼容层。
