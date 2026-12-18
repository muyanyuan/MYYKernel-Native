# MYYKernel Native 0.10.6.1.1 — Service gate recovery + stackful thread qualification

## 0.10.6.1.1 修复说明
用户实测 0.10.6.1 在旧 SERVICE PROBE 中失败（双核 ERR=2，MUTEX_COUNT=6），尚未执行新增线程探针。0.10.6 与未修订的 0.10.6.1 的 service_sync.c / service_probe.c / service_probe.h 字节相同；原故障尚不能定位到具体原因。
- 原 gate 的 strong compare_exchange 改为先读 held，再原子 exchange(acq_rel)；RV32 clang 输出单条 amoswap.w.aqrl，避免 gate 内部 LR/SC 重试循环。release 语义不变。信号量 CAS 暂不改动。
- 启动探针每32次期限检查插入1us退避，总期限从160M cycles改为640M cycles（320MHz下约0.5s到2s）。Core0 等待 Core1 结束期限改为960M cycles（约3s），保留原 watchdog 与失败停机。探针对象64B对齐。
- 新增 SERVICE DETAIL 双核日志：ITER为零起始轮次；STEP 1发送、2接收、3消息比较、4信号量give、5 take、6–9互斥锁、10–12内存、13–14事件、15轮次检查；CAUSE 0正常、1超时、2无效、3数据错误、4对端失败、5任务模型失败；RETRIES为累计重试次数。EXPECT/OBSERVED 在消息比较步骤有意义。对端失败时尽快停止，保持失败停机，不重新初始化使用中的共享内存，不跳过资格测试。
- 该版是修复候选，不声称已证实硬件根因。独立线程代码、音频、图形、硬件I2C、Tickless路径未改。若仍失败请提交 SERVICE PROBE + 两条 SERVICE DETAIL；不要关闭 SERVICE_PROBE 绕过。
- 本版实际执行完整 tests/run.sh（退出0），新增四类故障注入：发送超时、接收超时、错误消息、对端失败；RV32 service_sync汇编及service_probe对象编译通过。未进行完整S31固件链接或实机测试。见 TEST_RESULTS_0.10.6.1.1.txt。

## 基线
0.10.6 用户实机：SERVICE PROBE PASS，384k/60s 90000 blocks CRC/UNDERRUN=0 MIN_AHEAD=22，九组音频PASS，I2C0正常，Tickless双核正常。真实35秒交互新增37次触摸事件、18次进入/返回页面、189帧渲染与189次IPI，TE无异常，硬件I2C累计70697次读取零失败。交互Core0服务5.3–5.5%。这些是旧版实测，不是本版实测。

## 新增
- kernel/thread.{h,c}：每核独立绑核栈式协作调度器，最多4个槽，创建、主动yield、sleep、等待信号量/队列收发/事件/互斥锁、有限超时、退出、回收TCB、栈区重叠与64B栈底标记检查。优先级数值越小越优先，同优先级轮转；无强制时间片、无优先级继承、公平性只限同优先级。由调用者提供16B对齐、至少4096B栈；退出后由调用方确保对象不再使用并回收存储。不能从ISR调用、不能跨核迁移、不能在内部gate或IRQ屏蔽临界区阻塞；没有任务TLS/gp切换。任务函数必须有界并主动yield，不能运行不可信第三方代码。
- ports/s31/thread_switch.S：RV32 ilp32f 普通ABI函数调用边界保存ra/sp/s0-s11/fs0-fs11/FCSR及FS状态；调用者保存寄存器由编译器遵守ABI，未声称完整任意指令抢占。切换期间短暂屏蔽MIE，恢复进入切换时的MIE；gp/tp在同核共享。已有288B异步中断trap不修改。目标自检使用不同整数/浮点模式检查12+12个callee-saved寄存器及FCSR。PIE/SIMD未开启。
- 阻塞操作失败时保存当前调用栈并返回根调度器，唤醒后继续原函数；资源通知序号在尝试前读取，避免试取失败到park间丢失通知；每1ms兜底重新尝试，有限超时不延长。通知仅更新原子序号，当前不发线程专用IPI；不能称立即跨核硬件唤醒。发布资源成功后调用nt_notify(target)，无通知仍由期限兜底。无等待者优先级队列、ISR API、异步取消、自动释放持锁资源。
- ports/s31/thread_runtime.c：音频九组通过后才启动一次常驻探针；两核各2线程，固定4KiB内部栈共16KiB，额外TCB/同步对象少量BSS，实际段增量等ELF审计。每核32个跨核队列值交换及信号量ACK、局部互斥锁竞争、FCSR及寄存器yield、自身2ms睡眠、空信号量3ms超时、事件组交换。探针每轮最多执行一个短slice；既有UI/音频回调继续原调度器运行。探针期间根据期限缩短等待到最多1ms（硬件最小500us），Core1仍保留渲染IPI；探针结束后恢复原10ms/100ms策略。探针失败停止探针，不重用失败栈；非隔离内核，栈标记不是MPU，若发现栈破坏应停止使用此版并回退。栈式线程没有自动释放持有的锁。成功后回收TCB，固定自检栈仍占内部BSS，不归还Arena。统计为原UI/音频服务计时，不包含探针slice，探针期间心跳不与旧静态负载直接比较。
- 增加MYY_THREAD_PROBE CMake开关，默认ON。OFF时不保留自检栈和数据，不启动探针，原等待策略保留。无需改SDK配置，仍无FreeRTOS依赖。没有无线实际链接、没有常驻抢占、没有新SIMD指令。下一步先验证新线程实机，之后常驻抢占/独立IPI、动态栈与优先级继承、Core1 PIE上下文、无线ABI审计。

