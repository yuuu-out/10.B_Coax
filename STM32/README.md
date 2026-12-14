# STM32H743IIT6 同轴电缆测量固件

配套文件为 `screen/CoaxCable.HMI`、`screen/CoaxCable.tft` 和 `STM32/Output/CoaxCable_HMI_Link.hex`。取消预设结果和人工场景选择。只有 FPGA SPI4 和 GP22 SPI2 测量链通过检查并取得有效时间，才显示长度。默认波速 2.00×10⁸ m/s，系统延时按零处理，未校准长度仅为估算。负载识别、开路电容、校准尚无正式后端，保留空值与未就绪提示。

正式固件 COAX_TIM5_BENCH=0。TIM5 与串口指令闭环仅留作独立台架构建，正式路径不初始化 TIM5。SPI4 端口和协议驱动取自本地历史 4934948，核对 origin/FPGA 2f25e9b，未改 FPGA 目录。Mode 0，1.875 MHz，6 字节大端帧。启动前读 WHO、确认停波、TEST 双码型回读，再初始化 GP22，写 CTRL=1，核验 CTRL 和 STATUS。结束或中断时发停波指令、核验回读并关闭 EN_START。失联无法保证物理停波，恢复后重试。STATUS 的使能回显不能替代示波器。

采集窗口 1200 ms，最多 64 个有效样本，最少 8 个。保留 STOP1 有命中、无超时、时间在 (0,1000 ns] 的样本，排序后两端各去 floor(N/4) 再平均。屏幕显示时间 ns、有效样本总数和估算长度 cm。计算为 L = v × (t − t₀) / 2。不足、超时或通信异常时不输出新长度。

## 构建与验证

在 STM32 目录运行 ./Tests/run_tests.ps1 和 ./build.ps1。Keil 入口 Projects/MDK-ARM/STM32H743.uvprojx。

先断电确认接线，撤下 TIM5 PH10/PH11 及 AFG 等外部测试驱动，避免与 FPGA 或前端输出并接。SPI4 主机 PE2/PE4/PE6/PE5 分别接 FPGA 的 SCK/CS_N/MOSI/MISO 并共地。GP22 走独立 SPI2。FPGA 的 tdc_start_o 接 START，pulse_o 经模拟前端和反射检测接 STOP1。

先核对两板电平和 SOF 版本。分别更新屏幕和 MCU，串口 COM7（以实际端口为准）115200 8N1 观察 CoaxCable REAL、SPI4 自检、GP22 初始化与心跳。开路已知长度电缆后按长度检测。观察两路波形、时间、有效数、停波及误差。单独验证断线、超时和恢复后重测。停波未确认时先隔离输出并检查链路。
