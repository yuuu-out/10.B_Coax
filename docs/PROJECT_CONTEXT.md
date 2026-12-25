# 项目背景与技术上下文

当前操作见 [工程 README](../README.md)。以下保留开发与实测历史，较早的路径、参数和阶段描述按记录日期理解。已删除的历史附件可从清理前提交 e928033 查询。


2026-12-18 最新默认空口为用户实测 508831.8 Hz，上电即有效，CALZERO 可重新测量，RESET 恢复此值。默认 K 和 96.47 pF/m 电容率保持。

## 2026-12-18 当前 LM393 电容测长分支

本分支正式测长使用 LM393，已知单位长度电容为 96.47 pF/m。主程序不初始化 GP22 或 TIM5 发波。屏幕与电脑串口共用电容测长，时间栏显示 -- ns。操作、校准语义和验证入口见 [电容测长说明](../README.md)。下文 TDC 与历史阶段记录不代表本分支当前行为。


## 2026-12-17 当前正式构建（纯 STM32，`COAX_TIM5_BENCH=0`，D21～D23）

- **配套交付物**：`screen/CoaxCable.HMI`、`screen/CoaxCable.tft`（`6,828,680` 字节，零改动）与 `STM32/Output/CoaxCable_HMI_Link.hex`（SHA256 `0af17cce...`，`Code=64100`，`70800` 数据字节，默认激励脉宽 `100.00 ns`）。
- **负载检测时序**：切入分压通路后等 80 ms 采样。切入 LM393 通路后等 150 ms 再测频，开路参考与校准沿用这一等待时间。测频窗口仍为 50 ms，归位等待仍为 20 ms。稳定性待上板复测。
- **纯 STM32 硬件接口（已按 `STM32H743IIT6 CB V1.5_SCH.pdf` 与 `DS12110` 锁定）**：
  - **TDC 脉冲与通信**：`PH10(P1-31)->STA`、`PH11(P1-32)->电缆/比较器->SP1`、`SPI2 + INT/RTN/DIS (P1-34..40)`。
  - **继电器 `K1/K2`**：`PD4(P2-37)` 控制 `K1`（常闭 `NC`=TDC，常开 `NO`=接 `K2`）；`PD5(P2-36)` 控制 `K2`（常闭 `NC`=`LM393` 电容，常开 `NO`=`Rs=20Ω`）；上电及每次测量结束默认归位 `K1=OFF, K2=OFF`（TDC 通路）。
  - **直流分压双路 ADC**：`PA5(P1-18, ADC1_INP19)` 测 $U_1$（`Rs` 上端）；`PA7(P1-20, ADC2_INP7)` 测 $U_2$（`Rs` 下端/`K2 NO`）；**必须用跳线帽短接 `P1-3 (3.3V) ↔ P1-5 (VREF)`**（PCB 上 `VREF+` 默认悬空）。
  - **`LM393` 方波测频**：`PA15(P2-43, AF1 TIM2_ETR)` 32 位硬件外部脉冲计数 + `TIM3` 1 MHz 门控（50 ms 边沿同步，零中断）；$K_{\text{LC}} = 2.6625 \times 10^{14}\ \text{pF}\cdot\text{Hz}^2$，默认 $f_{\text{empty}} = 514\text{ kHz}$。
- **双端全功能交互能力**：串口屏（`USART2 PA2/PA3`）三大主按钮全部就绪——「长度检测」（10 次 TDC 平均 + 自动切 `LM393` 测开路电容 $C_0$ 与 $f_{\text{open}}$）、「负载检测」（前置测长保险 → `Rs=20 Ω` 分压快判 `<150 Ω` 电阻 → `LM393` 双重基线扣 $C_0$ 以 `45.0 pF` 阈值判电容/开路，刷新 `tType`、`tLoad`、`tMsg` 并保留 `tLen`/`tCap`）、「校准」（10 m 开路校准更新 $v_p$ 与 $c_0$）；电脑串口（`USART1 PA9/PA10`，`115200 8N1`）同步支持长度（`1`/`1 10`）、负载（`LOAD`/`LOAD BARE`/`LOAD <len>`）、校准（`CAL`/`CALP1`/`CALP2`/`CALZERO`/`CALINFO`/`T0`/`C0`/`RS`/`RZERO`）及硬件诊断（`ADC`/`FREQ`/`RELAY`），双端结果实时互通上屏。

