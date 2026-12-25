# 同轴电缆测量装置

当前分支为 LM393 电容测长。STM32H743 按实测电容和 96.47 pF/m 换算线长，并检测终端电阻、电容或开路。电脑串口与串口屏共用参数和结果。

## 工程入口

在这台 Mac 上双击 [Open-10.B_Coax.command](Open-10.B_Coax.command) 打开 VS Code 工作区，按 ⇧⌘B 编译 Debug。独立输出和主机测试见 [macOS 构建说明](STM32/MacGCC/README.md)。下表中的 HEX 和 AXF 来自原 Keil 工程。

| 内容 | 位置 |
| --- | --- |
| Keil 工程 | [STM32H743.uvprojx](STM32/Projects/MDK-ARM/STM32H743.uvprojx)，目标 CoaxCable_HMI_Link |
| MCU 下载文件 | [CoaxCable_HMI_Link.hex](STM32/Output/CoaxCable_HMI_Link.hex) |
| MCU 调试文件 | [CoaxCable_HMI_Link.axf](STM32/Output/CoaxCable_HMI_Link.axf) |
| 屏幕工程与下载文件 | [CoaxCable.HMI](screen/CoaxCable.HMI)、[CoaxCable.tft](screen/CoaxCable.tft) |
| 验证与交接 | [VALIDATION.md](docs/VALIDATION.md)、[HANDOFF.md](docs/HANDOFF.md) |

应用源码在 STM32/User，驱动在 Drivers，测试在 Tests，屏幕工具在 screen/tools。TDC 源码和纯算法测试保留，当前主程序不初始化 GP22 或 TIM5 发波。

## 操作

1. 接准确的 10 m 电缆，远端开路。点校准或发送 CAL 10m，只修正测长系数 K_len。
2. 接待测电缆，远端开路。点长度检测或发送 1 10。
3. 保持同一根电缆，末端接负载。点负载检测或发送 LOAD。

换电缆后重新开路测长。终端电容会计入总电容，不能带着终端电容反算线长。负载检测使用保存的开路参考，不自动覆盖它。

| 串口命令 | 功能 |
| --- | --- |
| 1、1 10、MEAS 10、CAP 10 | 测频、电容与长度，可选 1～64 次 |
| CAL 10m | 已知 10 m 开路线长校准 K_len |
| CALZERO | BNC 不接电缆时重新测空口 |
| C0 96.47 | 设置单位长度电容，单位 pF/m |
| CALINFO、STAT | 查看测长 K_len、测容 K_cap、空口和状态 |
| LOAD、LOAD BARE、LOAD 5m | 标准负载、裸元件、显式指定线长 |
| RS 20、RZERO 2.120 | 设置标准电阻和零点，单位 Ω |
| ADC、FREQ、RELAY | 硬件诊断 |
| STOP、0、CAP OFF | 停止并归位 |
| RESET、HELP | 恢复默认值、帮助 |

TDC N 使用电容法测长。SELF 与 FREQ 做一次 LM393 采集。CALP1/CALP2 各自是 CAL 的别名。WIDTH、EDGE、RANGE、SPEED、T0、CONT 在本分支不可用。

## 测长与负载测量

校准前后可用 `CALINFO` 核对两个系数。`K_len` 只用于计算原始长度和短线补偿。`K_cap` 沿用台架测容系数，负责屏幕开路电容、终端电容及裸电容。点屏幕校准或发 `CAL 10m` 后，开路电容仍由测得的频率换算，因此可能与标称线长乘以电容率不同。

- 常规测量用屏幕“负载检测”或 `LOAD`。先让同一根线远端开路测长，再接负载。测容用这根线的开路频率和接负载后的频率作差分，测阻用 ADC 分压、Rs 和 RZERO。两者都不扣除按显示长度推算的量。若开路参考丢失，请重新开路测长。
- `LOAD BARE` 适用于 BNC 直接接元件。裸电容和开路电容都使用空口基准，`CALZERO` 必须在 BNC 空置时执行。
- `LOAD 5m` 等显式指定长度的指令使用输入长度和 C0 估算线缆电容。即使输入长度与显示值相同，也按输入估算。需要实测差分时发 `LOAD`。

## 分段补偿

在本地 Mac 版中，普通测长指令和屏幕的长度检测键先用开路频率和 K_len 换算原始长度，再调用一次 `cable_cal_correct_length_mm`。串口的 `L` 和屏幕显示补偿后的长度，第二行 `raw_len` 显示原始长度。原始开路频率保留给负载检测。

