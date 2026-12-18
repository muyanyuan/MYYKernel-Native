# MYYKernel Native 0.10.5.2 — Resident Tickless Qualification

## 基线：0.10.5.1 用户实机报告
双核 SYSTIMER ONE_SHOT/PERIOD/REARM 均 PASS，ISR_COUNT=3、ISR_SPAN_US=1995，IPI 自检通过。静态 Core0/Core1 WFI_PATH_PM=887/995，BUSY_DELAY_PM=0/0，QUAL=1、FALLBACK/FAST_FAIL/CLOCK_FAIL=0。Core0 每秒约917个周期唤醒，Core1约1000个；WFI期间 mcycle 仍然计数，不代表精确休眠率。384k/60s 90000块，CRC/UNDERRUN/FAULT=0，MIN_AHEAD=21，ISR max 538 cycles，trap max 722 cycles，MEASURED_COMBINED_PM=372。9/9 PASS，TE 622/622、miss/late/overrun=0。常驻栈峰值1504/836 B，GUARD=1。WIRE=UNVERIFIED，真实触摸交互未覆盖。

## 本版实际修改
- 保留0.10.5.1启动和常驻1ms周期路由资格。每核首次开启 tickless 时，清理旧状态，设置未来1ms绝对时间比较目标，清状态后开启比较器，清醒等待真正的 ISR，拒绝早于800us的陈旧触发。通过后关闭比较器；首先用1ms短 WFI 验证 masked-MIE 方式，收到真实 timer ISR 且等待跨度足够才允许更长的等待。
- 常驻 Core0 非播放状态按原有 UI 服务请求的一次性等待期限（静态10ms，动画/按住2ms）装载单次定时器。并非已实现通用任务 deadline 队列；不改变原采样间隔和触摸/按键逻辑。Core0活动音频继续500us旧忙等路径，保持现有 DMA/PCM 供给策略。
- Core1 IPI 已通过资格时使用100ms绝对时间兜底，优先以渲染门铃提前唤醒；IPI未合格时回退原1ms周期。初次资格完成先返回检查 mailbox，避免资格期间合并的通知延迟。每次返回后重新检查真实 mailbox/panel job，IPI本身不是任务队列。
- 采用 RISC-V WFI 的局部中断待决唤醒语义：全局 MIE=0、相关 CLIC 线启用，WFI 返回后立即开启 MIE 执行中断并关闭，按调用者原 MIE 状态恢复。避免在检查和 WFI 之间中断被提前消耗。实际 S31 CLIC 在该条件下的行为尚需真机验证；如果完全无法唤醒，软件无法从已经停住的 CPU 自行回退，依靠原 watchdog/旧版编译选项恢复。
- 两核对 SYSTIMER CONF/INT_ENA 的读改写通过一个有界 atomic_flag 串行化，不在 ISR、WFI 或等待 ISR 时持锁；比较器/计数器分核，W1C仅清所属位。One-shot ISR 禁用本地 timer CLIC line 防止重复进入，前台再停止比较器。保留独立计数器，不重置时钟。单次模式失败恢复周期模式，并再次清醒检查至少3次真实 ISR 与跨度，失败则回退忙等；连续8次无有效唤醒、时钟错误、未送达的 pending 也触发回退。
- 新增每核 TICKLESS 统计：STATE=0未尝试/1单次清醒资格通过/2退回周期或忙等；MASKED_OK=1表示至少一次短 masked-MIE WFI 由 timer 唤醒；ARMS 是运行时单次装载次数；TIMER_WAKE/IPI_WAKE/OTHER_WAKE是唤醒窗口事件计数（timer与IPI可同时发生）；FALLBACK 是单次模式退出次数，不同于原 IDLE FALLBACK。
- 保留原有 UI、触摸软件 I2C、PMU、音频、DAC、图形、分配器、FPU trap 源码。硬件 I2C/GPIO IRQ、完整任务期限调度、播放时 WFI、SIMD及无线兼容层不在本包中。硬件 I2C 需要目标 SDK/真实引脚复用和总线验证，单独推进，不用 SDK RTOS driver 替代原生路径。

