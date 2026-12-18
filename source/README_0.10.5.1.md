# MYYKernel Native 0.10.5.1 — SYSTIMER Re-arm & Interrupt Recovery

## 实机基线（0.10.5）
双核 boot integer/FPU PASS；九种音频采样率 9/9 PASS；384 kHz / 60s 90001 blocks，CRC/UNDERRUN/FAULT=0，MIN_AHEAD=21，ISR 主体最大537 cycles，trap最大875 cycles，综合音频测试负载37.3%。TE 621/621、miss/late/overrun=0。常驻栈 Core0/1 峰值1504/836 B，guard=1。两核 WFI QUAL=2、CALLS/TIMER/IPI=0，静态忙等88.6%/96.9%。未执行 WFI；不能据此判定 WFI 指令故障。0.10.5.1 是定时器重装载修复候选及分层诊断，不宣称真机通过。

## 修改
1. Core0 在两核启动测试退役后、发布 idle_ready 前独占共享 SYSTIMER 配置；不重置 UNIT0/1、不改变计时基准。针对启用的每个核心先清旧状态、关闭比较器与源中断、读取当前52位计数，写入未来2ms绝对目标，验证新的 RAW/STATUS，随后停止/清除，记录计数是否前进及清除结果。单次测试只是外设级诊断，不证明 ISR 到达。
2. 周期重装载使用显式 target-mode→period-mode 转换及 COMP LOAD。参考 Espressif esp-hal S31 的 period reload 路径（在设置周期后切换 mode 0→1）；本版在比较器禁用期间完成装载、切换、再次装载、清状态，再开启源及比较器。这是修复候选，实际硬件行为待验证。启动调度器原初始化顺序保持不变。
3. 每核首次允许 WFI 时，在 MIE 关闭状态重新建立该核已经验证过的 CLIC timer/IPI 路由、属性、控制字、mtvec/mtvt 和阈值；不改变其他核心的本地 CLIC 或 audio IRQ20。先独立验证自发 IPI doorbell，然后依次检查新 timer RAW→STATUS→CLIC pending。MIE 开启后至少收到3次真实已确认 timer ISR，且跨度至少800us，以排除快速重复中断导致的假通过。每级有4ms mcycle 和迭代双上限；任何必要检查失败则不执行 WFI，永久回退本核旧延时。IPI 失败不阻止独立合格的定时器 WFI，Core1 禁用 IPI 唤醒线、仅依靠周期唤醒兜底。保留真实 render mailbox，通知合并不会丢失已发布工作。IPI 测试是本核 doorbell 路由测试，不等同于双核并发事件延迟实测。
4. 诊断数据由各核一次写入并以 release/acquire 发布，Core0 单独打印；记录 MINTSTATUS（标准 S31 CLIC CSR 0xfb1）、MINTTHRESH、MSTATUS、MIE开启后的状态、向量和 CLIC 原始寄存器。RAW/STATUS/PENDING 检查标记与后续原始寄存器快照可能存在时间差。
5. 现有 WFI 快速异常回退、MIE 恢复、独立墙钟、统计、1ms周期兜底、Core0 音频 active 忙等保持。真正 WFI 无法醒来的硬件故障不能靠已停止的 CPU 软件回退；保留 watchdog 与编译关闭选项。没有加入真正 tickless、硬件 I2C、GPIO 唤醒、SIMD、无线或运行时抢占。
6. `bringup.c` 之外的音频、PCM、FPU trap、触摸、显示、图形、allocator 文件未改变；只新增小诊断数据及代码，实际内存增长以 ELF 为准。

## 构建与回退
MYY Bin Builder 导入完整 ZIP，入口 `ports/s31/idf_probe`，使用上一版 SDK/配置。默认 `MYY_RESIDENT_WFI=ON`，`MYY_WFI_CORE_MASK=3`。如异常，清 CMake 缓存，用 `-DMYY_RESIDENT_WFI=OFF` 禁用，或 `-DMYY_WFI_CORE_MASK=1` / `2` 分别隔离 Core0/Core1；0 为都关闭。可回退已稳定的0.10.4或0.10.5（低功耗未通过但音频通过）。

