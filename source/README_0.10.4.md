# MYYKernel Native 0.10.4 — FPU32 qualification, input deadlines, resident stacks

基于用户实机通过的 0.10.3：双核各50次低→高抢占，整数哨兵无错；两池2048次压力测试通过；384 kHz 60s 无欠载/CRC错；Core0 活跃 AUDIO=37.2% / UI=47.8%，其中 TOUCH=38.5%、KEY=9.2%；静态 TOUCH=10.8%、KEY=5.2%、DELAY=83.8%。这些都是服务墙钟，不等于硬件 busy 或 idle。

## 改动范围
1. 输入采样期限独立于音频轮询。CST820 仍使用已验证软件 I2C、7字节短读+15字节兼容回退；GPIO45 低电平只作为加速提示，不能禁止兜底采样。触摸无活动最小间隔16ms，按住/低电平提示最小间隔8ms，PMU 无活动10ms、按住5ms；GPIO61 按键状态机仍5ms最小间隔。由于 safe-point、串行总线、渲染与日志等延迟，实际间隔可更长，不保证固定频率。跳过读取不会注入虚假释放事件。需手动测试快点、拖动、长按、双键和息屏唤醒。
2. S31 独有 trap 扩展从144B到288B，原 nk_frame/virt ABI 不变。FS 非 Off 时保存 f0..f31 和 fcsr；恢复目标前临时使能 FS，再恢复目标 mstatus。启动两个任务有不同 FP 哨兵与舍入模式，低优先级非协作 worker 同时检查原24个整数哨兵、32个 FPR、FCSR；高优先级任务初始化另一组 FPR 后进入原 IPC 流程。REG_ERR=1 是整数不匹配，2 是 FP/FCSR 不匹配。仅启动隔离阶段验证；尚未验证常驻服务浮点并发或 XespV。非嵌套 IRQ 约束不变。
3. 两核各自退役的两个4KiB测试栈复用为一个8KiB常驻服务栈，不新增大型静态缓冲，也不归还给 arena。切换前旧任务已停止、原栈水位已采样，Core1 发布退役。每核约1秒采样填充标记和底部64字节 guard；不等于硬件防越界。默认开启；若启动或显示异常，清理构建缓存，以 -DMYY_RESIDENT_REUSE_STACKS=OFF 回到原系统启动栈。原 IRQ 栈继续保留。服务仍为 safe-point 调度，并非独立可抢占音频/UI任务。
4. 保留 AUDIO IRQ 的原 ISR body 统计，增加 IRQ TRAP PROFILE：从 trap 保存第一个 scratch 后到恢复 FP 之后的周期数，含中断主体、主要入口/恢复开销，不含后续统计、尾部 GPR 恢复和 mret。64位累计由两32位字组成，只在Core0 EOF中断写入，关闭音频中断后重置/读取。此值不能与旧 body PM 相加。原 PCM producer 净耗时仍只扣除 body，因此不能再叠加 trap PM 当成无重叠综合占用。
5. PCM 数据、DMA、DAC、显示/TE、触摸解码、应用视觉、arena 容量和配额均维持。新增少量计数器和代码，实际 ELF 增量由用户确认。未接入硬件 I2C、真正 WFI 运行时空闲、SIMD 上下文、无线协议栈或常驻抢占。无 FreeRTOS 新依赖。

## 构建与回归
沿用 MYY Bin Builder，入口 ports/s31/idf_probe，默认九组数字-only 测试（HP/ASP OFF）。保留 0.10.3 回退；短读不兼容可设置 -DMYY_TOUCH_FULL_REPORT=ON。首先测试默认配置；若启动失败，提供最后串口行。若出现 STACK/RENDER FAIL，使用栈回退选项重编验证。

重点日志（字段示例，不是实测）：
```
MYYK 0.10.4 S31 FPU32 Context Qualification + independent input deadlines
MYYK PREEMPT CORE=0 ... REG_ERR=0 STACK_GUARD=1 RESULT=PASS SCOPE=BOOT_INTEGER_FPU32
MYYK FPU CORE=0 FREGS=32 FCSR=1 CHECK_LOOPS=... ERR_CODE=0 RESULT=PASS SCOPE=BOOT_ONLY FRAME_BYTES=288 SIMD=UNQUALIFIED
MYYK FPU CORE=1 ...
MYYK ARENA STRESS SRAM RESULT=PASS ...
MYYK ARENA STRESS PSRAM RESULT=PASS ...
MYYK IRQ TRAP PROFILE COUNT=... MAX_CYCLES=... PM=... BODY_PM=... FRAME_BYTES=288 SCOPE=ENTRY_TO_FP_RESTORE_EXCLUDES_TAIL
MYYK AUDIO SUITE RESULT=PASS PASS_MASK=1ff EXPECT=1ff
MYYK INPUT SCHED TOUCH_READS=... TOUCH_SKIP=... PMU_READS=... PMU_SKIP=... TOUCH_MAX_GAP_MS=... TOUCH_IDLE_MS=16 TOUCH_ACTIVE_MS=8 PMU_IDLE_MS=10 PMU_ACTIVE_MS=5 IRQ_HINT=GPIO45_LOW_FALLBACK
MYYK STACK RESIDENT C0_PEAK=... C1_PEAK=... C0_GUARD=1 C1_GUARD=1 C0_LIVE=1 C1_LIVE=1 LIMIT=8192 METHOD=PATTERN_ESTIMATE
```

- 两核 PREEMPT/FPU PASS、非零 LOW_HIGH/CHECK_LOOPS；无需强求循环数等于旧版，因为哨兵检查更多。
- 384k 60s PASS，IRQ TRAP COUNT 应等于 AUDIO IRQ COUNT，TRAP PM 与 BODY PM 分别报告；记录 MIN_AHEAD、MAX_ISR、ACTIVE_POLL_MAX_GAP、CRC/UNDERRUN/TE。所有九种采样率必须通过。
- 收集一次活动窗口和两三次静态心跳，比较 TOUCH_PM、KEY_PM、DELAY_PM；注意 DELAY 依旧忙等，不能解释为真实低功耗。TOUCH_MAX_GAP_MS 是累计最大间隔（可能含暂停/息屏/长操作）。
- 点击/快速连续点击/滑动/长按/上下键/双键/息屏亮屏，记录输入与 UI 状态；自动动画不代表真实触控验证。
- ELF 审计：从 ports/s31/idf_probe 执行 `python ../../../tools/memory_audit.py build/myy_s31_native_probe.elf --map build/myy_s31_native_probe.map`。

## 实际构建验证范围
本环境 `sh tests/run.sh` 全部可执行项目通过（见 TEST_RESULTS.txt）；S31 trap RV32 object 编译、服务层 C 语法/类型/格式检查、独立输入期限模型、virt ELF 链接成功。无完整 S31 SDK/工具链，未执行 S31 完整固件编译链接或真机测试；QEMU 未安装。硬件相关改动和新栈路径需要真机验证。下阶段优先硬件 I2C/事件唤醒、WFI 唤醒资格测试，再推进 SIMD 及无线兼容层。