| 原始长度 x（mm） | 补偿后的长度（mm，四舍五入） |
| --- | --- |
| 0 ≤ x ≤ 1000 | 四根样线分段线性插值，停用时直接输出 x |
| 1000 < x ≤ 7600 | x × 1.078627 |
| 7600 < x < 10000 | 8198 + (x − 7600) × 1802 / 2400 |
| x ≥ 10000 | 10000 + (x − 10000) × 9600 / 9340 |

短线试验建议先让 BNC 空置，发送 `CALZERO`，等成功后发 `CALINFO`，确认 `short_fit=linear4` 和 `empty_source=CALZERO`。逐根接线，远端开路，每根发三次 `1 10`，每次等结果返回。若未执行空口校准，使用 `builtin` 的另一组插值点。两组点和局限见[验证记录](docs/VALIDATION.md#短线四点补偿验证)。

普通测量时，`correction=linear4` 表示已应用短线补偿。使用不超过 1 m 的线做 `CAL`、电容率偏离 96.47 pF/m 或 K_len 超出参考值 2.6625e14 的 90%～108% 时，短线保留原始输出并标记 `raw`。原始长度超过 1000 mm 始终使用 `piecewise`。启用短线补偿时，原始 1000 和 1001 mm 分别显示 1079 和 1080 mm，停用时仍会从 1000 跳到 1080 mm。

补偿后的上限为 50000 mm，原始读数从 48918 mm 起会报范围错误。已知线校准建议沿用 10 m 开路线。`CAL` 直接回显参考长度并标记 `correction=reference`。仓库原有 Keil HEX 未更新。

## 默认参数

- 空口频率为用户实测 508831.8 Hz，上电即有效。CALZERO 可临时覆盖，重启或 RESET 恢复内置值。
- 单位长度电容为 0.9647 pF/cm，即 96.47 pF/m，内部以 0.01 pF/m 保存。
- 本地源码默认 K_len 为 2.60325e14，K_cap 为 2.6625e14。前者根据 19.6 m 开路线两批频率拟合，仍待上板验证。10 m 校准后的 K_len 存在 RAM 中，重启恢复默认。
- 标准电阻为 20 Ω，零点补偿为 2.120 Ω。
- 测长先归位等 150 ms，再切电容通路等 1500 ms，默认十次 50 ms 门控，以 1/f² 的平均值换算电容。
- 屏幕显示线长 cm、开路电容 pF、样本数及终端负载。时间栏保持 -- ns。

## 接线

| 功能 | 接线 |
| --- | --- |
| 电脑串口 | USART1，PA9/PA10，115200 8N1 |
| 串口屏 | USART2，PA2/PA3，115200 8N1，收发交叉、共地 |
| LM393 | PA15，P2-43，TIM2 外部计数 |
| 继电器 | K1=PD4，K2=PD5 |
| 分压 ADC | U1=PA5，U2=PA7，短接 P1-3 与 P1-5 供给 VREF |
| 放电通路 | PH11 静态低电平，经原 50 Ω 回路放电，保持原接线 |

归位物理 NC 通路在代码中仍名为 COAX_PATH_TDC，该名称不代表执行 TDC 测量。屏幕为 TTL 串口，5V 供电不代表所有信号脚能承受 5V。

## 构建与检查

在工程根目录运行，Keil 路径按本机安装位置调整。

```powershell
./STM32/Tests/run_tests.ps1
./STM32/build.ps1 -Keil 'D:/keil2/UV4/UV4.exe'
python screen/tools/check_release.py
```

主机测试使用隔离的频率、ADC 和 UART 桩。发布检查核对工程引用、HEX、屏幕资源和 SHA256SUMS.txt。软件检查与上板验收分别记录。

## 屏幕维护

TJC1060X570_011C_I，1024×600，GB2312，使用 USART HMI 1.68.1。打开 screen/CoaxCable.HMI，编译并输出 CoaxCable.tft。页面使用 sendxy=1、bkcmd=0，同一按钮按下和抬起后触发。

三个按钮的 Y 坐标均为 448～523，长度检测 X=32～335，负载检测 X=360～663，校准 X=688～991。动态控件为 tState、tType、tCal、tLen、tLoad、tCap、tTime、tCount、tMsg，字体为 32、24、48 像素三套黑体。

底图脚本 screen/tools/build_real.py 依赖 Pillow 和微软雅黑，会重写页面，使用前应保存手工调整。

## 清理与历史

操作说明集中在本文件，开发上下文、进度、决策和对话保留在 docs。旧压缩包、流水灯屏幕、过期草案、TDC 离线试算及编译中间产物已移除。源码、测试、调试配置、HEX/AXF/MAP 和正式屏幕资源保留。可再生成的文件加入 .gitignore。

历史文件可从清理前提交 e928033 查询，本轮没有提交或推送。
