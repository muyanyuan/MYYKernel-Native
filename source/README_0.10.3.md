# MYYKernel Native 0.10.3 — Integer Preemption Qualification + UI Bus Profile

基线：用户实机通过的 0.10.2（PASS_MASK=1ff、384 kHz 60s、零 underrun/CRC/TE 错误、64 KiB SRAM/2 MiB PSRAM arena）。不改变 PCM、DMA、DAC、显示绘制、TE、触摸坐标或应用布局。无新增 FreeRTOS 依赖。

## 原生抢占资格验证（启动隔离阶段）
原有 S31 bringup 已经使用每核 SYSTIMER 1ms 周期中断、CLIC、独立栈与整数 trap frame 切换两条非协作任务。本次不是重新实现该功能，而是增加可证实的抢占及上下文检查。常驻音频/UI/渲染仍使用 0.10.2 safe-point 服务调度器，未迁入抢占任务。
- 低优先级 worker 改为纯 RV32 汇编非让出循环，24 个 caller/callee-saved 整数寄存器分别填充不同哨兵并重复验证。a0/a1 保存计数器指针，t0/t1 作 scratch；不声称全部 GPR、FPU 或 XespV 已独立验证。保持原 trap ABI，增加 CSR offset 静态断言。
- 每核统计真实定时器 IRQ 内从低优先级任务 1 直接切到高优先级任务 0 的次数。必须大于0且 worker 检查循环非零、REG_ERR=0，并继续满足原 IPC、IPI、预算与 IRQ 条件。
- 退役后检查每个测试任务栈与 IRQ 栈底部64字节标记。该检查不是运行时硬件栈保护。Core1 发布退役后才读取水位/guard。失败停机，保留旧包回退。IRQ 栈和16 KiB测试任务栈暂不回收。
- CLIC/SYSTIMER 寄存器、trap 保存/恢复主体保持原实现；不引入运行时任意抢占、不修改无线或真实 FPU/SIMD 上下文，不引入 WFI idle 机制。

## 内存分配器
0.10.2 源码已经在真机启动路径执行全容量申请、每64字节标记读写、释放、重用及陈旧句柄检查，并在结束时将 peak 清零。此前仅凭 PEAK=0 判断没有实机分配测试是不准确的。
本版增加两池各2048轮确定性交错分配/释放，共4096轮：最多12个同时活动块，每块1～1536字节，64～512字节对齐，逐字节校验、地址不重叠、计账、最终全量空闲和合并。每32轮喂狗。测试在启动、音频和渲染工作开始前进行，沿用原分配池容量、配额和 DMA 未资格化限制；不从未知地址扩容。打印单独压力测试峰值，运行时 PEAK 仍归零。

## UI 服务优化及测量
CST820 的原 decoder 只读取寄存器 0..6，但原驱动每次读取15字节。本版默认读7字节，保留同一软件 I2C 时序和触摸采样条件，减少8字节传输；短读通信或解码失败时锁存回15字节，重试并打印日志。短读在目标设备上的协议/触摸等价性尚未验证，必须手动测试点击、滑动、长按、释放、亮屏；若不等价即使用 `idf.py -DMYY_TOUCH_FULL_REPORT=ON build`（清理旧 CMake 缓存，或在构建器支持的 CMake 参数中设置）或回退0.10.2。无基于未验证 INT 电平的跳读，无变化的 PMU 轮询节奏。
- 非数字测试活动期跳过空音频回调及安全点；活动期保留原4次轮询与所有检查点。现有 tone 直接调用仍保留。该条件只适用于当前有限状态测试流，不是未来播放状态机。
- `UI BUS PROFILE`：约1s窗口 touch 读取（含失败/兼容重试）、常规 PMU IRQ 读写、UI其他回调墙钟、回调外 delay 墙钟分别统计；另保存完整 active 窗口最近的前三项。常规 key 统计不包括重初始化、关机等特殊路径，这些归 OTHER_UI。墙钟含 IRQ/软件等待；DELAY 不是硬件 idle residency；VALID=0 时不要使用数值。无实际低功耗测量，不承诺静态负载降至5%。

## 构建与验收
原 MYY Bin Builder，工程 `ports/s31/idf_probe`，原 S31 SDK 与配置，默认九组数字用例（不接耳机），正常自动 UI，长 soak 及故障注入关闭。注意旧配置缓存；有短读兼容问题使用 MYY_TOUCH_FULL_REPORT=ON。保留0.10.2可回退。

新增预期日志（示例字段，不是实测）：
```
MYYK 0.10.3 S31 Integer Preemption Qualification + UI bus profile
MYYK PREEMPT CORE=0 LOW_HIGH=... REG_CHECK_LOOPS=... REG_ERR=0 STACK_GUARD=1 RESULT=PASS SCOPE=BOOT_INTEGER_ONLY
MYYK PREEMPT CORE=1 LOW_HIGH=... REG_CHECK_LOOPS=... REG_ERR=0 STACK_GUARD=1 RESULT=PASS SCOPE=BOOT_INTEGER_ONLY
MYYK ARENA STRESS SRAM RESULT=PASS OPS=2048 CHECK_BYTES=... PEAK=... CODE=0
MYYK ARENA STRESS PSRAM RESULT=PASS OPS=2048 CHECK_BYTES=... PEAK=... CODE=0
MYYK MEMORY RECLAIM RESULT=PASS ...
MYYK AUDIO SUITE RESULT=PASS PASS_MASK=1ff EXPECT=1ff
MYYK UI BUS PROFILE TOUCH_PM=... KEY_PM=... OTHER_UI_PM=... DELAY_PM=... ACTIVE_TOUCH_PM=... ACTIVE_KEY_PM=... ACTIVE_OTHER_UI_PM=... VALID=1 ACTIVE_VALID=1 TOUCH_BYTES=7 TOUCH_MAX_CYCLES=... KEY_MAX_CYCLES=... AUDIO_SKIP=... SCOPE=WALL_NOT_IDLE
```
PM=千分比，10=1%。LOW_HIGH 和 REG_CHECK_LOOPS 应非零。两池最终 FREE/LARGEST 等于总容量，LIVE/FAIL/BAD_FREE=0。若回退短读，TOUCH_BYTES=15。测试后手动操作并等待两到三次心跳，收集 CPU PROFILE、CPU SPLIT、UI BUS PROFILE、TOUCH STATUS、KEYS、TE、384k AUDIO PROFILE 等，与0.10.2对比。保留数字输出隔离，HP/ASP默认OFF；无实际 I2S wire 或模拟测量。

ELF: `python ../../../tools/memory_audit.py build/myy_s31_native_probe.elf --map build/myy_s31_native_probe.map`（从 ports/s31/idf_probe 执行）。无新增大缓冲，预计 EXT_BSS 不变；新增小型计数器与汇编/代码，实际增量由链接报告确认。主机测试 `sh tests/run.sh`；本次完整通过，含新 arena 压力模型、boot schedule 50次 direct low-high 模型、S31 trap 汇编 RV32 object、virt ELF 链接。缺完整 S31 SDK 和 QEMU，未进行完整 S31 C 源编译/链接、模拟或真机验证。硬件相关 C 改动须通过实机构建确认。

后续以本次实机数据决定：软件 I2C 改硬件控制器（若兼容），独立服务栈迁移、调度临界区与 IRQ 保护、FPU/SIMD、真正事件唤醒/WFI、回收退役任务栈与 allocator 扩容。禁止以服务墙钟估计真实 CPU idle 或音乐解码成本。