## 真机验收（以下为格式示例，不是实测）
```
MYYK 0.10.5.1 S31 Resident SYSTIMER rearm + staged IRQ qualification
MYYK TIMER ONE_SHOT CORE=0 COUNTER_ADVANCE=1 RAW=1 STATUS=1 CLEARED=1 RESULT=PASS SCOPE=PERIPHERAL_ONLY
MYYK TIMER PERIOD CORE=0 TARGET_WORK=1 INT_ENABLE=1 RAW=1 STATUS=1 TARGET_CONF=... RESULT=PASS
MYYK TIMER REARM CORE=0 ROUTE=1 RAW=1 STATUS=1 CLIC_PENDING=1 ISR_COUNT=3 ISR_SPAN_US=... IPI_ISR=1 RESULT=PASS FAIL_STAGE=0
MYYK TIMER REGS CORE=0 CONF=... TARGET_CONF=... INT_ENABLE=... RAW_REG=... STATUS_REG=... CLIC=... MAP=... MSTATUS=... MIE_ON=... MINTTHRESH=... MINTSTATUS=... MTVEC=... MTVT=...
MYYK IDLE CORE=0 QUAL=1 ...
```
两核均输出相应诊断，Core1 一般先资格检查，Core0 在 suite 结束后才检查，定期心跳只打印一次 REARM/REGS。FAIL_STAGE=0 通过；1 本地路由初始化；2 RAW；3 STATUS；4 CLIC pending；5 ISR次数不足；6 ISR跨度过短（疑似重复快速进入）；7 时钟故障（若之前未进入资格检查，查看 CLOCK_FAIL）。IPI_ISR=0 为独立 IPI 失败，不代表 timer 失败。ONE_SHOT 失败但 PERIOD 与 REARM 通过时，仍可由真实周期中断资格验证决定 WFI；不把单次外设测试失败掩盖为通过。

记录完整启动诊断、九组音频结果、384k IRQ/PCM、至少3次5s空闲心跳（两核 QUAL、WFI_PATH_PM、WFI_MCYCLE_PM、BUSY_DELAY_PM、TIMER/IPI/CALLS、FAST_FAIL/CLOCK_FAIL）。实际交互测试：滑动、切页、长按、物理键、息屏亮屏。期望9/9、CRC/UNDERRUN=0、TE无错误，栈 guard 均1。WFI路径占比并非精确硬件休眠率，仍需电流测试。若失败，请提供两核 ONE_SHOT/PERIOD/REARM/REGS；不要手工强行打开 WFI。

ELF 审计：在 `ports/s31/idf_probe` 执行 `python ../../../tools/memory_audit.py build/myy_s31_native_probe.elf --map build/myy_s31_native_probe.map`。

## 已执行的测试与限制
`sh tests/run.sh` 退出0。实际共享 rearm C 通过四种 core mask 的模拟寄存器写入测试（包括52位回绕、旧状态清除、mode toggle）；实际 idle C 通过 RAW/STATUS/CLIC/ISR 各级失败、重复中断、IPI独立失败、时钟异常、无效WFI回退和 active bypass 模拟测试。完整既有主机回归、运行时 RV32 编译（硬件操作声明）、RV32 FPU 汇编及 virt ELF 编译链接通过。未安装 QEMU 与完整 S31 SDK；未做真机或完整 S31 固件链接，模拟不证明硬件唤醒。TEST_RESULTS_0.10.5.1.txt 包含实际测试输出（其中 MYYK TIMER 行来自 mock）。

参考：
- https://docs.espressif.com/projects/rust/esp-hal/main/esp32s31/src/esp_hal/timer/systimer.rs.html
- https://github.com/espressif/esp-idf/blob/master/components/soc/esp32s31/register/soc/systimer_reg.h
- https://github.com/espressif/esp-idf/blob/master/components/riscv/include/riscv/csr_clic.h
- https://github.com/espressif/esp-idf/blob/master/components/soc/esp32s31/include/soc/interrupt_reg.h