## 构建及回退
MYY Bin Builder 导入完整 ZIP，工程入口 `ports/s31/idf_probe`，沿用 0.10.5.1 SDK 与配置。默认 `MYY_RESIDENT_WFI=ON`、`MYY_RESIDENT_TICKLESS=ON`、`MYY_WFI_CORE_MASK=3`、`MYY_TICKLESS_CORE_MASK=3`。如异常清理 CMake 缓存并设置：
- `-DMYY_RESIDENT_TICKLESS=OFF`：两核回到0.10.5.1周期 WFI 路径。
- `-DMYY_TICKLESS_CORE_MASK=1` 或 `2`：仅Core0或Core1尝试tickless，另一核维持周期WFI；0都维持周期。
- `-DMYY_RESIDENT_WFI=OFF`：彻底回退旧延时。保留0.10.5.1已验收固件。

## 实机验收（以下是格式/目标，不是新版实测）
```
MYYK 0.10.5.2 S31 Resident Tickless one-shot + qualified periodic fallback
MYYK IDLE CONFIG WFI=1 CORE_MASK=3 TIMER_US=1000 CORE0_ACTIVE=LEGACY CORE1_WAKE=IPI_TIMER_FALLBACK TICKLESS=1 TICK_MASK=3
MYYK TICKLESS CORE=0 STATE=1 MASKED_OK=1 ARMS=... TIMER_WAKE=... IPI_WAKE=... OTHER_WAKE=... FALLBACK=0 RENDER_CAP_US=100000 SCOPE=ONE_SHOT_MASKED_MIE
MYYK TICKLESS CORE=1 STATE=1 MASKED_OK=1 ARMS=... TIMER_WAKE=... IPI_WAKE=... OTHER_WAKE=... FALLBACK=0 RENDER_CAP_US=100000 SCOPE=ONE_SHOT_MASKED_MIE
MYYK AUDIO SUITE RESULT=PASS PASS_MASK=1ff EXPECT=1ff
```
套件运行时 Core0 STATE=0 是预期（直到没有音频活动），Core1先进入资格。套件后记录至少3次5s心跳，静态 Core0 期望<=100次/s（10ms请求加服务时间），Core1约10次/s（100ms兜底加服务时间）。比较 TICKLESS TIMER_WAKE 的相邻增量，不直接使用包含自检和资格的旧累计 TIMER。目标 BUSY_DELAY_PM=0、两核 STATE=1/MASKED_OK=1、FALLBACK=0；Core1静态 MAX_PATH_US 应接近100000（受测量/中断开销影响）。主动点击/快速滑动/长按/换页/息屏亮屏，检查 IPI_WAKE 增量、无明显交互延迟、TE 无异常。九组音频全部 PASS、CRC/UNDERRUN=0、常驻栈 guard=1。真实整机功耗仍需电流测量。若启动或画面卡死，优先用关闭tickless或单核配置重新构建，不要强行打开。
ELF审计仍使用 `python ../../../tools/memory_audit.py build/myy_s31_native_probe.elf --map build/myy_s31_native_probe.map`（在 idf_probe 内）。

## 测试与限制
`sh tests/run.sh` 实际执行退出0。新增真实运行代码的寄存器模拟测试，包括绝对单次重装载、52位回绕、mask-MIE WFI 注入、睡前/睡中 IPI、10/100ms等待、另一核心配置保留、周期恢复成功和失败、无效WFI、时钟失败、活动音频 bypass。四种 WFI/tickless ON/OFF 组合的 RV32 运行时代码编译通过（硬件声明替代，不是 SDK 链接）；原有主机回归及 RV32 trap/virt ELF 构建通过。完整日志见 TEST_RESULTS_0.10.5.2.txt。QEMU与完整S31 SDK未安装，未执行完整目标固件链接或新版真机测试。

参考：
- https://docs.riscv.org/reference/isa/v20250508/_attachments/riscv-privileged.pdf （WFI全局中断使能语义）
- https://docs.espressif.com/projects/rust/esp-hal/main/esp32s31/src/esp_hal/timer/systimer.rs.html （SYSTIMER共享配置加锁、目标装载）