## 2026-12-14 历史构建：串口屏对接 STM32 10 次同步 400 ns 单脉冲平均测长版（`COAX_TIM5_BENCH=0`，D20）

- **配套交付物**：`screen/CoaxCable.HMI`、`screen/CoaxCable.tft`（`6,828,680` 字节）与 `STM32/Output/CoaxCable_HMI_Link.hex`（SHA256 `36de7dbb...`，`Code=40702`）。
- **当前运行机制（D20，17:27 双端控制更新）**：**串口屏（`USART2 PA2/PA3`，`115200 8N1`）点击「长度检测」与电脑串口（`USART1 PA9/PA10`，`115200 8N1`）发指令（`1`、`1 10`、`SELF`、`CONT ON/OFF`、`EDGE FALL/RISE`、`SPEED`、`HELP` 等）同时可用**——共享同一 `TDC-GP22`（`SPI2`，默认 `SP1` 下降沿）与 `TIM5`（`P1-31 PH10 -> STA`、`P1-32 PH11 -> 电缆+比较器 -> SP1`，`400.00 ns` 同步单脉冲，无需 FPGA `SPI4`）。点击串口屏执行 10 次单脉冲均值测长并回传电脑串口；电脑发 `1` / `1 10` 测得的结果也会同步刷新到串口屏上。当前默认波速为 10 m 线实测等效值 **`192,750,648 m/s`（`~1.9275 × 10⁸ m/s`，$t_0=0$）**。负载识别、开路电容、两点校准仍保留未就绪提示待后续接入。

## 2026-12-14 正式实测版基线（`COAX_TIM5_BENCH=0`）

配套文件为 `screen/CoaxCable.HMI`、`screen/CoaxCable.tft` 和 `STM32/Output/CoaxCable_HMI_Link.hex`。取消预设结果和人工场景选择。只有 FPGA SPI4 和 GP22 SPI2 测量链通过检查并取得有效时间，才显示长度。默认波速 2.00×10⁸ m/s，系统延时按零处理，未校准长度仅为估算。负载识别、开路电容、校准尚无正式后端，保留空值与未就绪提示。

正式固件 COAX_TIM5_BENCH=0。TIM5 与串口指令闭环仅留作独立台架构建，正式路径不初始化 TIM5。SPI4 端口和协议驱动取自本地历史 4934948，核对 origin/FPGA 2f25e9b，未改 FPGA 目录。Mode 0，1.875 MHz，6 字节大端帧。启动前读 WHO、确认停波、TEST 双码型回读，再初始化 GP22，写 CTRL=1，核验 CTRL 和 STATUS。结束或中断时发停波指令、核验回读并关闭 EN_START。失联无法保证物理停波，恢复后重试。STATUS 的使能回显不能替代示波器。

采集窗口 1200 ms，最多 64 个有效样本，最少 8 个。保留 STOP1 有命中、无超时、时间在 (0,1000 ns] 的样本，排序后两端各去 floor(N/4) 再平均。屏幕显示时间 ns、有效样本总数和估算长度 cm。计算为 L = v × (t − t₀) / 2。不足、超时或通信异常时不输出新长度。

以下旧版记录与上述内容冲突时，以本次交接为准。

更新日期：2026-12-01，用户时区 America/Los_Angeles。本文件记录当前背景和架构；进度见 [PROGRESS.md](PROGRESS.md)，选择依据见 [DECISIONS.md](DECISIONS.md)，接手操作见 [HANDOFF.md](HANDOFF.md)。