## 实机验收（目标示例，非本地实测）
继续使用MYY Bin Builder导入完整ZIP，入口 ports/s31/idf_probe。保持原SDK和硬件配置，保留0.10.6作为回退。等待原九组音频套件PASS，再观察：
```
MYYK THREAD CORE=0 RESULT=PASS ERR=0 TX=32 RX=32 REG=2 SLEEP=1 TIMEOUT=1 MUTEX=1 RUNS=... GUARD=1 STACK0=... STACK1=... LIMIT=4096 SCOPE=RESIDENT_COOPERATIVE
MYYK THREAD CORE=1 RESULT=PASS ERR=0 TX=32 RX=32 REG=2 SLEEP=1 TIMEOUT=1 MUTEX=1 RUNS=... GUARD=1 STACK0=... STACK1=... LIMIT=4096 SCOPE=RESIDENT_COOPERATIVE
MYYK THREAD SUITE RESULT=PASS PREEMPT=OFF SIMD=UNQUALIFIED WAKE=NOTIFY_POLL WIFI=OFF
```
ERR=1寄存器/FCSR；2队列发送；3信号量ACK；4睡眠；5队列接收/数据；6事件；7超时；8创建；9调度错误；10探针8秒总期限；11栈标记；12计数；13互斥锁。若多个失败，记录首个；GUARD=0始终需回退。超时只在安全点检查，不能制止恶意或不yield的线程。
完成后收集三次静态5s心跳、实测交互、ELF内存审计，并确认PCM CRC/UNDERRUN=0、九组PASS、TE无异常、I2C FAIL=0、Tickless FALLBACK=0。此探针不与384k压力同时运行，不能作为线程/音频并发资格。音频仍为数字路径测试，WIRE=UNVERIFIED，模拟输出与实际功耗未测量。
回退：-DMYY_THREAD_PROBE=OFF（清CMake缓存或重新构建）；如果崩溃、栈异常，直接使用0.10.6稳定ZIP。日志未出现时检查音频套件是否PASS。

## 测试与限制
实际执行tests/run.sh，退出0。主机ucontext双pthread模拟5轮共2560条队列消息交换（每轮512），FENV、阻塞恢复、互斥锁、栈重叠/回收/故障注入；实际常驻探针编排使用主机ucontext/FENV替代目标汇编验证（每核32条）；RV32 ilp32f C/汇编对象编译、最小SDK桩函数链接、原有裸机virt链接通过。没有S31 SDK和QEMU执行环境，未完整构建/执行S31固件或运行目标汇编，主机栈使用32KiB仅用于测试，不可用作目标栈水位。详见TEST_RESULTS_0.10.6.1.txt。
