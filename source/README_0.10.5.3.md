# MYYKernel Native 0.10.5.3 — Qualified Native Input I2C

## 0.10.5.2 实机基线
Core0/Core1 Tickless STATE=1、MASKED_OK=1、FALLBACK=0；静态约84/10次每秒定时唤醒，WFI路径88.5%/99.9%，已统计忙等为0。384k/60s 90000 blocks、MIN_AHEAD=21、CRC_ERR/UNDERRUN/FAULT=0，9/9 PASS；音频生产+ISR=37.3%，不是FLAC解码负载。TE619/619，无错误。实际功耗、真实触摸和模拟输出尚未验证。

## 修改
- 原生 I2C0 控制器、GPIO matrix、FIFO 命令链；不依赖 FreeRTOS、SDK RTOS 驱动、动态内存。GPIO47 SCL、48 SDA，CST820 地址0x15，AXP2101地址0x34。仅硬件读取，寄存器地址写入是组合读事务的一部分；实际 PMU 寄存器写入、W1C按键清除、关机读写及 DAC 独立 GPIO54/55 总线保持旧软件实现。每次读后还原GPIO输出及输入路由，保持所有写入和复位的串行所有权。
- 原有软件触摸、PMU 初始化成功后，读取PMU稳定ID寄存器0x03，检查I2C0时钟未被占用，才初始化硬件。在触摸标称400kHz（略延长SCL低电平时间）与PMU100kHz之间切换；每个器件8次稳定ID对比及一组7字节触摸报告解码。默认硬件资格成功才运行。40MHz XTAL 来自原有I2S配置，实际SCL频率未测量。硬件读取最长15字节，ACK前n-1字节，最后NACK+STOP。
- 完成状态、STOP done、RX FIFO长度、总线空闲均检查。NACK、仲裁、FIFO、超时、总线卡住或长度错误立即释放控制器，恢复旧GPIO总线，执行原有至多9脉冲总线恢复，锁存软件回退直到重启。等待使用2500次1us轮询上限（不是严格的墙钟2.5ms）；不屏蔽音频中断。触摸传输失败后若切回软件，按原短长度重读，避免把硬件错误误认为短报告不兼容；PMU失败交由原调用方处理，不重复执行写操作。回退路径仍可能因物理总线故障而失败，不保证修复硬件故障。
- 新增输入 I2C 性能日志，不在正常活动音频路径新增串口输出。保持原采样间隔、Tickless、音频、FPU、DAC、渲染与图形效果。新增统计为累积次数及最大周期；资格测试也计入计数。控制器成功后保留时钟，实际功耗需测。同步轮询仍占CPU，本版不是异步I2C或GPIO中断唤醒。

## 构建
MYY Bin Builder 导入完整ZIP，入口 ports/s31/idf_probe，保持原SDK和配置。默认 MYY_INPUT_HW_I2C=ON、MYY_TOUCH_I2C_KHZ=400。若资格失败或交互异常，清CMake缓存后用 -DMYY_TOUCH_I2C_KHZ=100 或 -DMYY_INPUT_HW_I2C=OFF。后者完全使用旧软件总线。若SDK缺少所需硬件头/关键宏，构建自动选择软件路径并记录REASON=10。原有WFI/Tickless回退选项仍适用。

## 实机验收（格式与目标，非新版实测）
```
MYYK 0.10.5.3 S31 Tickless + qualified native input I2C
MYYK INPUT I2C QUAL STATE=1 MASK=3 PMU_ID=... TOUCH_KHZ=400 PMU_KHZ=100 RESULT=PASS REASON=0 BACKEND=I2C0_READ_ONLY
MYYK INPUT I2C PROFILE STATE=1 MASK=3 TOUCH_OK=... PMU_OK=... FAIL=0 SW_READ=... REASON=0 RAW=00000000 TOUCH_MAX_CYCLES=... PMU_MAX_CYCLES=... RECOVER_OK=0 RECOVER_FAIL=0 SCOPE=SYNC_READ_ONLY GPIO_IRQ=UNQUALIFIED
MYYK AUDIO SUITE RESULT=PASS PASS_MASK=1ff EXPECT=1ff
```
STATE=0尚未资格、1已通过、2软件回退；MASK bit0触摸、bit1 PMU。REASON=2 NACK,3 timeout,4 arbitration,5 FIFO,6 busy/line stuck,7 RX length,8 软件基线不通过或控制器已占用,9 ID或触摸报告不匹配,10 禁用/头文件或关键宏缺失。SW_READ只统计运行busread软件包装器，不含所有原始软件读写。REASON=0且MASK=3且TOUCH_OK/PMU_OK持续增长为硬件运行证据。日志TOUCH_KHZ是配置目标，不是测量值。
采集3次5秒静态心跳以及真实点击、快速滑动、长按、调音量、息屏/亮屏后日志。比较UI BUS PROFILE的TOUCH_PM/KEY_PM与之前8.2%/5.8%活动和5.6%静态触摸值；不预设CPU降低比例。要求九组音频PASS、384k UNDERRUN/CRC_ERR=0、TE错误0、栈GUARD=1、Tickless两核继续STATE=1；出现回退时记录INPUT I2C QUAL/PROFILE，不需强行启用。实际音频电气链路仍WIRE=UNVERIFIED。

## 已实际运行测试与限制
`sh tests/run.sh` 退出0。新增命令链30组地址/长度测试、完成与错误优先级、实际input_i2c_hw.inc的主机字段模拟（路由恢复、拒绝占用、读、NACK、超时、总线卡死、回退、禁用、100k编译配置）。模拟不是硬件仿真，不能证明实际时序或外设行为。原有所有主机测试通过；原有S31服务层声明替代语法检查、RV32 trap编译、virt裸机ELF构建通过。QEMU未安装，未执行QEMU。完整S31 SDK未安装，未执行S31完整构建/链接；当前版本真实硬件I2C尚未验收。GPIO IRQ及异步I2C推迟，不增加新的中断路径。无线、SIMD、完整运行时抢占调度仍未实现。

## 寄存器参考
- https://github.com/espressif/esp-idf/blob/c43d665a/components/soc/esp32s31/register/soc/i2c_struct.h
- https://github.com/espressif/esp-idf/blob/c43d665a/components/soc/esp32s31/register/soc/hp_sys_clkrst_reg.h
- https://github.com/espressif/esp-idf/blob/c43d665a/components/soc/esp32s31/include/soc/gpio_sig_map.h
- https://github.com/espressif/esp-idf/blob/master/components/esp_hal_i2c/esp32s31/include/hal/i2c_ll.h
