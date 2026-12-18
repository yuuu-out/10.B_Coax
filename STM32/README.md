# STM32H743IIT6 同轴电缆测量固件

## 2026-12-18 当前 LM393 电容测长分支

本分支正式测长使用 LM393，已知单位长度电容为 96.47 pF/m。主程序不初始化 GP22 或 TIM5 发波。屏幕与电脑串口共用电容测长，时间栏显示 -- ns。操作、校准语义和验证入口见 [电容测长说明](LM393_LENGTH.md)。下文 TDC 与历史阶段记录不代表本分支当前行为。


配套文件为 `screen/CoaxCable.HMI`、`screen/CoaxCable.tft` 和 `STM32/Output/CoaxCable_HMI_Link.hex`。同时支持**串口屏触摸触发**（`USART2 PA2/PA3`，115200 8N1）与**电脑串口指令调试/触发**（`USART1 PA9/PA10`，115200 8N1）：点击屏幕「长度检测」或电脑发送 `1 10`（及 `1`、`SELF`、`CONT ON/OFF`、`EDGE FALL/RISE`、`SPEED <m/s>`、`HELP` 等）均直接驱动 STM32 `TIM5`（`P1-31 PH10 -> TDC STA` 上升沿、`P1-32 PH11 -> 电缆+比较器 -> TDC SP1` 默认下降沿）执行同步 `400.00 ns` 单脉冲测量，不经过 FPGA `SPI4`，且两端测量结果均实时刷新到串口屏并输出到电脑串口。

当前按 10.00 m 电缆实测往返均值 `103.761 ns` 写入未校准（`t₀ = 0`）等效波速 `192,750,648 m/s`（`~1.9275×10⁸ m/s`），未做两点校准前长度仍标明估算。屏幕显示平均往返时间 `ns`、有效样本数和估算长度 `cm`。负载识别、开路电容、校准尚无正式后端，保留空值与未就绪提示。

## 构建与验证

在 `STM32` 目录运行 `./Tests/run_tests.ps1` 和 `./build.ps1`。Keil 入口 `Projects/MDK-ARM/STM32H743.uvprojx`。
