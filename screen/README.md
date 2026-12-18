# 同轴电缆检测串口屏

## 2026-12-18 当前 LM393 电容测长分支

本分支正式测长使用 LM393，已知单位长度电容为 96.47 pF/m。主程序不初始化 GP22 或 TIM5 发波。屏幕与电脑串口共用电容测长，时间栏显示 -- ns。操作、校准语义和验证入口见 [电容测长说明](../STM32/LM393_LENGTH.md)。下文 TDC 与历史阶段记录不代表本分支当前行为。


配套文件为 `screen/CoaxCable.HMI`、`screen/CoaxCable.tft` 和 `STM32/Output/CoaxCable_HMI_Link.hex`。取消预设结果和人工场景选择。只有 FPGA SPI4 和 GP22 SPI2 测量链通过检查并取得有效时间，才显示长度。默认波速 2.00×10⁸ m/s，系统延时按零处理，未校准长度仅为估算。负载识别、开路电容、校准尚无正式后端，保留空值与未就绪提示。

屏幕为 TJC1060X570_011C_I，1024×600，GB2312。USART2 PA2/PA3，115200 8N1。页面启用 sendxy=1、bkcmd=0，主机解析 0x67 坐标帧。同一按钮按下和抬起才触发，测量中不接受重复操作。

| 按钮 | X 含端点 | Y 含端点 | 行为 |
| --- | --- | --- | --- |
| 长度检测 | 32～335 | 448～523 | 清空旧值，启动实测 |
| 负载检测 | 360～663 | 448～523 | 未测长先提示测长，已测长提示功能未就绪 |
| 校准 | 688～991 | 448～523 | 提示功能未就绪，保持未校准 |

动态文本为 tState、tType、tCal、tLen、tLoad、tCap、tTime、tCount、tMsg。内嵌 hei32、hei24、hei48，状态和读数由 STM32 设置 txt 属性。背景和按钮共用一张底图。

## 维护与导出

打开 CoaxCable.HMI，编译后用“文件 → 输出生产文件”生成 CoaxCable.tft。preview_idle.png 为布局预览，实屏动态字形以嵌入黑体为准。legacy_stage1 为历史资料。

如需重建底图，先关闭编辑器并备份 HMI。在工程根目录运行 python screen/tools/build_real.py，需要 Pillow 和微软雅黑。脚本复用当前 HMI 的字库和控件模板，重写整个页面，会替代手工调整。重新导出 TFT 并核对文件摘要后运行 python screen/tools/check_release.py。容器校验参考 [HMI 结构](https://github.com/eseverson/nextion-hmi/blob/main/findings/format-hmi.md) 与 [目录校验](https://github.com/eseverson/nextion-hmi/blob/main/findings/directory-checksum.md)，已用本地文件回验。