## 最新接手状态（2026-12-01）

本次 Codex 阅读用户提供的 `交互文档AI/2026-12-01_0259_当前开发进度总结.md`，并对照 DECISIONS D14、CHAT_HISTORY 续-07/08 及 HANDOFF 后续记录。以下实物进展和用户选择来自这些既有记录，本轮未重新查看原始实拍、操作实物或取得新的点击验收。

- 2026-11-30 的交接已登记配套程序烧录成功反馈、真屏点亮显示模拟初始页、H743 与转接板接线；不再沿用“尚无任何烧录反馈/仍未接线”的旧状态。按钮全分支与串口日志验收仍未完成。
- D14 已确定外置 TDC-GP22 的 SPI 归 STM32H743，高速比较器的 START/STOP1 直接进入 GP22；具体 SPIx/引脚、控制信号完整清单和驱动尚未落实。芯片/模块电气与时序参数在编码前须依据实际资料核对，本轮不作新的器件性能验证。
- FPGA 激励/测频配合、LM393 电容测量、R/C 解算及校准方案仍有待队友确认和实测的部分；Word v2 是已生成的对接文档，文件存在不证明已发送或队友已同意。
- 当前源码、HEX、HMI、TFT 的九项既有 SHA256 本轮全部匹配，软件仍是固定数据模拟后端，没有新增真实 TDC 驱动、动态数值或掉电保存实现。

## 一、项目与人员

项目名：同轴电缆长度与终端负载检测装置。项目根目录 `E:\task\10.B_Coax`，原有 `readme` 标注“2023年B题同轴电缆测量仪”。用户提供的是包含附加要求的题目 PDF，不能用网络上其他版本替代本机题目。

目标是从同轴电缆始端接入，测量长度、电缆开路电容，以及终端电阻/电容，串口触摸屏提供操作与结果。用户负责 STM32 与串口屏；队友分别负责 FPGA、测量硬件。整机算法和采集边界尚需共同确定。

用户明确选择：STM32H743IIT6、TJC1060X570_011C_I、EP4CE115，使用 Keil 和 ST-Link。用户要求本项目每次讨论的新结论加入 Obsidian，并要求 Codex、Antigravity、Claude Code 交替开发时共用此套记忆。

## 二、题目目标与验收边界

以下来自已读取的题目和项目笔记；这是目标，不是已实现性能。

| 项目 | 要求 |
| --- | --- |
| 测长原理 | 必须采用反射法，可通过入射/反射时间差、相位等信息求长度 |
| 基本长度 | 末端开路，10～20 m，误差绝对值 ≤5%，单次检测 ≤5 s |
| 提高长度精度 | 10～20 m，误差绝对值 ≤1%，单次检测 ≤5 s |
| 负载类型 | 开路、电阻、电容；先开路测长，再保持电缆长度不变检测负载 |
| 终端电阻 | 10～30 Ω，参数测量误差绝对值 ≤10% |
| 终端电容 | 100～300 pF，参数测量误差绝对值 ≤10% |
| 短电缆发挥指标 | 最小可测长度 ≤1 m，仍满足 ≤1% 和 ≤5 s |
| 文件前部附加目标 | 从 50 cm 起测，上限尽量提高；没有单独明确 50 cm 点的精度 |
| 其他测量 | 电缆开路时的自身电容，需与终端负载电容区分 |
| 校准 | 适应不同材质电缆，正式测评前安排 |
| 操作和显示 | 长度检测、负载检测一键启动；显示工作状态、长度、负载类型/值、校准信息 |
| 供电 | 不大于 6 V 的单电源 |
| 正式测评 | 仅通过长度/负载启动，不进行其他调整；不得使用测距传感器及摄像头 |

长度不能仅由电容线性换算替代反射测量。正式电阻/电容参考值按题目用 LCR 测试仪测定。当前双电源调试准备不代表整机单电源约束已满足。

