# MYYKernel Native 0.10.6 — Native service foundations (qualification stage)

## 基线
0.10.5.3 用户实机：I2C0 硬件读取 7778+12777=20555、FAIL=0，Core0 静态服务5.1–5.2%，活跃44.2%，WFI路径94.5%/99.9%，九组音频PASS，384k/60s 90000 blocks、MIN_AHEAD=22、CRC/UNDERRUN=0、TE626/626。仍未实测模拟输出、真实触摸事件、整机功耗。

## 本次完成
- kernel/service_sync.{h,c}: 非阻塞计数信号量、普通/递归互斥锁（非零调用者唯一 token）、事件位 any/all + clear-on-consume、固定容量前后端插入 FIFO。队列最大64项、单项最大256B、调用方提供存储。所有对象初始化后发布，销毁/重置必须由调用方确保无并发访问。NS_AGAIN 表示暂时不可执行（锁争用、队列满/空、条件未满足），调用方必须在安全点重试，不能忽略，NS_INVALID 表示参数或分配/所有权失败。没有等待者队列、优先级继承、公平性保证、ISR安全承诺。无动态分配或 FreeRTOS 依赖。
- 每核可拥有8个协作式回调任务，64位微秒期限，轮转选择就绪项、睡眠/完成状态。仅任务模型和启动自检，尚未挂入常驻服务循环，不是独立栈/完整抢占任务。回调必须短小、主动返回，不允许阻塞；期限由调用方提供。任务和锁不自动回收持有资源。
- 已有64KiB SRAM/2MiB PSRAM arena 外部加锁，保持配额、代数句柄、DMA未资格。增加 myy_mem_shared_take/put，只有双核启动自检通过才开放；均限前台，争用返回NS_AGAIN。旧Core0 bool API仍保留并使用同一把锁；不能把失败free当成功。不同arena独立gate，统计也加锁。原始arena不是并发安全的，发布后禁止绕过锁。数据指针所有权由调用方管理，不可跨核同时释放/访问同一块。
- 启动阶段两个原抢占任务都退出、PSRAM arena回收后，在原启动栈上做每核256轮双向队列值校验、计数信号量、递归互斥计数、交替SRAM/PSRAM分配/写读/释放，最后事件位交换。先在每核执行协作任务模型的两任务三轮虚拟期限测试。Core0等待Core1完成后验证总计512轮及arena无泄漏。通过才开放新共享接口；探针失败默认halt（避免继续使用不可信arena），可以使用 -DMYY_SERVICE_PROBE=OFF 编译回退。没有改变已验证的IRQ trap、UI、硬件I2C、音频、Tickless路径。测试IRQ关闭，非运行时抢占资格。
- tools/audit_wireless.py：读取本地指定SDK S31 esp_adapter.c回调表，并扫描该SDK中esp_wifi/bt/esp_coex/esp_phy目录下esp32s31路径的.a，nm -u列出未定义符号；不是最终链接依赖集合，可能包含库内定义的符号，也可能漏掉其他目录中的库。缺少归档/工具失败返回非零。没有将RF或无线库链接进工程。

## 构建 / 回退
MYY Bin Builder导入完整ZIP，原入口 ports/s31/idf_probe，原SDK/配置，建议保留0.10.5.3作回退。默认 MYY_SERVICE_PROBE=ON。若自检超时/失败或启动异常，清CMake缓存后设置 -DMYY_SERVICE_PROBE=OFF，保留旧单核arena入口，新跨核接口保持禁用；原有WFI/I2C选项不变。

目标启动日志（示例，非实际S31测试）：
```
MYYK 0.10.6 S31 native service primitives qualification
MYYK SERVICE PROBE RESULT=PASS C0=1 C1=1 ERR0=0 ERR1=0 OPS_PER_CORE=256 MUTEX_COUNT=512 SHARED_ARENA=1 TASK_MODEL=1 SCOPE=BOOT_FOREGROUND SIMD=UNQUALIFIED WIFI=OFF
```
ERR=1任务/时间边界、2队列、3信号量、4互斥、5arena、6事件；探针失败可能在持有资源时超时，因此不继续运行，改用编译回退。C0/C1=1成功、2失败、0未完成。保留原FPU、I2C、Tickless、384k/60s、栈水位、TE及九组音频日志；补测真实触摸和物理按键。

## 无线适配审计（不是兼容层完成）
在 c43d665a 的 ESP32-S31 esp_adapter.c 中，g_wifi_osi_funcs 需要中断分配/屏蔽、ISR yield、信号量、递归互斥、队列、事件组、任务创建/绑核/延时/当前任务、内存及DMA能力、NVS、PHY、定时器、随机源等。当前原语只覆盖非阻塞前台语义，不能直接替换阻塞式 API 或回调 ABI。任务独立栈/抢占、阻塞/唤醒、ISR入队、内存DMA/cache、NVS及PHY/射频共存需完成并实际链接才能宣称兼容。蓝牙依赖仍待实际库清单审计。

本地执行（在装好ESP-IDF和工具链环境下）：
```
python3 tools/audit_wireless.py "$IDF_PATH" --out wireless_audit.txt
```
源：https://github.com/espressif/esp-idf/blob/c43d665a/components/esp_wifi/esp32s31/esp_adapter.c

## SIMD 决策
乐鑫文档说明S31仅Core1具有PIE协处理器，并要求SIMD可访问栈。当前已验证FPU32的288B trap保持原样。没有执行XespV/PIE指令，没有增加未经确认的CSR或寄存器编码，不把FPU测试当作SIMD测试。待SDK上下文实现、指令工具链、栈能力和Core1专用上下文都能验证后再启用，Core0不可执行PIE。参考：https://github.com/espressif/esp-idf/blob/master/docs/en/api-reference/system/freertos_idf.rst

## 实际测试与限制
见 TEST_RESULTS_0.10.6.txt。主机全量回归、双线程探针40轮（20480轮交换和分配释放）、RV32裸机virt编译链接、两个新增C模块的RV32 ilp32f对象编译通过；无线审计工具只用合成SDK归档测试，未拿到实际SDK归档。QEMU未安装，S31完整SDK未安装，未构建完整S31固件、未做板上启动自检。不能据此宣称无线或SIMD已移植。
