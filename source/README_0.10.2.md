# MYYKernel Native 0.10.2 — Native Memory Arenas

基于 0.10.1 用户真机通过的基线。本版是原生分配器与资源计量开发版，不是完整抢占内核。保留数字压力测试、模拟输出安全限制、现有 UI、TE、触摸、DMA、DAC 驱动。无 FreeRTOS 新依赖。

## 本版改动
- `kernel/arena.{h,c}`：原生定长元数据分配器，64 字节最小粒度，支持 64～4096 字节对齐（更小的 2 的幂请求提升到 64）。每个 arena 最多 64 个活动句柄；相邻空洞自动合并，无块内元数据。检测陈旧/重复释放、超配额和连续区不足。句柄仅在其所属 arena 内有效，调用者必须保证生命周期；不是进程隔离或安全边界。禁止中断、跨核并发调用。分配时间有界但不是常数时间，不用于硬实时音频中断。
- SRAM: 新增明确链接预留的 64 KiB 通用 arena；并未降低静态 SRAM 占用，不使用未经验证的链接尾部。两个 arena 的管理表也占用少量 SRAM。既有 64 KiB PCM 缓冲、DMA 描述符、静音缓冲不动。通用 arena 尚未通过 DMA 资格验证，不能直接交给 DMA。
- PSRAM: 复用原来静态预留的 2 MiB `psram` 测试对象，必须先通过双核交叉检查、双方启动测试任务退出、Core1 退出确认、所有旧租约释放及新 arena 标记/重用测试。该 2 MiB 仍在 ELF EXT_BSS 中，不是物理空间变大或静态段变小；现在可由 native API 分配。Core1 不再读取测试池，继续等待渲染启动。
- `ports/s31/memory_runtime.h`：Core0 前台 `myy_mem_take` / `myy_mem_put`。初始配额是类别合计上限（不是每个应用，不是实际无线需求）：APP SRAM 16 KiB、PSRAM 512 KiB；NETWORK SRAM 32 KiB、PSRAM 768 KiB；系统/音频/UI 各可用至 arena 容量。配额不代表硬预留或保证可分配。实际模块尚未迁入。分配不自动清零，不适合不可信代码直接调用。
- 启动测试栈/IRQ 栈填充 0xa5 并在测试退休后由各核测量，估算启动阶段高水位。不是当前运行任务栈水位，不是硬件栈保护。保留所有栈，不回收/缩减。
- 调度器新增排除嵌套服务的回调墙钟时间，约1秒窗口单独报告音频和 UI 回调；包含 IRQ/阻塞等待，仍非真正 CPU idle residency。既有 PCM 生产器和 ISR 统计保留。尚未细分 CRC、输入 I2C 或真实解码。

## 构建及验收
用 MYY Bin Builder 导入完整 ZIP，项目 `ports/s31/idf_probe`；使用原 S31 SDK，默认九组数字测试、自动 UI、关闭故障注入与长时测试。不接耳机进行数字压力测试，保留 0.10.1 回退。套件结束后手动打开/返回应用、按键、息屏/亮屏，收集至少两次心跳。

预期格式（不是实测）：
```
MYYK 0.10.2 S31 Native Memory Arenas + resident scheduler
MYYK POOL RELEASE OK
MYYK S31 PSRAM+IPI PASS
MYYK MEMORY RECLAIM RESULT=PASS PSRAM_BYTES=2097152 SRAM_ARENA=65536 BOOT_STACKS=RETAINED PCM_DMA=UNCHANGED
MYYK STACK BOOT C0_T0=... C0_T1=... C1_T0=... C1_T1=... IRQ0=... IRQ1=... TASK_LIMIT=4096 IRQ_LIMIT=4096 METHOD=PATTERN_ESTIMATE
MYYK ARENA SRAM TOTAL=65536 USED=0 FREE=65536 LARGEST=65536 PEAK=0 LIVE=0 FAIL=0 BAD_FREE=0 DMA=UNQUALIFIED OWNER=CORE0
MYYK ARENA PSRAM TOTAL=2097152 USED=0 FREE=2097152 LARGEST=2097152 PEAK=0 LIVE=0 FAIL=0 BAD_FREE=0 DMA=UNQUALIFIED OWNER=CORE0
MYYK AUDIO SUITE RESULT=PASS PASS_MASK=1ff EXPECT=1ff
MYYK CPU SPLIT AUDIO_CALLBACK_PM=... UI_CALLBACK_PM=... LAST_ACTIVE_AUDIO_PM=... LAST_ACTIVE_UI_PM=... VALID=1 ACTIVE_VALID=1 SCOPE=EXCLUSIVE_CALLBACK_WALL_INCLUDES_IRQ_WAIT
```
SDK heap 仍未初始化，`MEM PHYS ... FREE=UNKNOWN` 指完整物理/SDK 堆；`ARENA FREE` 只指实际受本分配器管理的区域。LARGEST 为64字节对齐、未施加 owner quota 的最大连续块；元数据耗尽时为0。测试结束后默认两池无模块实际分配，FREE 应保持不变。日志 PM 为千分比，10=1%。CPU SPLIT 与 CORE0_SERVICE_PM 同窗口，截断后两项之和应接近总体。LAST_ACTIVE 可能跨采样率切换。若 FAIL、BAD_FREE 非零或出现退役/回收失败，保留日志并回退。

原有验收：PASS_MASK=1ff；VERIFIED==BLOCKS；CRC_ERR=UNDERRUN=SRAM_ERR=HUNG=FAULT=0；TE misses/late/overrun=0；384 kHz MIN_AHEAD 和 ISR_PM 与 0.10.1 对比。实际模拟输出/物理 I2S 仍未验收。

ELF 审计：
```
cd ports/s31/idf_probe
idf.py size
idf.py size-components
python ../../../tools/memory_audit.py build/myy_s31_native_probe.elf --map build/myy_s31_native_probe.map
```
比较 `.dram0.bss`、`.iram0.text` 与原版，`.ext_ram.bss` 预计基本不变。不要将 `ARENA` 再加到 BSS 总量。64 KiB SRAM 池是新预留，非释放的64 KiB。PSRAM 2 MiB 是复用，非额外分配。其他理论剩余地址暂不纳入 allocator，待完整链接布局和映射证明。

## 验证边界与后续
`sh tests/run.sh` 在当前主机通过，包括 100000 次随机 allocator 操作、原回归、RV32 virt ELF 编译链接。S31 完整 SDK/真机、QEMU 运行不具备；不能声称实机通过。当前没有迁移真实应用或无线。动态 PCM 池、跨核分配器、DMA 资格/停机后回收、完整栈保护、真正抢占和 tickless 留待单独阶段，避免破坏 0.10.1 已验证路径。