## 三、硬件与资料

| 硬件 | 已知情况 | 状态 |
| --- | --- | --- |
| MCU | 慧勤智远 STM32H743IIT6 CB V1.5，Cortex-M7 | 用户确认型号，当前工程器件 STM32H743IITx |
| 屏幕 | TJC1060X570_011C_I，X5，1024×600，横屏 0° | 当前 HMI 编辑器目标显示 TJC1060X570_011 |
| FPGA | EP4CE115F23C8，Cyclone IV E，AC4115L 资料 | 用户确认 EP4CE115，当前 qsf 也指定此完整型号 |
| FPGA 参考时钟 | 板级资料为 50 MHz | 细分计时方案未确认；不能认为整数计数即可达标 |
| EEPROM | 板卡资料记载 BL24C16F | 只是校准存储候选，当前没有保存实现 |
| 下载器 | ST-Link，SWD | 用户确认；11-30 交接已登记烧录成功反馈，非本轮重新烧录 |
| 屏幕供电/转接 | 用户确认 5V，提供蓝色“串口屏转接”板照片 | 额定电流、内部连通、是否带电平转换未确认 |

资料位置：

- 原题：`D:\Users\Administrator\Desktop\B题_同轴电缆长度与终端负载检测装置.pdf`。
- Obsidian 题目副本：下述笔记项目目录内同名 PDF，原题曾核对为 4 页。
- MCU 资料：`D:\jieyawenjian\慧勤智远 STM32H743IIT6 CB V1.5小系统板\慧勤智远 STM32H743IIT6 CB V1.5小系统板`。
- FPGA 资料：`E:\FPGA lianxi2\115FPGA Project`，含 `ac4115l_sch.pdf`。
- 转接板原图：`D:\Users\Administrator\Downloads\IMG_3059.JPG`；Obsidian 附件有副本。
- 笔记项目目录：`E:\ObsidianNote\StudyVault\04 - 科研与竞赛\电子设计竞赛\模拟竞赛\同轴电缆长度与终端负载检测装置`。

这些是本机绝对路径，其他电脑需要映射，不能假设均存在。

## 四、当前接口与接线准备

| 链路 | 配置 |
| --- | --- |
| H743→屏幕 | USART2_TX PA2 → 屏 RX |
| 屏幕→H743 | 屏 TX → USART2_RX PA3 |
| 屏幕串口 | 115200、8 数据位、1 停止位、无校验、无流控，TTL 模式 |
| 公共地 | 屏 GND、H743 GND、屏幕 5V 电源负极共地 |
| 屏幕供电 | 用户电源板稳压 5V；电流能力待核对 |
| 电脑日志 | USART1 PA9/PA10，板载 CH340X，115200 8N1 |
| ST-Link | SWDIO→PA13、SWCLK→PA14、GND→GND；VTref/电源按手头探针定义核对 |
| H743↔TDC-GP22（D14 已定引脚） | SPI2（AF5，Mode 1 CPOL=0/CPHA=1，~1.875 MHz），Header P1-34～P1-40：`PB12` SSN、`PB13` SCK、`PB14` MISO(SO)、`PB15` MOSI(SI)、`PD11` INTN、`PD12` RSTN、`PD13` EN_START；严格 3.3 V 共地（驱动已实现） |
| H743 双管脚同步单次 400 ns 脉冲 + TDC 读回（2026-12-14 D19 当前激活） | `TIM5`（240 MHz，One-Pulse + PWM Mode 2，`CCR1 == CCR2 == 24` 零相位差）：`P1-31` `PH10`（`-> STA`）与 `P1-32` `PH11`（`-> 电缆/比较器 -> SP1`）收到 `USART1` 指令 `1`/`MEAS` 后同时只发 **1 个** `400.00 ns`（`96 ticks`）脉冲并经 `SPI2` 读回 TDC 时间间隔回传串口 |
| 板载 EEPROM（BL24C16F） | `PH4`（I2C2_SCL，P1-14）、`PH5`（I2C2_SDA，P1-15），板载 4.7 kΩ 上拉（原理图已核实，尚未编码） |
| MCU↔FPGA | 尚未与队友约定帧格式；H743 侧预留空闲 `PB10/PB11`（USART3，P1-25/26）作为独立 UART 候选，大量波形再评估 SPI |

