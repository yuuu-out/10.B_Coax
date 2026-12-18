# 同轴电缆测量装置

当前分支为 LM393 电容测长。STM32H743 按实测电容和 96.47 pF/m 换算线长，并检测终端电阻、电容或开路。电脑串口与串口屏共用参数和结果。

## 工程入口

| 内容 | 位置 |
| --- | --- |
| Keil 工程 | [STM32H743.uvprojx](STM32/Projects/MDK-ARM/STM32H743.uvprojx)，目标 CoaxCable_HMI_Link |
| MCU 下载文件 | [CoaxCable_HMI_Link.hex](STM32/Output/CoaxCable_HMI_Link.hex) |
| MCU 调试文件 | [CoaxCable_HMI_Link.axf](STM32/Output/CoaxCable_HMI_Link.axf) |
| 屏幕工程与下载文件 | [CoaxCable.HMI](screen/CoaxCable.HMI)、[CoaxCable.tft](screen/CoaxCable.tft) |
| 验证与交接 | [VALIDATION.md](docs/VALIDATION.md)、[HANDOFF.md](docs/HANDOFF.md) |

应用源码在 STM32/User，驱动在 Drivers，测试在 Tests，屏幕工具在 screen/tools。TDC 源码和纯算法测试保留，当前主程序不初始化 GP22 或 TIM5 发波。

## 操作

1. 接准确的 10 m 电缆，远端开路。点校准或发送 CAL 10m，修正测容系数 K，保持已知电容率。
2. 接待测电缆，远端开路。点长度检测或发送 1 10。
3. 保持同一根电缆，末端接负载。点负载检测或发送 LOAD。

换电缆后重新开路测长。终端电容会计入总电容，不能带着终端电容反算线长。负载检测使用保存的开路参考，不自动覆盖它。

| 串口命令 | 功能 |
| --- | --- |
| 1、1 10、MEAS 10、CAP 10 | 测频、电容与长度，可选 1～64 次 |
| CAL 10m | 已知 10 m 开路线长校准 K |
| CALZERO | BNC 不接电缆时重新测空口 |
| C0 96.47 | 设置单位长度电容，单位 pF/m |
| CALINFO、STAT | 查看参数和状态 |
| LOAD、LOAD BARE、LOAD 5m | 标准负载、裸元件、显式指定线长 |
| RS 20、RZERO 2.120 | 设置标准电阻和零点，单位 Ω |
| ADC、FREQ、RELAY | 硬件诊断 |
| STOP、0、CAP OFF | 停止并归位 |
| RESET、HELP | 恢复默认值、帮助 |

TDC N 使用电容法测长。SELF 与 FREQ 做一次 LM393 采集。CALP1/CALP2 各自是 CAL 的别名。WIDTH、EDGE、RANGE、SPEED、T0、CONT 在本分支不可用。

## 默认参数

- 空口频率为用户实测 508831.8 Hz，上电即有效。CALZERO 可临时覆盖，重启或 RESET 恢复内置值。
- 单位长度电容为 0.9647 pF/cm，即 96.47 pF/m，内部以 0.01 pF/m 保存。
- 默认 K=2.6625e14，10 m 校准后的 K 仍在 RAM 中，重启恢复默认。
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
