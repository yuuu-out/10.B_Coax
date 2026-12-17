# 正式固件验证

## 2026-12-17 修复 `main.c` 漏调 `delay_init(480)` 使 `1500 ms / 350 ms / 150 ms` 继电器延时真正生效（D25）

- 针对用户反馈“接 `470 pF` 负载 `LOAD` 仍受继电器切换影响（`349.4 kHz`），但紧接 `CAP 10` 首个即准确（`332.3800 kHz`）”，通过 `delay.c` 与 `CoaxCable_HMI_Link.map` 定位出 `main.c` 漏调 `delay_init(480)` 致使 `g_fac_us = 0`、全工程 `HAL_Delay()` 仅等 `~2 ns` 即返回的根因；已在 [main.c](User/main.c) 的 `sys_stm32_clock_init(192, 5, 2, 4)` 之后补入 `delay_init(480);`，并通过 `.map` 确认 `main.o -> delay_init -> g_fac_us` 已链接生效（此前为 `Removing delay.o(i.delay_init)`）。
- 保持 D24 实测验证结论：用户此前用 `CAP 10` 实测整机空口 `508.7429 kHz`、`10 m` 开路 `368.2005 kHz`（`f_p2p = 5.3 Hz`）及 `10～1000 pF` 9 组负载表，现有 $K_{\text{LC}} = 2.6625 \times 10^{14}$ 在 `100～330 pF` 误差仅 `±2.5%～±3.7%`；真实延时生效后 `COAX_CAP_SETTLE_MS = 1500 ms`（`1.5 s`, `> 6.4τ`）、`COAX_LOAD_RES_SETTLE_MS = 350 ms`、`COAX_RELAY_SETTLE_MS = 150 ms`（单次测长 `~1.72 s`、单次 `LOAD` `~2.05 s`，均 `< 5 s` 一半）。
- 五组 GCC C99 主机检查共 **506 项全部通过**（`94 + 50 + 95 + 78 + 189`）。
- Keil ARMCC V5.06 编译 **`0 Error(s), 0 Warning(s)`**（`Code=66172 RO-data=7588 RW-data=152 ZI-data=8544`，HEX `73,912` 数据字节，SHA256 `c78427fd...`）。`screen/tools/check_release.py` 校验通过，31 项 SHA256 一致，屏幕文件未改。待烧录复测。

## 2026-12-14 历史双控版

USART HMI 1.68.1 和 Keil ARMCC 5 全量编译均为 0 错误、0 警告。TFT 为 6,828,680 字节，HEX 共 2776 行、有效数据 44,368 字节（`Code=40702 RO=3518 RW=148 ZI=8052`）。GCC C99 主机测试 280 项全部通过（含串口屏与电脑双控 10 次单脉冲均值采集 31、SPI4 协议库 50、GP22 驱动 78、同步单脉冲与波速换算 121）。已校验 HEX 记录、工程文件引用、九个屏幕文本控件名、电脑串口 CLI、三套内嵌字库、TFT 型号与大小及 27 项 SHA256。

此前单脉冲 10 连发已在真实 H743 + 10 m 同轴电缆 + 比较器 + `CJMCU-22` 上实测通过（`dt_avg = 103.761 ns`、`p2p = 153 ps`），串口屏触摸通信亦已上板确认；当前串口屏 + 电脑串口指令双控合并版待上板烧录验收。