PA2/PA3 配置 GPIO_NOPULL。历史记录依据 ST DS12110 Rev 10 第 63、69、138 页核对 PA3 的 FT_ha 条件；具体电气连接仍须依据实际屏幕设置和芯片条件验证，不能使用 RS232 电平。

早期串口例程的 PB6/PB7 已被当前 PA9/PA10 电脑口配置替代。早先“未接线”反馈已被 11-30 的接线/点亮与烧录反馈记录更新；当前仍缺按钮全分支及串口日志验收，不能把点亮等同完整双向通信通过。

## 五、软件环境与入口

| 内容 | 当前值 |
| --- | --- |
| 操作环境 | Windows、PowerShell，本地路径含中文与空格 |
| Keil | `D:\Keil5\UV4\UV4.exe`，历史文件版本 5.24.2.0 |
| MCU 编译器 | ARMCC V5.06 update 5，build 528 |
| 设备包 | Keil.STM32H7xx_DFP.2.7.0，见 uvprojx |
| Keil 工程 | `STM32/Projects/MDK-ARM/STM32H743.uvprojx` |
| 编译目标/输出名 | CoaxCable_HMI_Link |
| MCU 产物 | `STM32/Output/CoaxCable_HMI_Link.hex` |
| 屏幕编辑器 | `E:\USART HMI\USART HMI.exe`，1.68.1.3037 |
| 屏幕源/产物 | `screen/CoaxCable_Sim.HMI`、`screen/CoaxCable_Sim.tft` |
| CubeMX | `E:\STM32CubeMX\STM32CubeMX.exe`，已发现工具但未作为当前工程生成流程 |
| 主机测试 | GCC C99，`-Wall -Wextra -Werror`，HAL 由 Tests/stubs 模拟 |
| GCC 本机优先路径 | `D:\baiduziyuan\鹏哥VScode安装包w64devkit\w64devkit\bin\gcc.exe`，不存在时测试脚本使用 PATH 的 gcc |
| 页面生成 | Python + Pillow + Windows 微软雅黑；Python 解释器路径并未写入工程构建脚本，运行前需自行核实 |
| FPGA 工程记录 | qsf 记载 Quartus Prime 18.1 Standard，未在本轮确认工具安装或重新编译 |

当前 main 先启用 Cache、HAL，调用 `sys_stm32_clock_init(192,5,2,4)`，再初始化 LED、电脑串口、屏幕，主循环执行 `hmi_app_task()`。当前配置目标 CPU 480 MHz；这不是示波器实测频率。

## 六、当前架构：仅模拟后端

```text
屏幕触摸（坐标帧）
    → USART2 中断逐字节接收 → 256 字节环形队列
    → hmi_app_task 解析帧、匹配按下/抬起
    → demo_start / demo_set_scenario / demo_set_load
    → demo_tick 按 HAL 毫秒时基推进
    → 根据状态与有效性选择图片
    → ASCII pic 指令 + FF FF FF → 屏幕
    → USART1 输出 SIM 日志
```

| 文件 | 实际职责 |
| --- | --- |
| STM32/User/main.c | 初始化、主循环、明确模拟的启动日志 |
| STM32/User/hmi_app.c/.h | USART2、队列、0x67 解析、按键映射、渲染、串口异常恢复 |
| STM32/User/measure_demo.h/.c | 无 HAL 依赖的模拟模型，状态、时序、固定结果、参考有效性 |
| STM32/User/ui_assets.h | 39 个图片编号常量，生成文件 |
| screen/tools/build_assets.py | 生成 PNG、清单、头文件及页面预览 |
| screen/sim_assets_manifest.json | 编号、文件名、位置、尺寸 |
| screen/page0_sim_postinitialize.txt | baud=115200、bkcmd=0、sendxy=1 及初始图片 |
| STM32/Tests/test_measure_demo.c | 75 项模型行为检查 |
| STM32/Tests/test_hmi_app.c | 46 项实际 HMI 解析→模型→发送命令检查 |

模型状态为 IDLE、DETECTING、HOLD、FAILED、TIMED_OUT；操作为 LENGTH、LOAD、CAL。成功延时 1200 ms，失败 900 ms，超时 4000 ms。默认场景成功、模拟负载电阻。

字段使用：`length_cm`、`cable_cap_pf`、`resistance_tenth_ohm`、`load_cap_pf`、`length_valid`、`load_valid`、`calibration`、`error`、`started_ms` 等。成功测长写入 1500 cm、1500 pF，类型开路；负载按选择写入 20.0 Ω、200 pF 或开路。校准只设置模拟状态，显示固定速度和偏移，既不计算真实长度也不保存系数。

新测长/校准清除旧长度参考，负载检测须先成功测长。新负载操作清除旧负载结果；失败/超时可保留同一电缆先前有效长度。忙状态拒绝重复操作和调试切换。

## 七、屏幕协议、布局与维护要点

屏幕→MCU：`67 XH XL YH YL EVENT FF FF FF`，坐标高字节在前，EVENT=1 按下、0 抬起。相同有效区域在 10 秒内按下后抬起才执行；半帧接收间隔超过 100 ms 清空。MCU→屏幕：ASCII `pic x,y,id` 后跟三个 0xFF。当前不解析普通控件的 0x65 事件。

当前整页背景图，不依赖原生文本控件。显示区包含状态、负载类型、校准状态、长度、负载值、开路电容、校准参数和底部提示。顶部与底部永久标注模拟。主按钮在 Y=[395,455)，调试选项在 Y=[478,522)；完整坐标表见 screen/README。

图片编号：0 背景；1～5 状态；6～9 类型；10～11 长度；12～15 负载值；16～17 开路电容；18～21 校准状态；22～23 参数；24～26 场景；27～29 负载选项；30～38 消息。必须按 00～38 导入图片并同步 ui_assets.h。

固件最小刷新间隔 50 ms、空闲约每秒重发字段、每两秒重发 bkcmd/sendxy。50 ms 是最小间隔限制，并非严格最坏响应上界；阻塞发送和实际主循环负载也影响刷新。当前“非阻塞模拟等待”不表示串口发送无阻塞，发送使用 HAL_UART_Transmit。

修改 PNG 脚本不会自动重写 HMI 二进制，必须在编辑器重新导入、编译、导出 TFT。当前 HEX/TFT 必须成对更新。真实任意数值显示尚未实现。

## 八、真实测量候选架构与原理

建议目标流程为屏幕操作→STM32 调度→FPGA/前端采集→返回有效原始值和状态→STM32 统计、校准换算→屏幕显示。真实协议、采集归属、电阻/电容电路和算法边界仍未定。

TDR 测长：`L = vp × (t_meas − t0) / 2`。已知两个同类型电缆长度可拟合 `vp = 2(L2−L1)/(t2−t1)`，`t0 = t1−2L1/vp`，或 `L=a·t+b`。例如 10 m/106 ns 与 20 m/206 ns 推得 2×10⁸ m/s、6 ns，仅为历史教学示例，当前屏幕沿用为模拟参数。

50 MHz 整数计数步长 20 ns，在该示例速度下对应 2 m；50 cm 往返约 5 ns。若 50 cm 追求 1%，误差量级约 50 ps，这是难度分析而非额外承诺。FPGA 精细计时、外置 TDC 等为候选，尚未团队定稿；串口命令往返时间不可用于纳秒级测长。

## 九、FPGA 文件的只读观察

本轮仅为背景核对，未审查或改动 FPGA：`FPGA/rtl/top.v` 含 PLL 实例和未在该模块中驱动的 ADC/DAC 数据端口；`ad9233_top.v` 含 AD9233 SPI 配置实例与 DCO 采样；`ad9233_spi.v` 含配置时序。qsf 顶层名为 `fpga`，所读模块名为 `top`，当前 qsf 中未看到明确 Verilog 文件列表。

这说明仓库有队友的 ADC 相关代码，不能写成“FPGA 完全空白”，也不能据此认定已选定完整采集方案、综合通过或与 STM32 对接成功。顶层关系与集成状态留给 FPGA 队友确认。

## 2026-12-18 用户确定的后续测长路线

- TDC 测长路线继续优化触发与等效延时补偿。
- LM393 电容测长路线使用已知单位长度电容 c（pF/m），由扣除空口寄生后的电缆电容换算 L=C/c。用户称电容率已知，本轮未提供具体数值，不能等同于固件默认值已获实测确认。
- 两条路线分别验证，暂未指定 Git 分支名称或要求切换、创建分支。

## 2026-12-18 精简后的目录

根 README 是当前操作、接口、校准和构建说明。STM32 保存源码、测试、Keil 工程及 Output 下 HEX/AXF/MAP；screen 保存正式 HMI/TFT、预览和工具；docs 保存五份共享记忆与 VALIDATION。旧备份、流水灯屏幕、过期讨论和试算、构建中间文件已移除。测量行为不变。

### 2026-12-25 · Apple Silicon Mac

本次工程目录为 `~/Developer/STM32/Projects/10.B_Coax`。根目录工作区使用 VS Code 的 STM32 Development 配置。独立构建说明见 [STM32/MacGCC](../STM32/MacGCC/README.md)。保留 Coax-LM393 与 Coax-ShortLab 独立工程。

### 2026-12-25 · 本地分段测长

CableReading.raw_length_mm 保存补偿前毫米数，length_mm 用于屏幕和标准负载流程。原始开路频率独立保留。详见[分段补偿](../README.md#分段补偿)。

普通测长在原始长度 ≤1000 mm 时按空口来源选择四点插值表。`CableCal.empty_measured` 标识本次初始化后是否已成功执行 CALZERO。`CALINFO` 和 `STAT` 增加 short_fit 与 empty_source。短线补偿目前仅在本地构建中通过主机测试。

2026-12-25 15:52 CST，四点补偿 Debug 已烧录并完成 Flash 回读、复位运行检查。尚未进行本版空口校准及实物精度验收。

### 2026-12-25 · 本地固件的独立校准参数

CableCal.k_len_pf_hz2 用于测长，k_lc_pf_hz2 用于测容。CALINFO 输出 K_len 和 K_cap。标准 LOAD 仍要求先测长，计算只使用实测开路频率、负载频率和分压数据及各自的电气参数。手动输入长度的用法见[操作说明](../README.md#测长与负载测量)。

2026-12-25 16:24 CST，板上已更新为独立 K_len 与 K_cap 的 Debug 版本。CALINFO 显示两个系数，校准与负载的实际精度待测。

2026-12-25 17:57 CST，用户将默认 K_len 改为 2.58297e14 并要求烧录，已完成。K_cap 保持 2.6625e14。复位后的 CALINFO 已确认该默认值，后续 CAL 仍可在 RAM 中覆盖 K_len。

2026-12-25 18:11 CST，本地源码和 MacGCC 构建的默认 K_len 更新为 2.60325e14，使用 19.6 m 两批记录拟合。板上仍为上次烧录版本，最近读取 K_len=2.58297e14。K_cap、空口默认值和补偿公式均保持原值。

2026-12-25 18:12 CST，板上现已更新为 MacGCC Debug 默认 K_len=2.60325e14 版本，内置空口 508831.8 Hz，K_cap=2.6625e14。
