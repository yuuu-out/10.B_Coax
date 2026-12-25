# 当前状态与接手操作

当前操作见 [工程 README](../README.md)。以下保留开发与实测历史，较早的路径、参数和阶段描述按记录日期理解。已删除的历史附件可从清理前提交 e928033 查询。


## 2026-12-17 当前正式构建（D25 + D26：真实延时生效 + 固化电阻默认零点 `R_zero = 2.120 Ω`，待烧录复测）

在 D25（[main.c](../STM32/User/main.c) 补入 `delay_init(480);` 使 `1500 ms / 350 ms / 150 ms` 真实延时生效、电容与三档电阻负载均已在硬件跑通）基础上，按用户要求在 [cable_cal.h](../STM32/User/cable_cal.h) 将开机默认残余串联电阻 **`CAL_DEFAULT_R_ZERO_MOHM` 固化为 `2120UL`（`2.120 Ω`）**（依据 `15/10/22 Ω` 共 6 组实测均偏高 `+2.126 Ω`）；保留 `RZERO <ohm>` 在线覆盖与全部电容/长度逻辑。当前 [MCU 固件](../STM32/Output/CoaxCable_HMI_Link.hex) 的 SHA256 为 `c079ec9c8f7a78701d39e8d19c6360193ca095bcf95aee4022b0a433cdb94b15`（`Code=66176 RO-data=7588 RW-data=152 ZI-data=8544`，有效数据 `73916` 字节）。主机 **510 项检查**、Keil 编译（`0 Error(s), 0 Warning(s)`）和发布校验（31 项 SHA256）均通过。

## 2026-12-16 历史构建（D21 + D22）

- **当前交付状态（2026-12-16 21:45 更新）**：
  - **终端负载自动识别与 R/C 测量（D22，串口屏「负载检测」+ 电脑串口 `LOAD` / `LOAD BARE` / `LOAD <len>`）**：
    1. **前置开路测长保险**：先末端开路测长（屏幕「长度检测」或串口 `1 10`，同时自动采集该线实测空载频率 $f_{\text{open}}$ 与开路电容 $C_0$），再接负载测负载；未测长点「负载检测」或发 `LOAD` 立即提示 `M_NEED_LENGTH`（“请先完成长度检测”）。桌面直接测 BNC 口裸元件可用 `LOAD BARE`（或 `LOAD 0`）。
    2. **先直流分压快判电阻、后 LC 测频双重基线判电容/开路**：先切 `COAX_PATH_RES`（`K1=1, K2=1`）采 `ADC1(PA5)/ADC2(PA7)`，若 `<150 Ω` 直接判**电阻**（扣减 $R_{\text{zero}}$ 与 $r_0 L$，屏幕显示 `0.1 Ω`、串口显示 `0.001 Ω`）并跳过 `LM393`；若直流开路再切 `COAX_PATH_CAP`（`K1=1, K2=0`）测 `PA15` 方波频率，优先扣减同根电缆实测 $f_{\text{open}}$（无实测时回退扣减 $c_0 \times L$），净增量 $\Delta C \ge 45.0\text{ pF}$ 判**电容**（输出 $C_L = \Delta C$），$<45.0\text{ pF}$ 判**开路**；结束后继电器自动归位 `COAX_PATH_TDC`（`0, 0`），全程保留已测长度与开路电容读数。
  - **校准模块（`cable_cal.h/.c`）**：默认 10.00 m 开路电缆校准（串口屏「校准」与电脑 `CAL [10m]`），另支持 `CALP1 <len>` + `CALP2 <len>` 两点标定（同解 $t_0 + v_p + c_0$）、`CALZERO` 空口测 $f_{\text{empty}}$、`CALINFO` 及 `T0`/`C0`/`RS`/`RZERO`。
  - **外设引脚要点（`coax_hw.h/.c`）**：**必接跳线 `P1-3 (3.3V) ↔ P1-5 (VREF)`**；`ADC1(U1)=PA5(P1-18)`；`ADC2(U2)=PA7(P1-20)`；`LM393=PA15(P2-43, TIM2_ETR + TIM3 1 MHz 门控)`；`K1=PD4(P2-37)`、`K2=PD5(P2-36)`。
  - **构建与校验结果（21:45 更新）**：
    - `STM32\Tests\run_tests.ps1`（GCC C99 `-Wall -Wextra -Werror`）：**462 项主机单测全部通过**（`62` 屏幕与负载状态机 + `50` 历史 SPI4 + `95` `cable_cal` + `78` GP22 + `177` 100 ns TDR/负载/校准/硬件 CLI）；
    - `Keil ARMCC V5.06 update 5 build 528`：**`0 Error(s), 0 Warning(s)`**，`Code=64100 RO-data=6548 RW-data=152 ZI-data=8544`；
    - `python screen/tools/check_release.py`：9 控件 / 3 字库 / `1024x600` TFT（未改动）/ HEX 有效数据 `70800` 字节（SHA256 `1e642219edb6622504c06165cec78b8f0f37caafbda1e2093bd9a7c7d697b5f4`）/ 31 项 `SHA256SUMS.txt` 全匹配。
    - **待用户烧录新 HEX 上板验收全流程**；本机未挂载 `E:\ObsidianNote\StudyVault`，Obsidian 同步登记为待同步。

## 2026-12-14 历史正式构建：串口屏对接 STM32 10 次同步 400 ns 单脉冲均值测长版（`COAX_TIM5_BENCH=0`，D20）

- **历史交付状态（2026-12-14 17:28 更新：串口屏 + 电脑串口指令双控版）**：在移除不必要自检拦截（`rc=-3`）与 `USART2` 噪声误报 `串口异常` 的基础上，已按用户要求**将电脑串口（`USART1`）发指令功能完整加回，与串口屏（`USART2`）同时可用**：
  - **点串口屏「长度检测」**：自动执行 10 次双管脚同步 `400.00 ns` 单脉冲测量求平均值（默认 `SP1` 下降沿、波速 `192,750,648 m/s`），结果直接显示在串口屏上并在电脑串口打印明细与 `[MEAS] STAT` 汇总；
  - **电脑串口发指令（`115200 8N1`）**：支持 `1`、`1 10`、`SELF`、`CONT ON` / `0`、`EDGE FALL/RISE`、`SPEED <m/s>`、`WIDTH <ns>`、`RANGE 1000/2000`、`STAT`、`RESET`、`HELP`；电脑发 `1` / `1 10` 测出的结果**同样自动同步刷新到串口屏**，修改 `SPEED` / `EDGE` 等参数对屏幕点击也实时生效。
- **构建与校验结果**：生成 `STM32/Output/CoaxCable_HMI_Link.hex`（SHA256 `36de7dbb...`，`Code=40702 RO=3518 RW=148 ZI=8052`，2776 行 / 44368 数据字节），GCC **280 项主机单测全部通过**，Keil **0 Error(s), 0 Warning(s)**，9 控件 / 3 字库 / `1024x600` TFT / 27 项 `SHA256SUMS.txt` 整包校验全部通过，`FPGA/` 与 `screen/` 零改动。
- **实物接线核对清单（全系统联调）**：
  - **串口屏（`USART2`）**：屏 `RX` ← H743 `PA2`，屏 `TX` → H743 `PA3`，屏 `GND` ↔ H743 `GND` 共地（屏幕内需刷入 `screen/CoaxCable.tft`）。
  - **脉冲与 TDC（`TIM5` + `SPI2`）**：`P1-31 (PH10)` → `CJMCU-22 STA`；`P1-32 (PH11)` → 前端电路 + 同轴电缆 + 比较器 → `CJMCU-22 SP1`；`P1-34..40` + `3.3V/GND` → `CJMCU-22 SPI2/INT/RTN/DIS`。
  - **电脑调试与指令串口（`USART1` / `COM7`，`115200 8N1`）**：既接收 `1`、`1 10`、`SELF`、`CONT ON/OFF`、`EDGE`、`SPEED`、`HELP` 等指令，也实时打印点屏幕或发指令的所有测量日志。

## 2026-12-14 正式实测版（当前源码基线，正式模式开关 `COAX_TIM5_BENCH=0`）

配套文件为 `screen/CoaxCable.HMI`、`screen/CoaxCable.tft` 和 `STM32/Output/CoaxCable_HMI_Link.hex`。取消预设结果和人工场景选择。只有 FPGA SPI4 和 GP22 SPI2 测量链通过检查并取得有效时间，才显示长度。默认波速 2.00×10⁸ m/s，系统延时按零处理，未校准长度仅为估算。负载识别、开路电容、校准尚无正式后端，保留空值与未就绪提示。

本次基于 f014eb6 及工作区已有 TIM5 改动。改造前备份在 E:/task/CoaxBackup_1214，旧版预设数据文件已移出正式目录。首次编译因旧 hmi_app.o 与 usart.o 无法重写而失败，移出这两个旧对象后全量编译和复测均通过。禁止把旧版下载文件混入本版。

USART HMI 1.68.1 和 Keil ARMCC 5 全量编译均为 0 错误、0 警告。TFT 为 6,828,680 字节，HEX 有效数据 32,308 字节。主机测试 250 项通过，含界面与采集 31、SPI4 协议 50、GP22 驱动 78、独立 TIM5 台架测试 91。已校验 HEX 记录、工程文件引用、九个控件名、三套内嵌字库、TFT 型号与大小及 SHA256。未烧录，未实测。

先断电确认接线，撤下 TIM5 PH10/PH11 及 AFG 等外部测试驱动，避免与 FPGA 或前端输出并接。SPI4 主机 PE2/PE4/PE6/PE5 分别接 FPGA 的 SCK/CS_N/MOSI/MISO 并共地。GP22 走独立 SPI2。FPGA 的 tdc_start_o 接 START，pulse_o 经模拟前端和反射检测接 STOP1。

先核对两板电平和 SOF 版本。分别更新屏幕和 MCU，串口 COM7（以实际端口为准）115200 8N1 观察 CoaxCable REAL、SPI4 自检、GP22 初始化与心跳。开路已知长度电缆后按长度检测。观察两路波形、时间、有效数、停波及误差。单独验证断线、超时和恢复后重测。停波未确认时先隔离输出并检查链路。

以下旧版记录与上述内容冲突时，以本次交接为准。

更新日期：2026-12-14。最近交接者：Google Antigravity（已按用户要求在 `f014eb6` 基础上实现 STM32 `TIM5` `PH10(P1-31)->STA` / `PH11(P1-32)->SP1` 双管脚可调间隔脉冲与 `USART1` 串口指令闭环测试 TDC-GP22，290 项主机单测通过、Keil 全量编译 0 错误/0 警告并产出新 HEX，待用户烧录实测）。项目路径 `E:\task\10.B_Coax`。

## 一、先记住当前停在哪里

第二阶段的模拟检测软件和新屏幕已完成。配套 HEX、HMI、TFT 均在磁盘。2026-12-14 已新增 **`tdc_pulse_test.c/.h` + `tdc_pulse_port.c/.h`** 并接入 `main.c` 与 `USART1`：用户无需信号发生器或 FPGA，只需把 H743 的 **`P1-31 (PH10)` 接 CJMCU-22 `STA`、`P1-32 (PH11)` 接 `SP1`**（保留 `P1-34..40` SPI2 与 `3.3V/GND`），即可在电脑串口（`USART1`，115200 8N1）发送间隔时间（`4～1900 ns`，如 `100`、`250ns`、`1.2us`、`100 10`），由 `TIM5`（240 MHz 硬件单脉冲，步进 4.17 ns）发出双脉冲、读取 TDC-GP22 实测结果并回传串口；串口屏模拟主循环保持完全兼容。最新构建结果：主机测试 **290 项全部通过**（75 模型 + 46 HMI + 78 TDC-GP22 + 91 双脉冲与串口闭环），Keil ARMCC V5.06 全量编译 **0 Error(s), 0 Warning(s)**（`Code=35418 RO=2366 RW=84 ZI=7652`），新 `CoaxCable_HMI_Link.hex`（2370 行、37868 数据字节）校验和与 EOF 检查通过。

硬件状态分层：据 11-30 交接记录，用户已反馈上一版模拟固件烧录成功、真屏 `TJC1060X570_011C_I` 已点亮初始页并完成台架接线（按钮全分支及串口日志仍待验收）；**2026-12-03 用户的 CJMCU-22（TDC-GP22）模块已到货**，已根据正反面实拍确认左侧蓝排针丝印、无板载 LDO（严禁 5 V，只接 3.3 V）及右侧超声波 `331`（330 Ω）+ `10 nF` 外围件；**当前正待用户按 SPI2 接线表连线、烧录本次新 HEX 并在 USART1（115200 8N1）回传自检结果**。所有屏幕结果仍为预设模拟值，真实测长/R/C 业务采集、校准和动态数值显示尚未接入。接口草案和 v2 Word 已生成，队友确认仍待回收。

接手后先读 AGENTS 和全部共享记忆，核对实际文件与用户最新要求再工作。

## 二、当前正确文件

| 用途 | 根目录下路径 |
| --- | --- |
| Keil 入口 | STM32/Projects/MDK-ARM/STM32H743.uvprojx |
| 目标 | CoaxCable_HMI_Link |
| MCU 下载 | STM32/Output/CoaxCable_HMI_Link.hex |
| 屏幕编辑 | screen/CoaxCable_Sim.HMI |
| 屏幕下载 | screen/CoaxCable_Sim.tft |
| 当前效果预览 | screen/preview_sim_idle.png、preview_sim_success.png，非实物截图 |
| 资源索引 | screen/sim_assets_manifest.json、STM32/User/ui_assets.h |
| 构建/测试日志 | STM32/build.log、STM32/Tests/test_results.txt |
| 验证说明 | STM32/VALIDATION.md、screen/build_validation.txt |
| 交付文件哈希 | SHA256SUMS.txt，11 项，本次读取核对全部匹配 |

旧 H743_TJC_LED 页面在 screen/legacy_stage1；旧独立工作副本和原演示只供参考。当前 HEX 必须配套当前 TFT 更新。

## 三、接手前只读检查

在 PowerShell 使用绝对路径；以下命令仅用于核对，不需要先改代码：

```powershell
Set-Location -LiteralPath 'E:\task\10.B_Coax'
git status --short
Get-Content -LiteralPath '.\AGENTS.md'
Get-Content -LiteralPath '.\PROGRESS.md'
Get-Content -LiteralPath '.\STM32\VALIDATION.md'
```

继续阅读 PROJECT_CONTEXT、DECISIONS、CHAT_HISTORY 和子目录说明。工作树原本已有大量 Drivers、User、Keil 配置、Output 改动与未跟踪文件，甚至旧 Output 删除记录。它们不是本轮文档任务造成，不得清理、重置或把所有改动算作自己的成果。FPGA 本轮 `git status --porcelain -- FPGA` 为空，但不代表 FPGA 业务已验证。

## 四、下一步建议：真实板卡验证模拟流程

这些是建议的接续步骤，尚未执行。用户当前只要求共享记忆，本轮不代为烧录或改硬件。

1. 用户断电核对转接板同名信号及 TTL 设置；确认屏电源为稳压 5V、额定电流满足屏规格、H743 与屏供电负极共地。
2. PA2→屏 RX，PA3←屏 TX。H743 可由 COM USB-C 供电；调试时不额外并联不明两路 5V 正极。屏幕升级时先断开 MCU 串口线避免多设备驱动。
3. ST-Link 按 SWD 接线，用 Keil 或兼容下载工具烧入当前 HEX；屏幕下载当前 TFT 后复位。
4. 电脑口打开 115200 8N1；MCU 应输出 `CoaxCable SIMULATION ready. NO REAL MEASUREMENTS. USART2 PA2/PA3 115200 8N1`。
5. 先不测长直接点负载：应提示先完成长度检测。
6. 成功场景点长度：先正在检测，约 1.2 秒结果保持，1500 cm、1500 pF、开路；再点负载，电阻为 20.0 Ω。
7. 改模拟负载为电容/开路再检测，分别 200 pF/开路；检测中重复点击不得重启或换场景。
8. 失败场景约 0.9 秒显示检测失败；超时场景约 4 秒显示检测超时。切回成功可重试，失败不沿用旧负载数值。
9. 模拟校准成功只显示固定参数、不存储真实系数；之后负载检测应要求重新测长。测试校准失败/超时分支。
10. 屏幕单独重启后观察当前显示和 sendxy 恢复；记录按键坐标/MCU 日志/显示是否一致、固件与 TFT 哈希、异常现象和实际耗时。

如果屏幕完全不响应，先分辨无供电、TTL/接线不符、MCU 收不到触摸、MCU 有日志但屏不刷新等阶段；不要直接改成另一个串口或丢弃已有协议。

## 五、需要软件修改时的构建步骤

```powershell
Set-Location -LiteralPath 'E:\task\10.B_Coax\STM32'
.\build.ps1
.\Tests\run_tests.ps1 | Tee-Object -FilePath '.\Tests\test_results.txt'
```

构建脚本默认 `D:\Keil5\UV4\UV4.exe`，支持 `-Keil` 参数；ARMCC 5.06 update 5、设备包 2.7.0。脚本全量编译目标 CoaxCable_HMI_Link 并核对 0 错误/警告。GCC 路径见 PROJECT_CONTEXT。测试脚本会生成两个测试 exe；不要在纯文档任务中无必要地重跑并覆盖历史记录。

屏幕使用 `E:\USART HMI\USART HMI.exe` 打开当前 HMI，检查目标、资源、初始化脚本，编译后重新导出当前目录 TFT。修改 Python 资源生成脚本或 PNG 不会自动更新 HMI。GUI 打开 HMI 时可能独占文件，做哈希读取遇到锁应先保存并正常关闭编辑器，不强制结束用户其他工作。

未来真实代码任务的顺序建议：先与队友对齐接口及真实量纲→实现能显示任意数值的界面→用可控协议输入检查异常→接真实采集→加真实校准/保存→精度和耗时验收。具体以用户下一条要求为准。

## 六、已知问题、局限和待确认项

| 问题 | 当前情况 | 下一步 |
| --- | --- | --- |
| 实物全流程验收未完成 | 交接已有接线、烧录反馈和真屏点亮记录；未取得全分支及串口日志 | 按上节验收清单补齐，不重复登记为从未烧录 |
| 固定数值图片 | 结果由 fixture 与图片选项决定，不支持任意真实值 | 扩展渲染，不能仅替换数值字段 |
| 真实校准未做 | 速度/偏移是演示值，未参与测长运算，未掉电保存 | 确定参考采集和存储方案 |
| FPGA 接口未定 | UART/SPI 只是候选，未约定帧和引脚 | 与队友确认数据量、格式、有效性和时序 |
| FPGA 文件集成状态未知 | 存在 AD9233 代码；qsf 顶层 fpga，所读模块 top | 只记录，交队友核对，不越界修改 |
| 电气条件不足 | 电源额定电流、转接板内部和屏 TTL 状态未实测 | 结合规格、丝印及实际测试确认 |
| 刷新延迟描述 | 根 README 本轮已澄清为50ms最小刷新间隔 | 实际响应上界还受同步串口/调度影响；仅澄清文档，未改代码 |
| 工程非干净工作树 | 大量已有变更及未跟踪文件 | 逐文件识别，避免全局回滚/提交 |
| 临时备份可能丢失 | 备份在本机临时目录 | 若需长期保留，由后续明确任务迁至可靠位置 |
| 多客户端读入未验收 | 已有统一入口与启动提示 | 实际切换时要求智能体复述当前阶段和未完成项，检查其回写 |

需要用户/队友提供而尚未有答案：屏幕供电额定电流与 TTL 状态，转接板内部连接，真实接线/下载现象；FPGA 输出是时间/计数/波形还是处理结果、单位缩放、完成条件、错误码、物理接口；R/C 硬件输出物理量与采集归属；真实校准参考样本。

## 七、历史备份和可读历史范围

- 迁移覆盖前 STM32 完整备份：`C:\Users\ADMINI~1\AppData\Local\Temp\CoaxCable_STM32_before_migration_20261129_eca9aa21.zip`，本次确认存在。
- 第二阶段修改前备份：`C:\Users\ADMINI~1\AppData\Local\Temp\CoaxCable_before_simulation_89ec2bf1.zip`，本次确认存在。
- 本次更新前原 AGENTS：`C:\Users\ADMINI~1\AppData\Local\Temp\coax_AGENTS_before_shared_memory_20261129.md`；其重要规则已融入新规范。
- 文档任务前文件校验基线：`C:\Users\ADMINI~1\AppData\Local\Temp\coax_memory_baseline_20261129.json`。只存路径和哈希，不存凭据。
- 历史主对话“同轴电缆长度与终端负载检测装置”11 回合、关联“解读项目代码”2 回合，已分段读取至所暴露分页结束；64 条可见消息存于 CHAT_HISTORY。
- Antigravity/Claude 原会话、线下队友讨论、实物测试记录没有可访问原文，不能猜写。

## 八、跨 AI 切换的使用方法

将项目根目录作为工作区，让接手智能体先读 AGENTS 及五份记忆，再按任务查看代码。Claude 的 CLAUDE.md 只导入 AGENTS；Antigravity 使用根 AGENTS。入口文件属于项目文档，不修改用户全局 AI 设置。

用户可直接发送：

> 接手 E:\task\10.B_Coax。先按 AGENTS.md 读取共享记忆，告诉我当前完成到哪、哪些仅为模拟、哪些尚未实物验证，再继续我指定的任务。保护已有改动，不修改队友 FPGA，结束后更新 PROGRESS、HANDOFF、必要的决策/历史和黑曜石。

验证记忆读取的方法：接手者应能指出 CoaxCable_Sim.HMI/TFT、USART2 PA2/PA3、先测长后负载、固定模拟值、121 项历史软件检查与尚无实物结果。若回答仍指向旧流水灯页或宣称真实测量已完成，应停止依赖该回答并重新读文件。

## 九、会话交接记录

### 2026-11-29｜OpenAI Codex｜建立共享记忆

- 用户任务：建立六份中文共享记忆，完整分析可访问历史、保留重要细节、不可虚构或保存凭据，不改现有源代码。
- 已完成：更新 AGENTS；创建 PROJECT_CONTEXT、PROGRESS、DECISIONS、HANDOFF、CHAT_HISTORY；增加仅导入规范的 CLAUDE 入口；README 添加导航；Obsidian 记录本次交接体系。
- 历史取证：主对话与同项目代码解读均读取至接口分页结束，保留用户与助手可见文字，排除无关聊天、隐藏推理、原始凭据和冗长工具输出。
- 检查：读取当前实现、构建/测试日志和 FPGA 相关入口；9 项既有交付 SHA256 全匹配；本次不重跑固件/屏幕构建或 C 测试。
- 文档写入前基线包含 462 个文件，其中正在被编辑器占用的 keil-assistant.log 无法取得哈希；其余文件最终逐项核对，结果在下方补记。该活动日志不属于源代码。
- 最终文件检查：排除本轮允许更新的根 AGENTS、README 及上述一个活动日志，459 个原有文件的 SHA256 均与任务前一致，无意外修改或删除；新增文件仅为五份共享记忆和 CLAUDE.md。这覆盖现有源码、工程配置、测试、资源、HMI/TFT、固件和日志等可读取文件。
- 文档检查：六份共享记忆及 Claude 入口存在，历史 64 条消息已归档，项目内的新导航链接已核对，未发现所检查格式的疑似凭据。该检查不宣称具有通用凭据识别能力。
- Obsidian 已同步：新增“共享记忆与交接.md”，README 增加入口，讨论记录追加本次要求、成果和验证边界。
- 待办：无本轮代码待恢复；接续任务等待用户指定。建议先实物联调模拟流程，再约定真实接口。

### 2026-11-29｜Google Antigravity｜接手核查与草拟 FPGA／硬件最小接口协议清单

- 用户任务：先完整读取六份共享记忆核实当前开发状态且不改源代码；随后指定“先草拟给 FPGA/硬件队友的最小接口协议清单”。
- 已读材料：完整读取 `AGENTS.md`、`PROJECT_CONTEXT.md`、`PROGRESS.md`、`DECISIONS.md`、`HANDOFF.md`、`CHAT_HISTORY.md`（全部 989 行）、`README.md`、`STM32/AGENTS.md`、`STM32/README.md`、`STM32/VALIDATION.md`、`screen/README.md`、`screen/build_validation.txt`、`SHA256SUMS.txt`、Obsidian `AGENTS.md`/`README.md`/`接口协议.md`/`方案设计.md`/`讨论记录.md`，以及只读核对 `STM32/User/*`、`usart.h`、`build.log`、`test_results.txt`、`FPGA/rtl/top.v`、`ad9233_top.v`。
- 改动文件：仅文档更新——新增可直接发给队友的 `接口协议确认清单_给FPGA与硬件队友.md`；更新根目录 `HANDOFF.md`、`PROGRESS.md`、`CHAT_HISTORY.md`；更新 Obsidian `接口协议.md`、`讨论记录.md`。未改动任何源代码、工程配置、HMI/TFT、图片、HEX 或 `FPGA/`。
- 验证命令与真实结果：只读校验 `SHA256SUMS.txt` 全部 9 项哈希匹配，`git status --porcelain -- FPGA` 为空，`screen/sim_assets/` 共 39 张 PNG；本轮为纯文档任务，未重跑 Keil 编译、屏幕编译或 C 主机测试。
- 未完成与原因：协议清单仅为草案，尚未得到 FPGA／硬件队友回复定稿；实物烧录与物理 UART 联调仍待用户上板验证。
- 下一步动作：将草案清单发给队友确认 4 项核心边界与关键参数（尤其确认 `ad9233_top.v` 是否进入正式方案、UART 还是 SPI、R/C 采集归属）；同步推进实物模拟流程验收（N01/N02），定稿后再启动串口屏动态数值显示（N04）与真实协议联调编码。
- Obsidian 同步情况：已同步更新 `接口协议.md`（追加草案 v0.1）与 `讨论记录.md`（追加 2026-11-29 接手与草案记录）。

### 2026-11-30｜Google Antigravity｜校准方法与其余指标测量原理/公式研究

- 用户任务：研究校准如何进行、除测长外其余指标（电缆开路电容、负载类型、终端电阻/电容）如何测量及核心公式。
- 已读材料：复核 Obsidian 中的原题 PDF（4 页）、`测试与校准.md`、`方案设计.md`、`同轴电缆长度与终端负载检测装置.md`。
- 改动文件：仅文档更新——新增可直接发给队友的 `与队友对接md/测量原理_公式与校准方案_给队友讨论版.md`、v1 Word `与队友对接md/同轴电缆检测装置_三方对接确认与测量校准方案.docx` 与按方案 A（D14）更新的带时间戳 v2 Word `与队友对接md/2026-11-30_0526_同轴电缆检测装置_三方对接确认与测量校准方案_v2.docx`；更新 Obsidian `方案设计.md`、`测试与校准.md`、`接口协议.md`、`讨论记录.md`；更新根目录 `DECISIONS.md`（D14）、`HANDOFF.md`、`CHAT_HISTORY.md`。未改动任何源代码、工程配置、HMI/TFT、HEX 或 `FPGA/`。
- 补充进展：用户提供了硬件队友现有的 LM393 LC 振荡测容模块原理图（$L_1=100\ \mu\mathrm{H}$、$C_{12}=C_{13}=1000\ \mathrm{pF}$，输出 P35 约 150～360 kHz 方波），已完成可用性评估、免电感误差自校准公式推导与 5 项硬件/软件风险提示（3.3 V 上拉电平、接电阻停振超时、C0G/NP0 温漂与 LM393 延时、继电器隔离、STM32/FPGA 测频归属），已同步 Obsidian 并按用户要求补充进 `与队友对接md/测量原理_公式与校准方案_给队友讨论版.md`，待实测验证。随后用户明确确定 **D14（方案 A）**：外置 TDC-GP22 的 3.3 V SPI 直接接 STM32H743（已登记 `DECISIONS.md` 及 Obsidian；尚未选定具体 SPIx 引脚，也未编写驱动代码）。2026-11-30 晚间用户上传实物通电照片：电池+双层电源板驱动真屏 `TJC1060X570_011C_I` 已正常点亮并显示 `CoaxCable_Sim.tft` 初始页面，H743 已固定并经三线接入转接板，用户反馈上一版固件已成功烧入无问题（全分支交互点击结果待用户补充确认）。
- 验证与边界：纯理论与公式梳理，无代码改动，未重跑编译或测试；所述 R/C 电路与校准流程为候选分析，待硬件/FPGA 队友回复接口确认清单后定稿。
- 下一步动作：等待队友确认 `接口协议确认清单_给FPGA与硬件队友.md` 并并行开展实物模拟流程验收（N01/N02）。

### 2026-12-01｜Google Antigravity｜输出阶段进度总结至 `交互文档AI/`

- 用户任务：将当前整体进度总结为一个 Markdown 文件，存放于 `E:\task\10.B_Coax\交互文档AI`。
- 改动文件：新增 `交互文档AI/2026-12-01_0259_当前开发进度总结.md`；同步更新 `HANDOFF.md`、`CHAT_HISTORY.md` 及 Obsidian `讨论记录.md`。未改动任何源代码、工程配置、HMI/TFT、HEX 或 `FPGA/`。
- 核对证据：现场复核 `SHA256SUMS.txt` 全部 9 项哈希匹配、`git status --porcelain -- FPGA` 为空。
- 下一步动作：待用户确认真屏 6 项交互分支通过（关闭 N01/N02），并指定从 H743 引脚规划/`tdc_gp22` 驱动、纯 C 算法校准模块、串口屏动态数值显示（N04）或 BL24C16F EEPROM 中的哪一项启动正式编码。

### 后续交接追加格式

每次追加日期/智能体/任务、已读材料、改动文件、验证命令和真实结果、未完成与原因、下一步动作、Obsidian 同步情况。结束后把上方“当前状态”更新为唯一最新版本，保留本节历史，不删除旧决策依据。

### 2026-12-01｜OpenAI Codex｜读取 Antigravity 进度总结并校正当前状态

- 用户输入：提供 `交互文档AI/2026-12-01_0259_当前开发进度总结.md`，未附新的文字开发指令；本轮限于接手核对，不执行文档内建议的编码、采购、发消息或实物操作。
- 已读：所附总结、根共享记忆相关历史和 D14、README，以及 Obsidian 项目规范、首页、README、共享记忆与讨论记录；核对九项交付哈希和 FPGA 工作树。
- 继承进展：据既有 Antigravity 记录，11-30 已有烧录成功反馈、台架接线、真屏显示模拟初始页；仍缺按钮全分支及日志验收。用户选择 GP22 SPI 接 STM32 已记录为 D14，实际 SPIx/引脚和驱动未落实。
- 修正：PROJECT_CONTEXT、PROGRESS、HANDOFF、README 中仍把“未烧录/未接线”当最新状态的文字，改为上述分层状态；保留既有历史。对接文档存在不证明已发送或队友已同意。
- 验证：本轮 SHA256SUMS 九项全部匹配，FPGA 工作树无改动；未改源码、HMI/TFT、HEX、工程配置，未重新构建或运行 C 测试；未重新查验原始实拍或实物。
- 下一步：由用户指定具体开发项；保留总结列出的引脚/GP22 驱动、纯 C 校准、动态数值显示、EEPROM 待办，不擅自开工。
- Obsidian：同步共享记忆与交接笔记、首页状态及讨论记录。

### 2026-12-02｜Google Antigravity｜研读 TDC-GP22 官方数据手册（DB_GP22_en V0.9）

- 用户任务：审阅上传的 93 页 `TDC-GP22 Data Sheet (DB_GP22_en V0.9)`，提取与本项目 TDR 测长、CJMCU-22 接线/改板及 STM32 SPI 驱动直接相关的硬性规范。
- 关键核实结论：确认 Fig. 6.1 即 CJMCU-22 外围（无 LDO、严禁开关电源噪声、`STOP1/2` 串 10 nF + 330 Ω 至 `FIRE`、需拉高 `EN_START`）；确认 Mode 1（`MESSB2=0`, `EN_ANALOG=0`, `DELVAL1/2/3=0`, `DOUBLE_RES=1` 得 45 ps / 35 ps RMS，或 `STOP2-STOP1` 实现 0 ns 零盲区）；确认 `DIV_CLKHS=1/2` 防 ALU `0xFFFFFFFF` 溢出、`0x81/0xB5` SPI 自检、Q16.16 换算公式与官方 Bug Report 避坑要点。
- 改动文件：仅文档更新——Obsidian `接口协议.md`、`讨论记录.md` 与根目录 `HANDOFF.md`、`CHAT_HISTORY.md`；未改动任何源代码。

### 2026-12-02｜Google Antigravity｜锁定 H743 SPI2 引脚并实现 `tdc_gp22` 驱动与主机单测

- 用户任务：查 H743 CB V1.5 原理图定死空闲 SPIx 引脚，按 `DB_GP22_en V0.9` 写出 `tdc_gp22.c/.h` 驱动 + 主机单测（含 `0x81/0xB5` 自检、Mode 1 `DOUBLE_RES=1` 配置、Q16.16 转 `tof_ps` 与超时处理）。
- 原理图核对结果（`STM32H743IIT6 CB V1.5_SCH.pdf`）：锁定 Header P1-34～P1-40 连续 7 脚（零板载 IC 占用、零 JTAG 冲突）——`PB12` SSN、`PB13` SPI2_SCK(AF5)、`PB14` SPI2_MISO(SO)、`PB15` SPI2_MOSI(SI)、`PD11` INTN（上拉低有效）、`PD12` RSTN（低有效）、`PD13` EN_START（高有效）；同时确认板载 BL24C16F 接 `PH4/PH5`（I2C2），预留 `PB10/PB11`（USART3）给 FPGA、`PA5/PA7/PC2/PC3` 给 ADC。
- 改动文件：新增 `STM32/User/tdc_gp22.h`、`tdc_gp22.c`（纯 C 无 HAL 依赖）、`tdc_gp22_port.h`、`tdc_gp22_port.c`（H743 HAL SPI2 Mode 1，~1.875 MHz）、`STM32/Tests/test_tdc_gp22.c`；更新 `STM32/Projects/MDK-ARM/STM32H743.uvprojx`（加入 `tdc_gp22.c`、`tdc_gp22_port.c`、`stm32h7xx_hal_spi.c`、`stm32h7xx_hal_spi_ex.c`）和 `STM32/Tests/run_tests.ps1`；同步更新共享记忆与 Obsidian。未改动 `main.c`、`hmi_app.c`、`measure_demo.c`、`screen/` 或 `FPGA/`。
- 验证命令与真实结果：
  1. `STM32\Tests\run_tests.ps1`（GCC C99 `-Wall -Wextra -Werror`）：**75 模型 + 46 HMI + 78 TDC-GP22 = 199 项全部通过**，已写入 `STM32/Tests/test_results.txt`。
  2. `STM32\build.ps1`（Keil ARMCC V5.06 update 5 build 528）：全量编译包含新增 4 个源文件 **0 Error(s), 0 Warning(s)**，已写入 `STM32/build.log`；`SHA256SUMS.txt` 既有 9 项交付物哈希完全不变（现有模拟 HEX 行为零破坏）。
- 未完成与下一步：尚未在真实 TDC-GP22 硬件上执行实物 SPI 自检与脉冲测量；下一步可继续做（1）纯 C 滤波与两层校准核心算法模块 + 单测，（2）串口屏动态连续数值显示（N04），或（3）板载 BL24C16F（I2C2 PH4/PH5）EEPROM 掉电存取。
- Obsidian 同步情况：已同步更新 `接口协议.md`、`代码编写.md` 与 `讨论记录.md`。

### 2026-12-03｜Google Antigravity｜CJMCU-22 实物核对并接入 `main.c` 上电 SPI2 非阻塞自检

- 用户任务：反馈 TDC 模块已到货并上传 CJMCU-22 正反面实拍照片询问接线步骤；随后明确指示“开始加进去吧”，要求在 `main.c` 加入上电非阻塞 TDC-GP22 SPI2 自检日志并编译新 HEX。
- 实物核对结果（用户实拍）：确认该模块为 `CJMCU-22`（4.000 MHz 主晶振 + 32.768 kHz 副晶振、无板载 LDO、仅支持 3.3 V 供电）；左侧蓝色 10P 排针自上而下为 `VCC, GND, FIN(空), DIS(EN_START), INT, SSN, SCK, SI, SO, RTN(RSTN)`；右侧黑色排针 `SP1/SP2` 旁可见两颗 `331`（330 Ω）与两颗棕色 `10 nF` 电容（对应官方 Fig. 6.1，SPI 自检阶段无需动烙铁，待后续接高速比较器时再拆/短接）。
- 改动文件：
  - `STM32/User/main.c`：引入 `tdc_gp22_port.h`，开机 `hmi_app_init()` 与模拟就绪日志之后非阻塞调用 `tdc_gp22_port_init(&g_tdc, NULL)` 并回读 `reg1_hi`（成功时同时读 `STAT`），在 USART1 打印 `TDC-GP22 SPI2 self-test PASS (...)` 或 `FAIL rc=... reg1_hi=...`，无论成败均正常进入 `while (1) { hmi_app_task(); }`。
  - `STM32/Output/CoaxCable_HMI_Link.hex`（及 Keil 构建产出）、`STM32/build.log`、`STM32/Tests/test_results.txt`、`SHA256SUMS.txt`、`PROGRESS.md`、`HANDOFF.md`、`CHAT_HISTORY.md` 及 Obsidian `代码编写.md`、`讨论记录.md`。未改动 `hmi_app.c`、`measure_demo.c`、`screen/` 或 `FPGA/`。
- 验证命令与真实结果：
  1. `STM32\Tests\run_tests.ps1`（GCC C99 `-Wall -Wextra -Werror`）：**199 项主机测试全部通过**（75 模型 + 46 HMI + 78 TDC-GP22）。
  2. `STM32\build.ps1`（Keil ARMCC V5.06 update 5 build 528）：**0 Error(s), 0 Warning(s)**，`Program Size: Code=27942 RO-data=1090 RW-data=76 ZI-data=3660`（首次将 `tdc_gp22.o`、`tdc_gp22_port.o`、`stm32h7xx_hal_spi.o` 链接进正式 HEX）。
  3. Intel HEX 校验：1823 行、29108 数据字节、起始 `0x08000000`、0 校验错误、EOF `:00000001FF` 正常；`git status --porcelain -- FPGA` 为空；已同步更新 `SHA256SUMS.txt` 中 `main.c`（`6ac9bfe9...`）与 `CoaxCable_HMI_Link.hex`（`511d61f4...`）。
- 未完成与下一步：**尚未在真实硬件上执行烧录与通电 SPI2 自检**。下一步由用户按 H743 `P1-1/2`（3.3V/GND）+ `P1-34..40`（PB12..PB15, PD11..PD13）接好 CJMCU-22 左侧 9 线，ST-Link 烧入新 `CoaxCable_HMI_Link.hex`，在 USART1（115200 8N1）复位观察自检日志并回传。
- Obsidian 同步情况：已同步更新 `代码编写.md` 与 `讨论记录.md`。

### 2026-12-14｜Google Antigravity｜实现 STM32 双管脚可调间隔脉冲与串口指令闭环测试 TDC-GP22

- 用户任务：先核查当前检出版本 `f014eb6`（`TDC模块测试版（未测试）`）的内容；随后要求“先测试 TDC 模块测量时间是否正常，用两个管脚按照一定间隔发送脉冲，通过串口指令发送间隔时间，STM32 接收到 TDC 发回的数据后通过串口发回来”（中途电脑关机暂停后于 12-14 继续完成）。
- 已读材料：完整读取根目录 6 份共享记忆（含 `CHAT_HISTORY.md` 全文 1085 行）、`README.md`、`STM32/AGENTS.md`、`STM32/README.md`、`STM32/VALIDATION.md`、`screen/README.md`、`SHA256SUMS.txt`、Obsidian `AGENTS.md`/`README.md`/`接口协议.md`/`代码编写.md`/`测试与校准.md`/`讨论记录.md`，以及 `STM32H743IIT6 CB V1.5_SCH.pdf` 原理图与 `STM32/User/*`、`usart.c`、`sys.c`。
- 改动文件：
  - 新增 `STM32/User/tdc_pulse_test.h`、`STM32/User/tdc_pulse_test.c`（纯 C 无 HAL 依赖：兼容 `\r\n`/`\n`/`\r`/无换行 35 ms 自动结帧的行提取器、`ns/ps/us` 与连测次数指令解析、240 MHz tick 量化、`DIV_CLKHS` `/2`↔`/4` 自动量程切换及 TDC 闭环执行与统计）。
  - 新增 `STM32/User/tdc_pulse_port.h`、`STM32/User/tdc_pulse_port.c`（H743 `TIM5` 240 MHz 单脉冲 PWM Mode 2 驱动：`P1-31 PH10 -> STA`、`P1-32 PH11 -> SP1`，无上电毛刺，飞行窗口期 SPI/UART 静默，`USART1` 256 字节中断接收队列、ORE 错误自恢复与纯 ASCII 诊断输出）。
  - 新增 `STM32/Tests/test_tdc_pulse_test.c`（91 项虚拟 GP22 + 脉冲闭环单测），并更新 `STM32/Tests/run_tests.ps1`。
  - 更新 `STM32/Drivers/SYSTEM/usart/usart.c`（1 行接收字节入队调用）、`STM32/User/main.c`（初始化与主循环轮询）、`STM32/Projects/MDK-ARM/STM32H743.uvprojx`（加入 `tdc_pulse_*.c` 与 `stm32h7xx_hal_tim*.c`）、编译产物 `STM32/Output/CoaxCable_HMI_Link.hex`、`STM32/build.log`、`STM32/Tests/test_results.txt`、`SHA256SUMS.txt`、根目录共享记忆与 Obsidian。未改动 `hmi_app.c`、`measure_demo.c`、`screen/` 或 `FPGA/`。
- 验证命令与真实结果：
  1. `STM32\Tests\run_tests.ps1`（GCC C99 `-Wall -Wextra -Werror`）：**290 项主机测试全部通过**（75 模型 + 46 HMI + 78 TDC-GP22 + 91 双脉冲与串口闭环）。
  2. `STM32\build.ps1`（Keil ARMCC V5.06 update 5 build 528）：**0 Error(s), 0 Warning(s)**，`Program Size: Code=35418 RO-data=2366 RW-data=84 ZI-data=7652`。
  3. Intel HEX 校验：2370 行、37868 数据字节、0 校验错误、EOF `:00000001FF` 正常；`SHA256SUMS.txt` 全部 11 项匹配，`git status --porcelain -- FPGA screen` 为空。
- 未完成与下一步：**尚未在真实硬件上烧录新 HEX 并发送串口指令实测**。下一步由用户将 H743 `P1-31(PH10)` 接 CJMCU-22 `STA`、`P1-32(PH11)` 接 `SP1`（保持 `P1-34..40` SPI2 及 `3.3V/GND` 连接），烧录 `STM32/Output/CoaxCable_HMI_Link.hex`，在 `USART1`（115200 8N1）依次发送 `100`、`250`、`500`、`1200`、`100 10` 等指令检查回传的 `tdc=... ns (... ps)` 线性度与抖动。
- Obsidian 同步情况：已同步更新 `代码编写.md`、`测试与校准.md` 与 `讨论记录.md`。

## 2026-12-14 Codex 开始正式屏幕与 STM32 实测改造，备份 E:\task\CoaxBackup_1214

### 2026-12-14 10:06｜Google Antigravity｜按用户选择开启 `COAX_TIM5_BENCH=1` 编译单板 TDC 双管脚串口测试 HEX

- 用户任务：阅读 `交互文档AI/2026-12-14_0953_串口屏制作与STM32对接教程.md` 后选择方案 `1`——先开启 `COAX_TIM5_BENCH=1` 编译单板 TDC 双管脚串口测时 HEX。
- 改动文件：`STM32/Projects/MDK-ARM/STM32H743.uvprojx`（`<Define>` 增加 `,COAX_TIM5_BENCH=1`）、`STM32/User/main.c`（`#if COAX_TIM5_BENCH` 分支补齐上电 `CoaxCable TIM5 BENCH` 横幅与 `TDC-GP22 SPI2 self-test PASS/FAIL` 打印）、`STM32/Output/CoaxCable_HMI_Link.hex`（及编译产物）、`STM32/build.log`、`STM32/Tests/test_results.txt`、`SHA256SUMS.txt`、共享记忆与 Obsidian。其余 24 项源码及 `screen/`、`FPGA/` 哈希完全未变。
- 验证结果：GCC C99 **250 项主机测试全部通过**（31 界面与采集 + 50 SPI4 + 78 GP22 + 91 双脉冲台架）；Keil ARMCC V5.06 全量编译 **0 Error(s), 0 Warning(s)**（`Code=32546 RO=2306 RW=88 ZI=7624`）；HEX 2187 行、34940 数据字节、0 校验错误且确认包含 `CoaxCable TIM5 BENCH` 与 `[TDC-TEST]`；`SHA256SUMS.txt` 27 项全匹配。
- 下一步：用户隔离 FPGA/前端后按 `P1-31->STA`、`P1-32->SP1` 烧录实测；台架验收通过后去掉 `,COAX_TIM5_BENCH=1` 重编即可无缝回到正式屏幕 + FPGA 实测模式。

### 2026-12-14 10:17～12:41｜Google Antigravity｜排查 `P1` 排针错位并完成单板 TDC 双管脚脉冲串口测时实物验收

- 用户反馈与排查过程：
  1. 用户首次烧录 `COAX_TIM5_BENCH=1` 固件后上传 `COM7` 截图，显示台架固件已启动但 `TDC-GP22 SPI2 init FAIL rc=-3 reg1_hi=0x00`，且串口助手 `发送模式` 误处于 `HEX模式`；
  2. 用户上传 3 张实物接线近照，逐针核对定位到 H743 背面 `P1` 左上角 6 根 SPI/控制杜邦线整体插高了 1 排（漏空 `B14|B13` 一整排、顶到 `G06|G03`）且外排两根黑线（`SO` 与 `INT`）上下互换；随后按用户要求输出纯管脚名一一对应 11 线总表；
  3. 用户重插排线并将 `发送模式` 改为 `文本模式` 后上传截图确认 `TDC-GP22 SPI2 self-test PASS (0x81/0xB5 OK, reg1_hi=0x01, stat=0x0000)`；
  4. 用户依次发送 `100`、`250`、`500`、`100 10` 并上传实测截图，全部一次通过。
- 实测证据（`COM7`，`115200 8N1`）：
  - `100`（`24 ticks = 100.00 ns`）：`tdc=98.98 ns (98984 ps)`，`diff=-1.02 ns (-1016 ps)`，`raw=0x000032AE stat=0x0009`
  - `250`（`60 ticks = 250.00 ns`）：`tdc=249.08 ns (249084 ps)`，`diff=-0.92 ns (-916 ps)`，`raw=0x00007F88 stat=0x0009`
  - `500`（`120 ticks = 500.00 ns`）：`tdc=499.28 ns (499283 ps)`，`diff=-0.72 ns (-717 ps)`，`raw=0x0000FFA2 stat=0x0009`
  - `100 10`（10 连发）：**`STAT (10/10 ok) | avg=99.05 ns (99051 ps) | diff_avg=-0.95 ns (-949 ps) | min=99014 ps | max=99075 ps | p2p=61 ps`**
- 结论与下一步：`CJMCU-22`（TDC-GP22）模块硬件、`SPI2` 驱动与皮秒级测时精度（峰峰抖动仅 `61 ps`，折合电缆长度抖动约 `0.6 cm`；固定零点偏置约 `-0.95 ns` 属 GP22 `START/STOP1` 通道固有路径差，由线性校准消除）已实物闭环验证完好。本轮未修改任何代码或交付物（`SHA256SUMS.txt` 27 项保持不变）。下一步可继续测更大间隔（如 `1200` 验证 `DIV_CLKHS=2` 量程自动切换），或按用户指示关闭 `COAX_TIM5_BENCH=1` 重编正式实测固件转入真屏 + FPGA + 模拟前端联调。
- Obsidian 同步情况：已同步更新 `测试与校准.md`（含实测数据与串口打印字段逐项说明）、`代码编写.md` 与 `讨论记录.md`；并按用户要求在 `与队友对接md/` 生成可直接发给 FPGA 队友的 Word 文档 `2026-12-14_1248_TDC-GP22单板串口测时调试逻辑与打印信息说明_给FPGA队友.docx`（11,454 字节）。

### 2026-12-14 14:25～14:32｜Google Antigravity｜实现 STM32 双管脚（`PH10/P1-31` & `PH11/P1-32`）接收串口指令后同步连续发送 400 ns 脉冲（D19）

- 用户任务：先询问确认上一版 `f5ea1c5` 的双管脚脉冲间隔与串口回传方式；确认后提出最新方案——后续计划改由 STM32 发脉冲、取消此处与 FPGA 的 SPI 通信，当前基于现有版本保持 `P1-31 (PH10)` 和 `P1-32 (PH11)` 两根管脚，参照 `FPGA单脉冲`（`5410160` / `7bc4cca`）逻辑实现收到电脑串口指令后两管脚同步一起向外连续发送 `400 ns` 脉冲，以便在示波器上观察波形受同轴电缆影响的样子。
- 已读材料：完整读取根目录 6 份共享记忆（含 `CHAT_HISTORY.md` 全文 1121 行）、`README.md`、`STM32/AGENTS.md`、`STM32/README.md`、`STM32/VALIDATION.md`、`screen/README.md`、`SHA256SUMS.txt`、Obsidian `AGENTS.md`/`README.md`/`代码编写.md`/`测试与校准.md`/`讨论记录.md`，并只读查阅 Git 历史 `5410160`（`FPGA单脉冲`）与 `7bc4cca`（`FPGA双管脚脉冲 SPI触发`）中的 `FPGA/rtl/pulse_gen.v`、`top.v` 以及 `STM32/User/*`、`sys.c`、`usart.c`。
- 改动文件：
  - 更新 `STM32/User/tdc_pulse_test.h`、`STM32/User/tdc_pulse_test.c`：纯 C 无 HAL 依赖的串口行帧提取（兼容 `\r\n`/`\n`/`\r` 与无换行 35 ms 自动结帧）、命令解析（`1/START/ON/RUN`、`0/STOP/OFF`、`SINGLE`、`FREQ`、`WIDTH`、`RESET`、`STAT`、`HELP`）、240 MHz 零相位差双通道寄存器规划（`CCR1 == CCR2 == 239904, ARR == 239999` → 精确 `400.00 ns / 96 ticks`、`1000.00 us / 1000 Hz`）与幂等启停状态机。
  - 更新 `STM32/User/tdc_pulse_port.h`、`STM32/User/tdc_pulse_port.c`：H743 `TIM5`（240 MHz PWM Mode 2）硬件双通道同步连续脉冲驱动（上电预置 `CNT=0 < CCR` 零毛刺低电平，停波时若临近或处于高电平脉冲内则自动启用 `TIM_CR1_OPM` 发完完整 `400 ns` 脉冲在下降沿停回 `0 V`；同时将 `P1-34..40` GP22 `EN_START` 静默置低）及 `USART1` 串口反馈。
  - 更新 `STM32/User/main.c`（`#if COAX_TIM5_BENCH` 分支切换为 `CoaxCable STM32 SYNC PULSE` 连续同步脉冲入口，不调用 `FPGA SPI4`）、`STM32/Tests/test_tdc_pulse_test.c`（121 项主机单测），重新构建更新 `STM32/Output/CoaxCable_HMI_Link.hex`、`STM32/build.log`、`STM32/Tests/test_results.txt`、`SHA256SUMS.txt`，并同步共享记忆与 Obsidian。未改动 `FPGA/`、`screen/`、`usart.c`、`cable_meter.*`、`hmi_app.*`。
- 验证命令与真实结果：
  1. `STM32\Tests\run_tests.ps1`（GCC C99 `-Wall -Wextra -Werror`）：**280 项主机测试全部通过**（31 界面与采集 + 50 SPI4 + 78 TDC-GP22 + 121 同步 400 ns 双脉冲与串口控制）。
  2. `STM32\build.ps1`（Keil ARMCC V5.06 update 5 build 528）：**0 Error(s), 0 Warning(s)**，`Program Size: Code=28154 RO-data=1850 RW-data=80 ZI-data=3880`。
  3. HEX 与哈希校验：`STM32/Output/CoaxCable_HMI_Link.hex` 共 1884 行、30084 数据字节（`0x08000000..0x08007583`），逐行校验和 0 错误、EOF `:00000001FF` 正常，确认内含 `CoaxCable STM32 SYNC PULSE` 且未链接 `FPGA SPI4`；`SHA256SUMS.txt` 27 项全部匹配，`git status --porcelain -- FPGA screen` 为空。
- 未完成与下一步：**2026-12-14 15:02 用户已烧录并在 Tektronix MDO32（`CH2 500 mV/div, 200 ns/div`）实测确认**：清晰观测到整脉宽 `2 大格 = 400 ns` 的激励脉冲，以及始端入射半幅台阶（宽约 `2.4～2.5 小格 ≈ 95～100 ns`，即信号在约 10 m 同轴电缆内的往返时间 $\Delta t = 2L/v_p$）与开路末端反射叠加跳升的第二台阶。下一步可将比较器（`TLV3501`）阈值设在第一级入射台阶与第二级反射高台之间，将 `P1-31 (PH10)` 接 TDC `STA`、比较器输出接 TDC `SP1`，并把 STM32 `TIM5` 双管脚同步脉冲直接整合进正式串口屏 + TDC-GP22 测长流程。
- Obsidian 同步情况：已同步更新 `代码编写.md`、`测试与校准.md` 与 `讨论记录.md`。

### 2026-12-14 15:10～15:16｜Google Antigravity｜实现串口触发双管脚同步单发 1 个 400 ns 脉冲并返回 TDC 时间间隔（D19 第二步）

- 用户任务：在示波器确认连续 `400 ns` 脉冲的同轴电缆反射台阶波形并确认单脉冲波形等价后，要求“电脑串口发给单片机指令，单片机接收到指令两个管脚都只发一个波，然后返回 TDC 的数据也就是时间间隔”。
- 改动文件：
  - 更新 `STM32/User/tdc_pulse_test.h`、`STM32/User/tdc_pulse_test.c`：纯 C 单次同步脉冲规划（`CCR1 == CCR2 == 24, ARR == 119` → `96 ticks = 400.00 ns` 零相位差单脉冲）、串口命令解析（`1` / `MEAS` / `START` / `SINGLE` 及可选连测次数 `1..64`、`SELF`、`EDGE RISE/FALL`、`RANGE 1000/2000`、`WIDTH`、`CONT ON/OFF`、`0`/`STOP`、`RESET`、`STAT`、`HELP`）与 TDC 闭环执行统计（自动恢复未初始化 GP22、发波前开 `EN_START` + `0x70 Init`、飞行窗口与反射尾段 SPI 静默、读完即关 `EN_START`）。
  - 更新 `STM32/User/tdc_pulse_port.h`、`STM32/User/tdc_pulse_port.c`：`TIM5`（240 MHz One-Pulse + PWM Mode 2）硬件单脉冲触发与 `USART1` `[TDC-1SHOT]` 结果/故障定位打印。
  - 更新 `STM32/User/main.c`（开机打印 `CoaxCable STM32 1-SHOT TDC` 横幅与 `TDC-GP22 SPI2 self-test PASS/FAIL`，不调用 `FPGA SPI4`）、`STM32/Tests/test_tdc_pulse_test.c`（103 项单测），重建更新 `STM32/Output/CoaxCable_HMI_Link.hex`、`STM32/build.log`、`STM32/Tests/test_results.txt`、`SHA256SUMS.txt`，并同步共享记忆与 Obsidian。未改动 `FPGA/`、`screen/`、`usart.c`、`cable_meter.*`、`hmi_app.*`。
- 验证命令与真实结果：
  1. `STM32\Tests\run_tests.ps1`（GCC C99 `-Wall -Wextra -Werror`）：**262 项主机测试全部通过**（31 界面采集 + 50 SPI4 + 78 GP22 + 103 单次同步 400 ns 脉冲 + TDC 闭环）。
  2. `STM32\build.ps1`（Keil ARMCC V5.06 update 5 build 528）：**0 Error(s), 0 Warning(s)**，`Program Size: Code=35450 RO-data=2606 RW-data=88 ZI-data=7184`。
  3. HEX 与哈希校验：`STM32/Output/CoaxCable_HMI_Link.hex` 共 2387 行、38144 数据字节（`0x08000000..0x080094FF`），校验和与 EOF 0 错误，确认包含 `CoaxCable STM32 1-SHOT TDC` 且未链接 `FPGA SPI4`；`SHA256SUMS.txt` 27 项全匹配，`git status --porcelain -- FPGA screen` 为空。
- 未完成与下一步：**2026-12-14 15:55 用户已在 10 m 电缆上烧录实测 `1 10`（默认 `EDGE RISE`）**：`10/10 ok`、`stat=0x0009`、`dt_avg = 407.67 ns (407669 ps)`、`p2p = 534 ps`。经物理核查：此前示波器已证实该 10 m 电缆真实往返台阶约 `100 ns`，而 `407.67 ns = 400.00 ns（激励脉宽）+ 7.67 ns（OPA690+TLV3501 前端固有延时）`，说明比较器 `TLV3501` 为**反相输出**——在 `~107 ns` 反射上升台阶处输出的是**下降沿**（被默认 `EDGE RISE` 跳过），在 `400.00 ns` 脉冲结束下降处才恢复高电平输出上升沿被 TDC 捕获（若直接按 `407.67 ns` 算 10 m 波速会得出违背物理规律的 `0.49×10⁸ m/s` 且对任意线长恒等于脉宽）。暂未将错误波速写入代码；已提示用户无需重刷固件，直接在当前串口依次发送 **`EDGE FALL`** 和 **`1 10`** 获取真实 `~105～110 ns` 电缆往返时间后再写入波速与长度换算。
- Obsidian 同步情况：已同步更新 `代码编写.md`、`测试与校准.md` 与 `讨论记录.md`。

### 2026-12-14 16:01～16:07｜Google Antigravity｜10 m 真电缆单脉冲 TDC 全链路实测通过（`103.761 ns`）+ 写入实测波速 `1.9275×10⁸ m/s` 与长度输出

- 用户实测进展：15:59 先试 `EDGE FALL` 报 `rc=-5 stat=0x0201`（证实 `CJMCU-22` `SP1` 电容耦合下正常使用默认上升沿 `RISE`）；16:01 调准比较器阈值后在 **10 m 真实同轴电缆**上发 `1 10` 一次全中：**`STAT (10/10 ok) | dt_avg=103.76 ns (103761 ps) | min=103683 ps | max=103836 ps | p2p=153 ps`**（全部 `stat=0x0009 hits=1`）。
- 改动文件：
  - 按 $v_p = 2L / \Delta t = 20\ \mathrm{m} / 103.761\ \mathrm{ns} = 192{,}750{,}648\ \mathrm{m/s}$ 将未校准（$t_0=0$）等效波速写入 `STM32/User/tdc_pulse_test.h`、`STM32/User/tdc_pulse_test.c`、`STM32/User/tdc_pulse_port.c` 与 `STM32/User/cable_meter.c`（串口每次测完直接输出 `len=xxxx.x cm (xx.xxx m, est)`，并新增 `SPEED <m/s>` 在线调速指令）。
  - 更新 `STM32/Tests/test_tdc_pulse_test.c`（119 项单测）与 `STM32/Tests/test_hmi_app.c`（31 项单测），重建更新 `STM32/Output/CoaxCable_HMI_Link.hex`、`STM32/build.log`、`STM32/Tests/test_results.txt`、`SHA256SUMS.txt`、共享记忆与 Obsidian。未改动 `FPGA/` 与 `screen/`。
- 验证命令与真实结果：
  1. `STM32\Tests\run_tests.ps1`（GCC C99 `-Wall -Wextra -Werror`）：**278 项主机测试全部通过**（31 界面采集 + 50 SPI4 + 78 GP22 + 119 单次同步 400 ns 脉冲 + 长度换算）。
  2. `STM32\build.ps1`（Keil ARMCC V5.06 update 5 build 528）：**0 Error(s), 0 Warning(s)**，`Program Size: Code=36234 RO-data=2626 RW-data=88 ZI-data=7712`。
  3. HEX 与哈希校验：`CoaxCable_HMI_Link.hex` 共 2438 行、38948 数据字节（`0x08000000..0x08009823`），校验和与 EOF 0 错误；`SHA256SUMS.txt` 27 项全部匹配，`git status --porcelain -- FPGA screen` 为空。
- 未完成与下一步：待用户烧录本版新 HEX 在串口确认直接显示 `len=1000.0 cm (10.000 m, est)`，并可用另一长度电缆测试单点估算偏差（后续做两点校准分离硬件固定延时 $t_0$ 后即可兼顾短电缆与长电缆 `≤1%` 精度），随后将 STM32 `TIM5` 单脉冲采样直接合入正式串口屏界面。
- Obsidian 同步情况：已同步更新 `代码编写.md`、`测试与校准.md` 与 `讨论记录.md`（2026-12-14 16:07）。

### 2026-12-14 16:17～16:19｜Google Antigravity｜将 TDC `SP1 (STOP1)` 上电默认触发极性设为下降沿（`NEG_STOP1=1`）

- 用户任务：要求将 TDC 设置为上电默认下降沿触发（适配反相比较器输出，上电即生效，免去每次复位手发 `EDGE FALL`）。
- 改动文件：`STM32/User/tdc_gp22_port.c`（`cfg == NULL` 板级初始化默认置 `board_cfg.neg_stop1 = 1U`，使单脉冲台架与正式 `cable_meter` 均默认 `STA` 上升沿 + `SP1` 下降沿）、`STM32/User/tdc_pulse_test.h/.c`（`TDC_SYNC_DEFAULT_NEG_STOP1 = 1U`，上电与 `RESET` 默认 `FALL`，仍支持 `EDGE RISE/FALL` 动态切换）、`STM32/User/tdc_pulse_port.c`、`STM32/Tests/test_tdc_pulse_test.c`（121 项单测），重建更新 `STM32/Output/CoaxCable_HMI_Link.hex`、`STM32/build.log`、`STM32/Tests/test_results.txt`、`SHA256SUMS.txt`、共享记忆与 Obsidian。
- 验证结果：GCC C99 **280 项主机测试全部通过**；Keil ARMCC V5.06 **`0 Error(s), 0 Warning(s)`**（`Code=36278 RO=2606 RW=88 ZI=7712`）；新 HEX（2439 行 / 38972 数据字节，SHA256 `39405ae3...`）校验 0 错误，`SHA256SUMS.txt` 27 项全匹配，`FPGA/` 与 `screen/` 零改动。
- Obsidian 同步情况：已同步更新 `代码编写.md`、`测试与校准.md` 与 `讨论记录.md`（2026-12-14 16:19）。

### 2026-12-14 16:33～16:37｜Google Antigravity｜对接串口屏「长度检测」执行 10 次单脉冲平均测长并保留电脑串口测量日志（D20）

- 用户任务：“现在改为跟串口屏对接，去掉电脑指令，但是对电脑返回测量串口信息，串口屏点击长度测量后完成这一版本里面的 1 10 对应的指令（测量十次求平均值），结果打印到串口屏上面”。
- 改动文件：
  - `STM32/User/tdc_pulse_port.h`、`STM32/User/tdc_pulse_port.c`：导出正式硬件单脉冲原语 `tdc_pulse_hw_init` / `tdc_pulse_hw_fire_one` / `tdc_pulse_hw_stop` / `tdc_pulse_hw_delay_us`（`TIM5` 240 MHz One-Pulse + PWM Mode 2，`P1-31` 与 `P1-32` 零相位差同步发出 `400.00 ns` 单脉冲后归零）。
  - `STM32/User/cable_meter.c`：移除 `FPGA SPI4` 调用，改为响应串口屏「长度检测」非阻塞执行 10 次同步 `400.00 ns` 单脉冲测时（间隔 `1 ms`，默认 `SP1` 下降沿 `NEG_STOP1=1`，至少 5 次有效时求算术平均值，按 `SPEED_M_S = 192750648UL` 换算 `length_mm`），更新 `meter` 供 `hmi_app.c` 刷新屏幕 `tLen`/`tTime`/`tCount`/`tState`/`tMsg`，并在完成时通过 `USART1` 向电脑完整打印 `#1/10..#10/10` 逐发结果与 `[MEAS] STAT` 汇总。
  - `STM32/User/main.c`、`STM32/Projects/MDK-ARM/STM32H743.uvprojx`：移除 `,COAX_TIM5_BENCH=1`（关闭 `USART1` 电脑指令接收，启动正式 `CoaxCable REAL` 串口屏主循环）。
  - `STM32/Tests/test_hmi_app.c`（29 项屏幕+10 发均值采集单测），重建更新 `STM32/Output/CoaxCable_HMI_Link.hex`、`STM32/build.log`、`STM32/Tests/test_results.txt`、`SHA256SUMS.txt`、`STM32/README.md`、`STM32/VALIDATION.md`、共享记忆与 Obsidian。未改动 `FPGA/` 与 `screen/*.HMI/.tft`。
- 验证命令与真实结果：
  1. `STM32\Tests\run_tests.ps1`（GCC C99 `-Wall -Wextra -Werror`）：**278 项主机测试全部通过**（29 屏幕与 10 发均值采集 + 50 SPI4 协议库 + 78 GP22 + 121 同步单脉冲与长度换算）。
  2. `STM32\build.ps1`（Keil ARMCC V5.06 update 5 build 528）：**0 Error(s), 0 Warning(s)**，`Program Size: Code=32562 RO-data=2266 RW-data=128 ZI-data=8048`。
  3. 整包发布校验：9 个屏幕文本控件、`1024x600` `screen/CoaxCable.tft`（`6,828,680` 字节）、HEX（2188 行 / 34956 数据字节，SHA256 `b54d5eb9...`，含 `CoaxCable REAL` 且无 `SIMULATION`/`TDC-TEST`/`FPGA SPI4`）及 `SHA256SUMS.txt` 27 项全部通过，`git status --porcelain -- FPGA screen` 为空。
- 未完成与下一步：2026-12-14 17:08 用户上板点击串口屏「长度检测」，证实串口屏触摸接收正常，但每次点击均被 `begin()` 重复调用的 `tdc_gp22_port_init()` 内 `0x81/0xB5` 自检拦截（`[MEAS] TDC-GP22 SPI2 init failed rc=-3`、`state=4`），未发出脉冲。转入下一节按用户要求删除不必要的自检拦截与屏幕串口误报错。
- Obsidian 同步情况：已同步更新 `代码编写.md`、`测试与校准.md` 与 `讨论记录.md`（2026-12-14 16:37）。

### 2026-12-14 17:10～17:14｜Google Antigravity｜移除点击测长重复自检拦截（`rc=-3`）与屏幕串口噪声误报错

- 用户反馈与任务：17:08 用户上板点击串口屏「长度检测」，证实**串口屏 `USART2` 触摸触发链路工作正常**，但每次点击在 `begin()` 重复调用 `tdc_gp22_port_init()` 时被 `0x81/0xB5` 自检拦截（`[MEAS] TDC-GP22 SPI2 init failed rc=-3` / `FAIL state=4`），要求“把一些不必要的报错删掉”。
- 改动文件：
  - `STM32/User/tdc_gp22_port.h`、`STM32/User/tdc_gp22_port.c`：`port_hw_init()` 增加单次初始化保护（避免重复重配 `GPIOB` 导致 `SCK` 浮空毛刺），新增无 `0x55/0xAA` 自检阻塞的 `tdc_gp22_port_configure()` 直接写入 `REG0..6`（`SP1` 默认下降沿）。
  - `STM32/User/cable_meter.c`：上电配置一次 `TDC-GP22`；点击「长度检测」时不再重复硬复位晶振或跑 `self_test` 拦截（仅直接刷新 `REG0` 后发出全部 10 次 `400.00 ns` 同步单脉冲，与 `1 10` 完全一致），将 `MIN_VALID_SHOTS` 设为 `1U`（`≥1/10` 有效即算均值显示），去掉逐发 `FAIL` 刷屏（`0/10` 时仅输出 1 行含 `reg1=0x..` 的简洁提示）。
  - `STM32/User/hmi_app.c`：`USART2` 错误恢复静默重装接收，不再调用 `meter_abort()` 中断测量或刷出 `串口异常`；屏幕指令发送超时放宽至 `50 ms`。
  - `STM32/Tests/test_hmi_app.c`（27 项单测），重建更新 `STM32/Output/CoaxCable_HMI_Link.hex`、`STM32/build.log`、`STM32/Tests/test_results.txt`、`SHA256SUMS.txt`、`STM32/VALIDATION.md`、共享记忆与 Obsidian。未改动 `FPGA/` 与 `screen/`。
- 验证命令与真实结果：
  1. `STM32\Tests\run_tests.ps1`（GCC C99 `-Wall -Wextra -Werror`）：**276 项主机测试全部通过**（27 屏幕与 10 发均值采集 + 50 SPI4 + 78 GP22 + 121 同步单脉冲与长度换算）。
  2. `STM32\build.ps1`（Keil ARMCC V5.06 update 5 build 528）：**0 Error(s), 0 Warning(s)**，`Program Size: Code=31754 RO-data=1986 RW-data=128 ZI-data=8048`。
  3. 整包校验：HEX（2120 行 / 33868 数据字节，SHA256 `f07a1eb7...`）、9 个屏幕控件、`1024x600` TFT、`SHA256SUMS.txt` 27 项全部通过，`git status --porcelain -- FPGA screen` 为空。
- 未完成与下一步：待用户烧录新 `CoaxCable_HMI_Link.hex`（并检查 `CJMCU-22` 排线稳固）再次点击串口屏「长度检测」核对屏幕长度读数与电脑串口输出。
- Obsidian 同步情况：已同步更新 `代码编写.md`、`测试与校准.md` 与 `讨论记录.md`（2026-12-14 17:14）。

### 2026-12-14 17:26～17:29｜Google Antigravity｜恢复电脑串口（`USART1`）发指令功能并与串口屏（`USART2`）双端同时可用

- 用户任务：“把电脑串口发指令的功能加回去”。
- 改动文件：
  - `STM32/Drivers/SYSTEM/usart/usart.c`：取消 `#if COAX_TIM5_BENCH` 门控，常态使能 `USART1` 命令字节入队。
  - `STM32/User/main.c`：同时初始化并轮询 `hmi_app_task()` 与 `tdc_pulse_port_task()`，共享 `meter_get_tdc()`。
  - `STM32/User/cable_meter.h/.c`、`STM32/User/hmi_app.h/.c`、`STM32/User/tdc_pulse_port.c`：统一共享 `TdcGp22` 实例、`TIM5` 单次初始化与波速参数；电脑端发送 `1` / `1 10` 完成测量后调用 `meter_set_external_result()` + `hmi_app_mark_dirty()` 同步刷新串口屏读数；电脑端发送 `SPEED` / `RESET` / `EDGE` / `WIDTH` / `RANGE` 对串口屏按键测量同步生效；`SELF` 自检若失败亦自动恢复 `tdc_gp22_port_configure()` 不阻塞后续测量；屏幕 10 连发期间暂缓弹出电脑指令防重入。
  - `STM32/Tests/test_hmi_app.c`（31 项单测），重建更新 `STM32/Output/CoaxCable_HMI_Link.hex`、`STM32/build.log`、`STM32/Tests/test_results.txt`、`SHA256SUMS.txt`、`STM32/README.md`、`STM32/VALIDATION.md`、共享记忆与 Obsidian。未改动 `FPGA/` 与 `screen/`。
- 验证命令与真实结果：
  1. `STM32\Tests\run_tests.ps1`（GCC C99 `-Wall -Wextra -Werror`）：**280 项主机测试全部通过**（31 屏幕与双控联动 + 50 SPI4 + 78 GP22 + 121 同步单脉冲与长度换算）。
  2. `STM32\build.ps1`（Keil ARMCC V5.06 update 5 build 528）：**0 Error(s), 0 Warning(s)**，`Program Size: Code=40702 RO-data=3518 RW-data=148 ZI-data=8052`。
  3. 整包校验：HEX（2776 行 / 44368 数据字节，SHA256 `36de7dbb...`，同时包含 9 个屏幕控件与 `[TDC-1SHOT]` 电脑 CLI，且无 `SIMULATION`/`TDC-TEST`/`FPGA SPI4`）、`1024x600` TFT、`SHA256SUMS.txt` 27 项全部通过，`git status --porcelain -- FPGA screen` 为空。
- 未完成与下一步：待用户烧录新 `CoaxCable_HMI_Link.hex`，可同时使用电脑串口指令（如 `SELF`、`1 10`、`CONT ON`）与串口屏「长度检测」按钮进行联调测试。
- Obsidian 同步情况：已同步更新 `代码编写.md`、`测试与校准.md` 与 `讨论记录.md`（2026-12-14 17:29）。

### 2026-12-16 16:25～16:45｜Google Antigravity｜纯 STM32 10 m 开路校准 + K1/K2 继电器 + ADC1/ADC2 + LM393 方波测频驱动开发

- 用户任务：在已删除 FPGA 分支并合并至 `master` 的基础上，开发默认 10 m 开路校准部分，保留并更新 STM32 与电脑的长度/校准串口通信与指令，配置好 `ADC1/ADC2`（`Rs=20 Ω`）、`LM393` 方波测频管脚和 `K1/K2` 继电器控制（`K1 NC=TDC, NO=K2`；`K2 NC=电容, NO=Rs`）。
- 原理图核对（`STM32H743IIT6 CB V1.5_SCH.pdf` & `DS12110`）：
  - 发现并记录关键硬件前提：`P1-5 (VREF)` 板内未连 3.3 V，需短接 `P1-3 (3.3V) ↔ P1-5 (VREF)`；
  - 锁定 5 个 100% PCB 独占引脚：`PA5(P1-18, ADC1_INP19)`、`PA7(P1-20, ADC2_INP7)`、`PA15(P2-43, AF1 TIM2_ETR)`、`PD4(P2-37, K1)`、`PD5(P2-36, K2)`。
- 改动文件：
  - 新增 `STM32/User/coax_hw.h/.c`、`STM32/User/cable_cal.h/.c`、`STM32/Tests/test_cable_cal.c`；
  - 更新 `STM32/User/cable_meter.h/.c`、`hmi_text.h`、`hmi_app.c`、`tdc_pulse_test.h/.c`、`tdc_pulse_port.c`、`main.c`、`STM32/Projects/MDK-ARM/STM32H743.uvprojx`（加入新源码及 `stm32h7xx_hal_adc.c`/`adc_ex.c`）、`STM32/Tests/test_hmi_app.c`、`test_tdc_pulse_test.c`、`run_tests.ps1`、`STM32/Tests/test_results.txt`、`SHA256SUMS.txt` 及共享记忆文档。未改动 `screen/`。
- 验证命令与真实结果：
  1. `STM32\Tests\run_tests.ps1`（GCC C99 `-Wall -Wextra -Werror`）：**393 项主机测试全部通过**（`40` 屏幕与 10 m 校准 + `50` 历史 SPI4 + `68` `cable_cal` + `78` GP22 + `157` 同步脉冲/校准/硬件 CLI）。
  2. `STM32\build.ps1 -Keil D:\keil2\UV4\UV4.exe`（Keil ARMCC V5.06 update 5 build 528）：**`0 Error(s), 0 Warning(s)`**，`Code=60748 RO-data=5540 RW-data=152 ZI-data=8512`。
  3. `python screen/tools/check_release.py`：9 控件 / 3 字库 / `1024x600` TFT / HEX `66440` 数据字节（SHA256 `39b52ec4...`）/ `SHA256SUMS.txt` 31 项全部通过。
- 未完成与下一步：尚未上板烧录与实物实测；待用户先短接 `P1-3 ↔ P1-5`，接入 `K1/K2`、`ADC1/ADC2`、`LM393` 后，用串口依次验证 `RELAY`、`ADC`、`FREQ`、`CALZERO`、`CAL`（10 m）与 `CALP1/CALP2`（两点标定 $t_0$），随后即可接入「负载检测」完整自动判别与 `BL24C16F` EEPROM 掉电保存。
- Obsidian 同步情况：**待同步**（本机 `E:\ObsidianNote\StudyVault\...` 路径不存在，无法直接写入，待回到挂载笔记库的电脑后同步）。

### 2026-12-16 20:32～20:54｜Google Antigravity｜定位并修复连发中途 `#7/10 FAIL rc=-4` 且需手发 `SELF` 才能恢复的问题

- 用户反馈：连测时经常出现 `[TDC-1SHOT] #7/10 FAIL rc=-4 | INTN timeout`，之后无法继续测，必须发送 `SELF`（显示 `PASS OK`）后才能恢复测量。
- 根因定位（结合代码逻辑与 `DB_GP22_en V0.9` 数据手册）：
  1. **为何卡死到发 `SELF` 才好**：`CJMCU-22` 的 `RTN(RSTN)` 排针在 `P1-39`（无上拉/滤波电容），紧邻 `P1-37(SPI2_MOSI)` 与 `P1-35(SPI2_SCK)`（此前设为 `GPIO_SPEED_FREQ_HIGH` 陡边沿），且 `CJMCU-22` 无板载大容量储能电容；连发脉冲/SPI 翻转时的串扰或瞬态跌落一旦触发 GP22 内部复位，GP22 易失寄存器会回到上电默认值（`MESSB2=1` 且 **`REG2=0x00000000` 即 `EN_INT=0` 关闭全部中断**，`REG1_HI` 退回 `0x55/0x00`）。但 STM32 内存中 `dev->initialized` 仍为 `1`，后续测量只发 `0x70 INIT` 不重写 `REG0..6`，导致 `INTN` 永远不再拉低（持续 `rc=-4`），直到手动发 `SELF` 执行 `RSTN + 0x50 POR + 重写 REG0..6` 才恢复。
  2. **门控顺序隐患**：此前单次测量先拉高 `EN_START(DIS)` 再走 `SPI2` 发送 `0x70 INIT`，SPI 通信期间 `STA` 已处于开放状态易受排线串扰抢跑。
- 修复措施（`tdc_gp22_port.c`、`tdc_pulse_test.c`、`tdc_pulse_port.c`、`cable_meter.c`）：
  1. 将 `1.875 MHz` `SPI2` 与 `RSTN/EN_START` GPIO 速度降为 `GPIO_SPEED_FREQ_LOW` 抑制陡沿串扰，初始化时在 `SSN=HIGH` 下空发 1 字节锁定 `SCK=LOW`，并在 `tdc_gp22_port_configure()` 内增加 `0xB5` 回读校验与最多 3 次重试；
  2. 修正单发时序：保持 **`EN_START=0`** 完成 `0x70 INIT`（及残留 `INTN=0` 清除）并静默 `10 us` 后，再拉高 `EN_START=1` 静默 `5 us` 触发 `TIM5` 单脉冲；
  3. **自动掉配置检测与自愈重发**：每发前 `12 us` 读 `0xB5` 核对 `REG1_HI == 0x01`，若丢失或单发仍遇 `rc=-4`，自动在底层执行与 `SELF` 等效的 `RSTN + 0x50 POR + 重写 REG0..6`（保留当前边沿与量程）并当场重发该次脉冲，不再需要人工发 `SELF`；若重发仍超时则在日志中一并打印 `reg1=0x.. stat=0x....` 区分真断线。
- 验证：GCC **394 项单测通过**（新增 `#7/10` 寄存器丢失自动恢复 `10/10 ok` 用例），Keil **`0 Error(s), 0 Warning(s)`**（`Code=61296`，HEX SHA256 `19f926de...`），`check_release.py` 31 项校验通过。
- **21:09～21:13 按用户要求将默认同步脉冲脉宽缩短为 `100.00 ns`**：修改 `TDC_SYNC_DEFAULT_WIDTH_PS = 100000UL`（`24 ticks @ 240 MHz`，`ARR=47`），同时保留 `WIDTH <ns>` 动态修改能力并提醒 `100 ns` 对 `≥10 m`（往返 `≥103.76 ns`）电缆台阶叠加的物理边界。GCC **394 项单测通过**，Keil **`0 Error(s), 0 Warning(s)`**（`Code=61312`，新 HEX SHA256 `439592b7...`），`check_release.py` 31 项校验通过。Obsidian 仍为**待同步**。

### 2026-12-16 21:20～21:45｜Google Antigravity｜实现终端负载自动识别（开路 / 电阻 / 电容）与 R/C 参数测量及双端指令交互（D22）

- 用户任务：开发电容/电阻/开路终端负载自动识别与参数测量模块，与用户核对并确认“前置检查长度是否已测保险 + 实测空载 $f_{\text{open}}$ 与校准 $c_0 \times L$ 双重基线扣减空载电容”方案，同时补齐串口屏「负载检测」渲染与电脑串口 `LOAD` 系列指令。
- 改动文件：
  - `STM32/User/cable_cal.h/.c`：新增 `CableLoadType`、`CableLoadInput`、`CableLoadResult` 与 `cable_cal_classify_load()`（`<150 Ω` 直流分压快判电阻；直流开路下优先用当次实测 `open_freq_deci_hz` 差分扣减 $C_0$、缺失时回退 $c_0 \times L$，按 `45.0 pF` 阈值区分电容与开路）。
  - `STM32/User/cable_meter.h/.c`：新增 `M_LOAD_BUSY`/`M_LOAD_DONE`/`M_LOAD_ERR_ADC`/`M_LOAD_ERR_FREQ` 状态、开路 `open_freq_deci_hz` 保存、`meter_probe_open_cap_external()` 与 `meter_run_load_detect()`（模式 `0` 前置测长保险、模式 `1` `LOAD BARE` $L=0$、模式 `2` `LOAD <len>`），测量完毕必退回 `COAX_PATH_TDC` 并保留 `tLen`/`tTime`/`tCap`。
  - `STM32/User/hmi_text.h`、`STM32/User/hmi_app.c`：补齐负载四状态 GB2312 文案与 `TYPE_OPEN`/`TYPE_RES`/`TYPE_CAP`/`UNIT_OHM`（`\xa6\xb8`），在 `render()` 输出 `tType`、`tLoad`（电阻 `0.1 Ω`、电容 `0.1 pF`、开路 `--`）与 `tMsg`，并为失败态清除 `busy_since` 避免阻塞紧随其后的电脑串口刷新。
  - `STM32/User/tdc_pulse_test.h/.c`、`STM32/User/tdc_pulse_port.c`：新增 `TDC_CMD_LOAD`（支持 `LOAD`/`LD`/`DETECT`、`LOAD BARE`/`LOAD 0`、`LOAD <len>`），电脑端 `1` / `1 10` 测长成功后同步调用 `meter_probe_open_cap_external()` 获取 $f_{\text{open}}$ 与 $C_0$，修正 `CAL` 单点校准 `open_freq_deci_hz` 写入顺序。
  - `STM32/Tests/test_cable_cal.c`、`test_hmi_app.c`、`test_tdc_pulse_test.c`、`test_results.txt`、`SHA256SUMS.txt` 及共享记忆文档。`screen/` 零改动。
- 验证命令与真实结果：
  1. `STM32\Tests\run_tests.ps1`（GCC C99 `-Wall -Wextra -Werror`）：**462 项主机测试全部通过**（`62` 屏幕与负载 + `50` 历史 SPI4 + `95` `cable_cal` + `78` GP22 + `177` 同步脉冲/负载/校准 CLI）。
  2. `D:\keil2\UV4\UV4.exe -b`（Keil ARMCC V5.06 update 5 build 528）：**`0 Error(s), 0 Warning(s)`**，`Code=64100 RO-data=6548 RW-data=152 ZI-data=8544`。
  3. `python screen/tools/check_release.py`：9 控件 / 3 字库 / `1024x600` TFT / HEX `70800` 数据字节（SHA256 `1e642219edb6622504c06165cec78b8f0f37caafbda1e2093bd9a7c7d697b5f4`）/ 31 项 `SHA256SUMS.txt` 全通过。
- 未完成与下一步：待用户完成硬件接线（特别是 `P1-3 ↔ P1-5` VREF 跳线、继电器 `PD4/PD5`、`Rs=20 Ω` 分压 `PA5/PA7`、`LM393 -> PA15`）并烧录新 HEX，按“① `CALZERO` → ② 接 10 m 开路电缆发 `CAL`（或点「校准」）→ ③ 接被测开路电缆点「长度检测」/ 发 `1 10` → ④ 末端接 10～30 Ω 电阻或 100～300 pF 电容点「负载检测」/ 发 `LOAD`”实测验收精度与单次耗时（≤5 s）；若需断电保存校准系数，下一步可接入板载 `BL24C16F` I2C EEPROM。
- Obsidian 同步情况：**待同步**（本机 `E:\ObsidianNote\StudyVault\...` 未挂载）。

### 2026-12-17｜OpenAI Codex｜开发前熟悉工程

- 用户要求先浏览当前工程，为后续开发做准备。接手时本机工作区为 `C:\Users\yuuu\Desktop\task\10.B_Coax`，`master` 指向 `627736b`，`git status --short` 为空。规范中的 `E:\task\10.B_Coax` 在本机不存在。
- 本轮只核对共享记忆、代码、日志和交付物，写入范围限根目录交接记录、进度与对话归档。
- 已读根规范和五份共享记忆（含接手时全部 1181 行对话归档）、根及子目录说明。对照 Keil 工程、应用层、串口收发、测试脚本与日志，核实 D21、D22 在当前源码中生效。根目录及 screen 的 README 仍含模拟或 FPGA 方案，STM32 的 README 和 VALIDATION 仍描述 400 ns 旧版。本机 Keil 路径为 `D:\keil2\UV4\UV4.exe`，后续构建可用 `STM32\build.ps1 -Keil D:\keil2\UV4\UV4.exe`。
- 屏幕经 `meter_poll()` 分次测长，电脑经 `tdc_sync_run_batch()` 成批测长，共享 GP22、校准参数和读数。普通负载检测检查时间与长度是否非零，开路校准成功也会写入参考，换线后须重新开路测长。
- 静态检查待复测：已有有效开路电容时，若 `CALP2` 测时成功、测频或容值换算失败，`tdc_pulse_port.c:730–740` 未清旧容值，`cable_meter.c:396–417` 的成功分支保留 `cap_valid`，`hmi_app.c:102` 可能继续显示旧电容。未改代码，未做运行复现。
- 本次 `screen/tools/check_release.py` 通过，31 项 SHA256 全部匹配。462 项主机检查和 Keil 零错误、零警告来自 12 月 16 日的日志。本轮未重建、未重跑 C 测试、未烧录。后续按用户指定任务继续，100 ns 版整机仍待实测。指定 Obsidian 目录本机不存在，待同步。

### 2026-12-17｜OpenAI Codex｜核对两路 ADC 的接地方式

- 用户询问 ADC 旁边的 GND 是否需要与测量线路共地。本轮核对 CB V1.5 原理图和现行分压采样配置，仅追加交接、进度和对话记录。
- 原理图第 1 页 GPIO 区显示 P1-17 与 P1-19 直接相连，均为 GND。MCU 区的 VSSA（37 脚）同接 GND。`coax_hw.c` 使用 `ADC_SINGLE_ENDED`，PA5、PA7 采集 20 Ω 分压电阻两端相对同一地的电压。
- 测阻电路的 0 V 与 STM32 需要共地。若没有现成公共地，断电后可用一根短线将该 0 V 接到 P1-17 或 P1-19。已可靠共地可省去额外连接。PA7 所接分压点不能直接接地。仅核对资料，未检查实物接线、未改代码。指定 Obsidian 目录不可用，待同步。

### 2026-12-17｜OpenAI Codex｜核对当前测容流程

- 用户询问现有电容检测逻辑。本轮对照测量、校准、显示和主机测试用例，仅追加共享记录。
- 现行 `probe_open_cap()` 在开路测长成功后采集 LM393 的频率和电缆电容。普通 `LOAD` 检查参考并先读双 ADC，符合低阻条件时跳过测频，其他情况下切到 K1 吸合、K2 释放，经 PA15、TIM2 和 TIM3 默认测频 50 ms。ADC 失败会中断负载检测。
- `cable_cal_classify_load()` 优先用同一根线带载与开路的频率计算净增量，缺少开路频率才用总电容减去单位电容乘长度。有效增量四舍五入至 0.1 pF 后至少 45.0 pF 判电容，否则判开路。带载测频无效时报错。`FREQ` 仅按当前通路相对空口换算。
- 对照 `test_cable_cal.c` 中的示例频率复算，364100 Hz 到 345627.1 Hz 对应增量约 220.4 pF。仅为测试数据算例，未上板或重跑测试。未改源码，指定 Obsidian 目录不可用，待同步。

### 2026-12-17｜OpenAI Codex｜放慢负载检测继电器切换

- 用户反馈电容读数跳动大、继电器切换快。计划调整 STM32 采样前等待、增加主机检查，更新固件 HEX、校验清单及验证和交接记录。接手时仅有前几次交接的三份文档变动。
- 已改 `STM32/User/coax_hw.h`、`cable_meter.c` 和 `STM32/Tests/test_hmi_app.c`，见 D23。旧代码未通过新增的 150 ms 断言，更新后 `STM32/Tests/run_tests.ps1` 五组共 490 项通过。主机检查验证等待参数和采样通路，无法证明实物已稳定。
- 构建过程：独立目录全量构建通过。正式目录前两次重建出现 C4051E、L6449E 目标文件写入失败和 L6002U 链接缺文件。将本轮失败生成的 .o 暂存到临时目录后，重新运行 `STM32/build.ps1 -Keil D:\keil2\UV4\UV4.exe` 全量编译通过，零错误、零警告。两处 HEX 完全一致。Keil 窗口布局文件也出现差异，未手动改写或回退。
- 已更新构建和测试产物、验证记录与清单。`screen/tools/check_release.py` 通过，31 项文件哈希匹配。未修改 HMI/TFT、测量算法或脉宽，未烧录。实物复测方法见 [验证记录](VALIDATION.md)。指定 Obsidian 路径不可用，待同步。

### 2026-12-17 14:45～14:49｜Google Antigravity｜`LOAD` 指令前置打印 ADC 采样数据与 LM393 测频明细

- 用户要求：“现在在电脑串口上面加上我发 LOAD 之后要先显示 ADC 采集到的数据，以及 LM393 测得的频率”。
- 接手核查：先检查 `git status` 与 `git diff`，确认并完整保留了 OpenAI Codex 的 D23 改动（`COAX_LOAD_RES_SETTLE_MS=80U`、`COAX_CAP_SETTLE_MS=150U` 及 `test_hmi_app.c` 490 项测试断言）。同时补记前序与用户的实测问答（`7.8 m` 校准 `33.40 ns` 超光速保护解释、接入 `PD4/PD5` 继电器控制脚后 `10 m` 单点校准 `vp=160,485,308 m/s` + `C0=775.9 pF` 实测跑通、提醒 `WIDTH 40` 对长线台阶叠加的边界）。
- 改动文件：
  - `STM32/User/cable_meter.c`：在 `meter_run_load_detect()` 中，采样完双路 ADC 后立即输出 `[LOAD-ADC] N=16 | ADC1(PA5 U1)=... (... mV) | ADC2(PA7 U2)=... (... mV) | ...`；测完 `LM393` 方波后（或电阻快判分支跳过时）立即输出 `[LOAD-FREQ] LM393(PA15) f_load=... Hz (... pulses / ... us) | f_open=... | f_empty=...`（或无信号/低阻跳过说明），最后再输出 `[LOAD] OK/FAIL` 判定行。
  - 更新编译产物 `STM32/Output/CoaxCable_HMI_Link.hex`、`STM32/build.log`、`SHA256SUMS.txt`、`STM32/Tests/test_results.txt`、`STM32/VALIDATION.md` 及共享记忆文档。未修改 `screen/`。
- 验证结果：
  1. `STM32\Tests\run_tests.ps1`（GCC C99 `-Wall -Wextra -Werror`）：**490/490 项主机测试全部通过**；
  2. `D:\keil2\UV4\UV4.exe -b`（Keil ARMCC V5.06 update 5）：**`0 Error(s), 0 Warning(s)`**，`Code=64700 RO-data=7224 RW-data=152 ZI-data=8544`；
  3. `python screen/tools/check_release.py`：PASS（9 控件 / 3 字库 / `1024x600` TFT / HEX `72076` 数据字节，SHA256 `cce0770aa611042637a85db38e3129d17da03eba98d438ffc0292112bc237d7a` / 31 项 SHA256 全匹配）。
- 未验证与下一步：待用户烧录新 HEX 后发送 `LOAD` 观察三段式实时数据（`[LOAD-ADC]` → `[LOAD-FREQ]` → `[LOAD]`）。本机未挂载 Obsidian 目录，登记为**待同步**。

### 2026-12-17 14:52～15:20｜Google Antigravity｜定位 `VREF(P1-5)` 悬空致双路 ADC 满偏 `65535` + 新增 `CAP` 一键切小电容模块测频串口功能

- 实测诊断（14:52～15:05）：用户烧录后发 `LOAD` 反馈接了电阻仍显示 `ADC1(PA5 U1)=65535 (3300 mV) | ADC2(PA7 U2)=65535 (3300 mV)` 且 `f_load` 由开路 `383.1 kHz` 升至 `432～452 kHz`。定位出：末端电阻实际已导通（旁路了电缆电容使频率升高），而双路 ADC 同时满偏 `65535` 是因为核心板 `P1-5 (丝印 VREF)` 出厂默认悬空未接到 `P1-3 (3.3V)`；已详细说明 `P1-3(3.3V) ↔ P1-5(VREF)` 短接位置与 `Rs` 供电开尔文接法。
- 用户新任务（15:15）：“现在加一个串口功能，把继电器打到小电容模块的一路我看看频率测得对不对”。
- 改动文件：`STM32/User/tdc_pulse_test.h/.c`、`STM32/User/tdc_pulse_port.c`、`STM32/Tests/test_tdc_pulse_test.c`、`STM32/Tests/test_results.txt`、`STM32/Output/CoaxCable_HMI_Link.hex`、`SHA256SUMS.txt`、`STM32/VALIDATION.md` 及共享记忆文档。新增 `CAP`（支持 `CAP 10` 连测、`CAP 40ms`、`CAP OFF`/`CAP 0` 归位）一键把继电器切至并保持在 `LM393` 电容模块通路测频（输出 `kHz` + `Hz`、脉冲数及 `Cx`）。
- 验证结果：GCC C99 **500/500 项主机测试全部通过**；Keil ARMCC V5.06 **`0 Error(s), 0 Warning(s)`**（`Code=66184`）；`check_release.py` PASS（HEX `73896` 数据字节，SHA256 `4ca680e75174e57844bad4deb16525b0b6142e15ce6f56ebef588be0192978d0`，31 项 SHA256 全匹配）。Obsidian **待同步**。
- **15:26～15:29 按用户要求将默认脉冲宽度设为 `400.00 ns`**：更新 `STM32/User/tdc_pulse_test.h`（`TDC_SYNC_DEFAULT_WIDTH_PS = 400000UL`，`96 ticks @ 240 MHz`）、`tdc_pulse_port.c`、`main.c` 及 `STM32/Tests/test_tdc_pulse_test.c`。GCC C99 **502/502 项主机测试全部通过**，Keil ARMCC V5.06 **`0 Error(s), 0 Warning(s)`**（`Code=66188 RO=7560 RW=152 ZI=8544`，最新 HEX `73900` 数据字节，SHA256 `bb9d7d85835337f4dbed8190f8740397d28ce8242822ec716ffe6e8b6917118a`），`check_release.py` 31 项校验通过。Obsidian **待同步**。

### 2026-12-17 15:43～16:18｜Google Antigravity｜修复 `LOAD` 继电器快切及 `+3.3 V` 预充电冲击导致 `LM393` 频率由 `360 多 kHz` 飘成 `430 kHz`（D24）

- 用户反馈：接电容时示波器看频率是 `360 多 kHz`（且同一日志中 `1 10` 经过同一对继电器测出的开路 `f_open = 383980.0 Hz` / `798.0 pF` 完全正常），但 `LOAD` 测出 `f_load = 430842.8 Hz`（`dC = -371.5 pF`），认为由继电器切换太快导致。
- 根因确认：用户判断完全准确——`1 10` 是从 `0 V` 的 `TDC (0,0)` 直接切 `CAP (1,0)`（`K2` 不动作、无直流充电），而旧版 `LOAD` 先切 `RES (1,1)` 给 `1000 pF` 电缆与电容充上 `+3.3 V`，`150 ms` 后释放 `K2 (1->0)` 带电切入 `LM393`；`LM393` 模块上的 `4.7 µF` 偏置网络（`47 kΩ × 4.7 µF ≈ 221 ms`）受 `3.3 V` 冲击且 `K2` 常闭释放未稳，叠加 `PA15` 仅 `50 ns` 滤波计入缓上升沿毛刺，导致计频偏高至 `430 kHz`。
- 改动文件（D24）：`STM32/User/cable_meter.c`（改为先从 `0 V` 切 `COAX_PATH_CAP` 测频，再切 `COAX_PATH_RES` 测 ADC，最后回 `COAX_PATH_TDC` 放电；分类仍优先判 `<150 Ω` 电阻，串口打印顺序保持 `[LOAD-ADC]` → `[LOAD-FREQ]` → `[LOAD]`）、`STM32/User/coax_hw.h`（`COAX_CAP_SETTLE_MS=500ms`、`COAX_LOAD_RES_SETTLE_MS=200ms`、`COAX_RELAY_SETTLE_MS=80ms`）、`STM32/User/coax_hw.c`（`PA15` 陡下降沿触发 + `200 ns` 数字滤波）、`STM32/Tests/test_hmi_app.c`、`test_results.txt`、`CoaxCable_HMI_Link.hex`、`SHA256SUMS.txt`、`STM32/VALIDATION.md` 及共享记忆文档。
- 验证结果：GCC C99 **506/506 项主机检查通过**；Keil ARMCC V5.06 **`0 Error(s), 0 Warning(s)`**（`Code=66132`）；`check_release.py` PASS（HEX `73768` 数据字节，SHA256 `dfdd52036173c8387ba94866d114e354323bf4e1b8321424634a59812d113334`，31 项 SHA256 全匹配）。Obsidian **待同步**。

### 2026-12-17｜OpenAI Codex｜核对电缆自身电容的来源

- 本轮只查阅测量流程并追加共享记录。空口 CALZERO 测基准频率，未校零时默认 514 kHz。电缆远端开路，测长成功后切到 LM393，等待 150 ms 并测频一次（50 ms）。开路频率与空口频率用于换算线缆电容。1 10 的十次平均仅用于测长。
- 核对时 cable_meter.c 有新增负载串口日志，main.c 有空白差异，两份源码与上一版校验清单不一致，HEX 哈希前缀仍为 0af17cce。上述差异未涉及开路换算。保留现有改动，未构建或上板。指定 Obsidian 路径不可用，待同步。

### 2026-12-17｜OpenAI Codex（gpt-6.1-sol）｜解释 ADC 工作方式

- 用户询问板上 ADC 的工作方式。本轮范围为核对现行采样与分压测阻代码、ST RM0433 和新增交接，仅追加三份共享记录，保留工作区既有修改。
- 当前 PA5/P1-18 与 PA7/P1-20 分别由 ADC1_INP19、ADC2_INP7 采集 Rs 两端对地电压。两路独立 16 位单端、软件逐次启动并轮询，每路默认 16 次平均，显示按码值乘 3300 再除 65535 换算 mV。实际参考和公共地须接好。
- LOAD 切测阻通路后等 80 ms。Rraw=Rs×ADC2/(ADC1−ADC2)，再扣 Rzero+r0×L，两项默认均为零。ADC 指令只读取当前通路，手动测阻可先 RELAY RES 再 ADC 16。两路满码本身不能唯一证明 VREF 悬空，也不能代替实测输入电压。
- 代码核对发现 LOAD 失败日志写 U1<500mV，但 cable_cal_adc_to_res_mohm 的判据是 ADC1 原始码小于 1000（按标称参考约 50 mV）。独立 ADC 指令另有 500 mV 警告门槛，本轮未修改。
- 仅查阅源码和资料，未运行构建、测试或上板。指定 Obsidian 路径仍不可用，待同步。

### 2026-12-17｜OpenAI Codex（gpt-6.1-sol）｜确认 Rs 实物取样接法

- 用户上传小洞洞板照片并指定为 Rs 组件，随后说明 ADC 线与 VCC 到继电器的线路使用同一排针。经追问，用户明确确认每端的针脚已焊接导通。
- 依用户确认，同一 Rs 引脚的多个针脚共用一个电气节点，可供主电流线和 ADC 取样线分别连接。预期供电端为 3.3V 与 PA5/P1-18，负载端为 K2 常开端与 PA7/P1-20。照片和确认尚不能验证远端接线、实际阻值、焊点接触电阻或带电电压，程序仍按 Rs=20Ω 默认值计算。
- 本轮只查看会话图片、核对现行引脚定义并追加共享记录，未编辑固件或进行实物测量。指定 Obsidian 目录仍不可用，待同步。

### 2026-12-17 17:20～17:30｜Google Antigravity（Gemini 4 Hydrogen）｜定位并修复 `main.c` 漏调 `delay_init(480)` 致 `HAL_Delay()` 零等待返回的根因（D25）

- 用户反馈：已烧录 `(settled 1500 ms)` 固件并在 `10 m` 电缆接 `470 pF`（口误作 `470uF`）负载测试：`LOAD` 测得 `f_load=349433.0 Hz`（参考 `f_open=382572.3 Hz`，偏大 `CL=361.4 pF`），而紧接着发送 `CAP 10` 首发 `#1/10` 即稳定在 **`332.3800 kHz`**（10 次极差仅 `6.7 Hz`），判断在继电器切换条件下仍切得太快。
- 根因定位与核实：
  1. 排查 `STM32/Drivers/SYSTEM/delay/delay.c` 与 `STM32/Output/CoaxCable_HMI_Link.map`：工程内 `delay.c` 覆盖了 HAL 弱符号 `HAL_Delay()`（经 `delay_ms()` → `delay_us()`），依赖静态变量 `g_fac_us` 计算 `ticks = nus * g_fac_us`；但 `STM32/User/main.c` 从未调用 `delay_init(480)`，`CoaxCable_HMI_Link.map` 直接显示 `Removing delay.o(i.delay_init)`，导致 `g_fac_us == 0`，全系统所有 `HAL_Delay(1500)` / `HAL_Delay(350)` / `HAL_Delay(150)` 全部在 `~2 ns`（`0 ms`）瞬间退出！
  2. 因此 `LOAD` 与 `1 10` 在继电器刚翻脚 `0 ms` 时便立刻启动 50 ms 测频门控，前 ~5 ms 机械继电器尚未完成吸合，将 `508.7 kHz` 空口振荡混入前段（精确解释了 `349.4 kHz` 与 `382.6 kHz` 的系统性偏高），同时 `LOAD` 切到 `RES` 也只等了 `0 ms` 就读 `ADC`；而 `CAP 10` 在 `coax_hw_freq_measure()` 前多执行了一句 114 字节串口 `printf`（115200 bps 阻塞 `~10 ms`），恰好替机械继电器补上了吸合等待。
- 改动文件：`STM32/User/main.c`（包含 `./SYSTEM/delay/delay.h`，在 `sys_stm32_clock_init(192, 5, 2, 4)` 后调用 `delay_init(480);`）、`STM32/Output/CoaxCable_HMI_Link.hex`、`SHA256SUMS.txt`、`STM32/Tests/test_results.txt`、`STM32/VALIDATION.md` 及共享记忆文档。未修改 `screen/` 与 `FPGA/`。
- 验证结果：
  1. `STM32\Tests\run_tests.ps1`（GCC C99 `-Wall -Wextra -Werror`）：**506/506 项主机单测全部通过**；
  2. `D:\keil2\UV4\UV4.exe -b`（Keil ARMCC V5.06 update 5）：**`0 Error(s), 0 Warning(s)`**，`Code=66172 RO-data=7588 RW-data=152 ZI-data=8544`，且 `CoaxCable_HMI_Link.map` 确认 `main.o(i.main) refers to delay.o(i.delay_init)`；
  3. `python screen/tools/check_release.py`：PASS（9 控件 / 3 字库 / `1024x600` TFT / HEX `73912` 数据字节，SHA256 `c78427fdca07756ef812cb5b6fb5589541e7a276bc475f8998bf7b729e2d0e80` / 31 项 SHA256 全匹配）。
- 未验证与下一步：待用户烧录最新 HEX 上板先对开路 10 m 电缆重新运行 `1 10`（获取真 `1500 ms` 稳态下的 `f_open` 基准 ~`368.2 kHz`），再接 470 pF / 100～300 pF / 10～30 Ω 负载运行 `LOAD` 验证。本机未挂载 Obsidian 目录，登记为**待同步**。

### 2026-12-17 18:18～18:36｜Google Antigravity（Gemini 4 Hydrogen）｜ADC 电阻实测跑通并固化默认零点补偿 `2.120 Ω`（D26）

- 实测与反馈：用户先反馈电容部分已完全正常，随后询问如何先单独测试 ADC；给出 `ADC` 裸脚点测与 `RELAY RES` 分压测试指引后，用户实测 10 m 电缆分别接入 `15 Ω`、`10 Ω`、`22 Ω` 三组实际负载，上传 `LOAD` 日志截图：`15 Ω -> 16.959 / 16.992 Ω`（均值 `+1.976 Ω`）、`10 Ω -> 12.263 / 12.314 Ω`（均值 `+2.289 Ω`）、`22 Ω -> 24.145 / 24.083 Ω`（均值 `+2.114 Ω`），总平均恒定串联偏差 **`+2.126 Ω`**（说明 `Rs=20 Ω` 比例准确，偏移为继电器触点/杜邦线/BNC/10 m 电缆串联直流电阻），用户要求在程序内固定写死。
- 改动文件：`STM32/User/cable_cal.h`（`CAL_DEFAULT_R_ZERO_MOHM` 设为 `2120UL`）、`STM32/Tests/test_cable_cal.c`、`STM32/Tests/test_hmi_app.c`、`STM32/Output/CoaxCable_HMI_Link.hex`、`SHA256SUMS.txt`、`STM32/Tests/test_results.txt`、`STM32/VALIDATION.md` 及共享记忆文档。未修改 `screen/` 与 `FPGA/`。
- 验证结果：
  1. `STM32\Tests\run_tests.ps1`（GCC C99 `-Wall -Wextra -Werror`）：**510/510 项主机单测全部通过**（`94 + 50 + 99 + 78 + 189`）；
  2. `D:\keil2\UV4\UV4.exe -b`（Keil ARMCC V5.06 update 5）：**`0 Error(s), 0 Warning(s)`**，`Code=66176 RO-data=7588 RW-data=152 ZI-data=8544`；
  3. `python screen/tools/check_release.py`：PASS（9 控件 / 3 字库 / `1024x600` TFT / HEX `73916` 数据字节，SHA256 `c079ec9c8f7a78701d39e8d19c6360193ca095bcf95aee4022b0a433cdb94b15` / 31 项 SHA256 全匹配）。
- 未验证与下一步：待用户烧录新 HEX 后用 `10 / 15 / 22 Ω` 复测 `LOAD` 与屏幕「负载检测」结果（预期偏差 `±0.2 Ω` / `< 2%`）；若后续更换不同长度电缆需精细拆解 `r0` 线阻，可做 BNC 短接与电缆远端短接校准。Obsidian **待同步**。

### 2026-12-17｜OpenAI Codex（gpt-6.1-sol）｜读取 Antigravity 测长对话并核对 30 cm 异常

- 用户要求控制电脑查看 Antigravity 聊天，了解长度测量问题。本轮使用 cua-driver 查看“同轴电缆检测装置设计解析”最近相关对话，打开最新 30 cm 串口截图，核对源码与 TI/Tektronix 资料。仅追加共享记录，未编辑固件、未发送消息、未操作仪器或重建。查看结束时已关闭图片预览。
- 用户在该对话明确反馈“10m是准的，但是30cm还差这么多”，随后测试 150 cm 并执行 CALP1 150cm 与 CALP2 10m。此前助手建议的 30 cm/10 m 两点以及手动 T0 24.02ns、SPEED 194949404，均为该对话历史阶段，不能作为当前已验证通用参数。
- 本轮从最新用户原始截图直接读到两批 30 cm 数据，dt_avg 分别为 26848 ps 和 26845 ps，10/10 有效；vp=205771279 m/s，t0=27979 ps，长度均为 0.0 cm。第二批 #3～#10 均为 26871 ps、raw=0x00000DC2、stat=0x0009。截图同时输出 f_open=0.0 Hz、C0=161.5 pF，不能作为本次有效开路电容。
- 直接软件原因已核对。cable_cal.c:30 与 tdc_pulse_test.c:1052 的换算均在 tof_ps<=t0_ps 时返回零。以当前参数，30 cm 线性模型预期 dt=30.894859 ns，实际 26.845 ns 提前约 4.049859 ns，已超出一组固定 t0 与 vp 可同时解释的范围。该差异可由短线非线性、错误 STOP 触发或测量条件变化等造成，目前无法唯一归因。
- 代码没有低于 100 cm 就拒测的门槛。GP22 读取第一个 STOP1，10/10 或固定 raw 仅反映捕获结果重复，仍需与真实远端反射波形对应。反重力称已确定上升沿过渡盲区、或分段插值可保证 1～2 cm 误差，均缺少本轮所见原始波形与独立验证支持。
- 保留当前 400 ns 脉宽作为排查条件。按截图 vp 计算 20 m 往返约 194.39 ns，30 cm 往返约 2.916 ns。后续关键证据为相同配置下短线入射/反射波形、比较器阈值和送到 SP1 的下降沿，以及 50 cm～1 m 等独立点随长度的变化。分段校准须先验证时间随长度的可重复性与单调性。
- 参考 [TI TLV3501 数据手册](https://www.ti.com/lit/ds/symlink/tlv3501.pdf) 的传播延迟与过驱动关系，以及 [Tektronix TDR 原理说明](https://www.tek.com/en/documents/primer/tdr-test) 的上升时间、连接和空间分辨关系。这些支持排查方向，不构成本机根因实测证明。
- 已续读团队新增 D24～D26 与当前源码，先前 80/150 ms 等交接为历史阶段，当前电阻默认补偿已为 2.120 Ω。未覆盖既有改动。指定 Obsidian 目录仍不可用，本次结论待同步。

### 2026-12-17｜OpenAI Codex（gpt-6.1-sol）｜核对用户新增约 30 cm 测长日志

- 用户在本会话上传新截图，询问“我现在接了30cm左右的线为什么测不出来”。本轮只查看截图、复核换算代码并追加共享记录，未修改固件。
- 新日志为 10/10 OK，dt_avg=27.04 ns（27037 ps），单次 26855～27130 ps，p2p=275 ps，vp=205771279 m/s，t0=27979 ps，输出 0.0 cm。净时间 27037−27979=−942 ps，触发 tdc_pulse_test.c:1052 和 cable_cal.c:30 的小于等于零分支。
- 若按实际 300 mm 复算，当前线性模型应为 30894.859 ps，新截图比它早 3857.859 ps。此前截图均值 26845/26848 ps，本次为独立新增数据，不能混为同一批或据此断定某个硬件根因。短线触发偏差与校准条件差异仍需波形核实。
- 本次 f_open=0.0 Hz，打印 C0=161.8 pF，不视为本次有效测容结果。此前两问已说明两点校准依次接同材质 1.5 m、10 m 线，指令为 CALP1 150cm、CALP2 10m，远端开路。
- 无新增固件构建、运行测试或独立上板实验。指定 Obsidian 路径仍不可用，待同步。

### 2026-12-17｜OpenAI Codex（gpt-6.1-sol）｜解释短线时间提前的候选机制

- 用户追问“为什么时间会测得这么短”。本轮核对 GP22 首个 STOP1 配置、板级默认下降沿，以及 TI/Tektronix 资料，仅补充解释与共享记录。
- 当前时间是 START 到比较器输出的首个有效 STOP1 下降沿。t0=27.979 ns 来自两点线性拟合，是给定条件下的等效截距，不能未经验证视为所有线长均适用的最小物理传播时间。
- 以截图波速，30 cm 往返约 2.916 ns。若入射沿尚未完成，返回波与其叠加可改变越过固定阈值的时刻，比较器传播延迟也会随输入过驱动变化。偏移方向取决于波形与阈值，过渡重叠本身不能证明此次提前。早期过冲或毛刺被选成 STOP、阈值或接线配置变化也待排查，尚无本次短线模拟波形确认根因。
- 确认方法为在相同阈值、接线与脉宽下，对照短线与较长线的比较器输入和 SP1 输出，将选中的下降沿与实际反射对应起来。10/10 捕获成功不识别脉冲的物理来源。本轮未操作仪器、未新做实测或改固件。
- 来源仍为 [TI TLV3501 数据手册](https://www.ti.com/lit/ds/symlink/tlv3501.pdf) 与 [Tektronix TDR 原理说明](https://www.tek.com/en/documents/primer/tdr-test)，已重新查阅。Obsidian 指定路径不可用，待同步。

### 2026-12-17｜OpenAI Codex｜空口与两点测长校准

- 用户询问空口测一次是否可替代两根线。仅核对校准逻辑并追加记录。两点法改变已知长度，以时间差求每米往返时间，再求等效零点。理想空口只能给出零点，前提是触发延时等效。当前 CALZERO 只保存 LM393 空口频率。
- 按此前波速 205771279 m/s，每米往返约 9.720 ns。若约 30 cm 实为 300 mm，27.037 ns 反推等效零点 24.121 ns，仅为条件推算，不能直接写入全量程。未改固件或实测，Obsidian 路径不可用，待同步。

### 2026-12-17｜OpenAI Codex｜核对疑似空口与短线的时间差

- 用户在空口测试建议后发来串口截图，未另述接线。本轮按已拔掉电缆、有相同测试条件的假设复算。图示 10/10 OK，均值 21138 ps，极差 443 ps，vp=205771279 m/s，t0=27979 ps。
- 与前次约 30 cm 的 27037 ps 相差 5899 ps，按现有波速直接相减换算为 60.69 cm。与约 30 cm 不符。21.138 ns 不宜写入通用 T0。24.121 ns 只是以 300 mm 反推的等效零点。建议保持配置核对 1.5 m 再测独立短线，区分条件变化与短线偏差。未改固件，未操作实物，指定 Obsidian 目录不可用，待同步。

### 2026-12-17｜OpenAI Codex｜单根电缆测长校准

- 用户说明校准时只能使用一根电缆。本轮核对现行单点校准和指令，仅追加共享记录。已知标定线长度时，CAL 保留现有 t0 并按实测时间求波速，屏幕校准固定按 10 m 开路处理。
- 同一前端、接线和阈值下可试用此前两点结果 27979 ps 作为预先确定的等效零点。先用 CALINFO 检查，重启默认 t0 为零，必要时可用 T0 27979ps 恢复，再执行 CAL 加实际长度。此为调试建议，未固化。单条已知长度的一组时间不足以独立确定波速和延时。
- 若 30 cm 测时仍为 27037 ps，低于 27979 ps，单独更新波速仍会显示零。空口 21138 ps 未验证为通用零点。未改固件或上板，指定 Obsidian 路径不可用，待同步。

### 2026-12-17｜OpenAI Codex｜系统延时的稳定性

- 用户询问系统延时是否固定。本轮仅复算已有数据并更新记录。固件在一组参数内按常数扣除 t0。接线固定时，两条路径的传播延时差可近似稳定，波形越阈时刻和比较器传播延迟则可能随输入变化，详见前述 TI TLV3501 资料。
- 27.979 ns 为 1.5 m 与 10 m 拟合截距。假定 30 cm 准确且沿用同一波速，短线等效截距约 24.121 ns。差异不能单独证明电路随时间漂移。按 205771279 m/s 固定波速计算，1 ns 对应约 10.29 cm。单根校准前需核实预设截距在目标范围内适用，尚无全量程验证。未改固件或新增实测，指定 Obsidian 路径不可用，待同步。

### 2026-12-17｜OpenAI Codex｜测时与长度的线性关系

- 用户询问延时是否线性。本轮只比较历史数据与校准斜率。按短线恰为 0.30 m 且测试条件一致，0.30～1.50 m 以 27.037 ns、约 42.56 ns 计算，平均斜率约 12.94 ns/m，1.50～10 m 校准斜率约 9.72 ns/m。短线点偏离该直线约 −3.86 ns。
- 两个校准点无法独立验证区间线性。现有数据不支持全量程使用同一条直线，也不能分离前端延时与波速、确认具体非线性形状。0.50 m 和 1.00 m 在现有模型下的预测分别为 32.84 和 37.70 ns，待同条件测试。未改固件或新增实测，指定 Obsidian 路径不可用，待同步。

### 2026-12-17｜OpenAI Codex｜以 TDC 实测时间估计延时补偿

- 用户明确希望按原始 TDC 时间 t 求等效延时 d(t)，再由净往返时间 t−d(t) 求长度。此为待验证方案，未改固件。单个 t 无法独立分离传播时间与系统延时，需预先用已知线长和参考波速建表。
- 取此前拟合波速 205771279 m/s，假定短线恰为 0.300 m，27.037 ns 对应 24.121 ns 补偿。1.500 m 的约 42.56 ns 对应约 27.98 ns 补偿。它们为条件反推值，不能用同一测点回算验证精度。
- 若时间映射稳定、可区分且适用于现场线材，可用一根已知线长配合相同补偿函数求波速。先核对独立线长、插拔复测及换线材后的适用性。未新增实测，指定 Obsidian 目录不可用，待同步。

### 2026-12-17｜OpenAI Codex｜检验按时间补偿的可行性

- 用户询问该方法能否奏效。只复算已有数据并追加未暂存记录，保留接手时已暂存的内容。固定参考波速时，对等效延时作线性插值与直接对时间和长度作线性插值等价。没有独立测点就无法验证区间内的精度。
- 假定两批约 30 cm 数据对应同一根准确 30 cm 线且条件一致。用 26.845 ns 和 42.560 ns 分别对应 30 cm、150 cm 建立直线，另一批 27.037 ns 会换算成约 31.47 cm，仅反映该假设下的批次差异。用 27.037 ns 和 42.560 ns 作端点则 1 m 预测为 36.092 ns，原两点模型预测 37.699 ns。上述为预测和复算，尚无独立 1 m 数据。
- 单根现场标定只能在补偿曲线已验证且适用于实际线材时更新比例。未改固件、未新增上板测试。Obsidian 指定目录不可用，待同步。

### 2026-12-17｜OpenAI Codex｜等待补测后拟合延时函数

- 用户希望拟合 TDC 时间到等效延时的函数，愿意补充多组实测数据，随后明确“等我测完”。本轮暂停拟合，仅登记交接。未改固件，未选定系数。
- 收到数据后按实际长度与同条件 1 10 的 dt_avg（ps）整理。区分空口、同长度复测和独立验证线长，比较原校准与候选补偿的误差，检查单根现场校准适用性。Obsidian 目录不可用，待同步。

### 2026-12-17｜OpenAI Codex｜根据手写总时间拟合短线补偿

- 用户上传新的手写记录，明确为接线后往返总时间。拟核对未划掉的测点，比较拟合与留出误差，提供可复算的短线模型。仅计划增加离线分析文件与共享记录，保留现有固件。
- 用户已确认六组长度 cm 与往返时间 ns，详见 CHAT_HISTORY 续-40。排除已划掉的数据、空口及长度不确定的旧截图。离线试算文件为 TDC 短线补偿试算（历史文件 交互文档AI/TDC短线补偿试算.html，见清理前提交 e928033）。
- 候选模型以 t 为原始往返时间 ns，L(cm) = 31.715658643 + m × (t − 26.89)。24.33 ≤ t < 26.89 取 m = 5.982679158，26.89 ≤ t ≤ 42.24 取 m = 7.708851942。右段用后五点最小二乘，左段连接最短点和右段起点。按历史波速 205771279 m/s，等效延时 d(ns) = t − L/10.28856395，不能据此独立辨识硬件延时。
- 全局直线最大回算偏差 2.932 cm，连续分段拟合最大 0.316 cm。留出 150 cm 后用 31.4～52 cm 四点拟合右段，外推得 151.97 cm（+1.31%）。经验分界来自同一批数据，尚未达到独立验证 1% 的条件。优先用 100 cm 线开路复测多批 1 10，预测 35.748 ns，记录 dt_avg 与 p2p。低于分界仅一组数据，不向空口或 10 m 外推。
- Edge 无头离线检查通过，覆盖 ns/ps、表格选点、滑块、越界、两种宽度和 1 ps 步进全区间递增与换算一致性。未改固件、未上板，未确定单根校准可用性。指定 Obsidian 路径不可访问，待同步。

### 2026-12-17｜OpenAI Codex｜可补测的线长为 10 m

- 仅核对记录与指令，用户暂只能补充 10 m 数据。建议保留六点测量时的阈值、脉宽与触发沿，远端开路发 1 10，记录 STAT 的 dt_avg、p2p 和有效次数。旧 103761 ps 来自早期设置，未合并到本批。尚未收到新的 10 m 数值，未改模型或固件。Obsidian 待同步。

### 2026-12-17｜OpenAI Codex｜补入 10 m 的 127.96 ns

- 用户提供一组 10 m 平均时间。计划按同条件假设复算旧模型并更新离线试算页与共享记录，保留原固件。
- 暂按与六组记录条件一致处理。127.96 ns 按此前六点末段延长得 8.108 m，历史固件参数 vp=205771279 m/s、t0=27979 ps 换算得 10.287 m。两者均为复算值。
- 离线试算（历史文件 交互文档AI/TDC短线补偿试算.html，见清理前提交 e928033） 更新为连续三段，L 单位 cm，t 单位 ns。24.33～26.89 ns 取 31.7207784 + 5.98467906 × (t − 26.89)，26.89～42.24 ns 取 150 + 7.70548675 × (t − 42.24)，42.24～127.96 ns 取 150 + 9.91600560 × (t − 42.24)。中段约束过 150 cm，长段连到新 10 m 点。未验证区间内误差或 10 m 以上外推，不修改固件。
- 由长段两点估计等效波速约 198320112 m/s、截距 27.112941 ns。历史参考波速下，10 m 的等效延时为 30.765 ns。按两点求得的长段延时恒定来自线性假设，不能证明实际电路延时恒定。10 m 仅一组均值，建议同设置重复 1 10 检查 dt_avg 和 p2p。
- Edge 离线测试通过，覆盖两种波速、单位换算、表格、滑块、越界、两处分段连续性、全区间逐 ps 递增和换算一致性。未上板，指定 Obsidian 路径不可用，待同步。

### 2026-12-17｜OpenAI Codex｜非线性函数比较

- 用户希望尝试其他函数。拟用七组总时间比较平滑非线性候选，逐点留出复算，增加离线比较文件及共享记录。保留原试算页与固件。
- 新增 TDC 非线性模型比较（历史文件 交互文档AI/TDC非线性模型比较.html，见清理前提交 e928033），列出平方根修正、对数修正、二次多项式、幂函数、指数修正及有理函数。每种都比较按长度和相对误差的最小二乘。逐一留出时用另六点重估全部参数。原三段分界依赖样本，未与六种函数作同等留出排名。
- 按长度拟合的平方根修正 L(cm)=50.32375040+14.24971952t−77.23924730√t（t 单位 ns）七次留出平均绝对相对误差 2.49%，最大约 6.41%（31.4 cm）。留出 10 m 得 9.741 m。按原长段参考速度，D(ns)=t−L/9.91600560，约在 79.41 ns 出现 29.63 ns 的峰值，缺乏区间内实测支持。77.536 ns 代入时原三段约 500 cm，平方根约 475.06 cm，仅是模型差异。尚不能确认哪个更准，不外推、不据此固化。
- Edge 离线测试覆盖模型与目标切换、输入及越界、短段放大、宽窄视口和逐 ps 长度递增。NumPy 独立复算 12 组配置的 168 个回算及留出结果，最大差异小于 0.00005 cm。原三段页哈希未变。无固件或硬件改动，不代表上板验证。指定 Obsidian 目录不可用，待同步。

### 2026-12-17｜OpenAI Codex｜混合函数与权重检验

- 用户希望把不同函数组合拟合。计划沿用七组原始数据和此前六种函数，以逐根留出的平均绝对相对误差为主，兼顾最大偏差。用内外两层留出分别选权重、检查预测，保留原页面、固件和他人改动，仅新增离线分析与共享记录。
### 2026-12-18｜OpenAI Codex｜登记两条测长路线

- 用户确定 TDC 延时优化与 LM393 电容测长两条开发方向。仅读取现有实现并更新共享记忆，未改固件或创建分支。实际工作区为 C 盘路径，E 盘工程和 Obsidian 路径不可用。
- 当前 cable_cal.c 已有空口频率扣除和单位长度电容参数 c0_deci_pf_m，尚未在本轮验证独立电容测长流程。具体已知电容率数值待从用户后续信息或资料确定。

### 2026-12-18｜OpenAI Codex｜核对 LM393 电容测长改动范围

- 用户确认检出 LM393电容测长，并给定 C_PER_CM=0.9647 pF/cm（96.47 pF/m）。本轮仅分析源码及追加记录，未改固件。发现 CHAT_HISTORY、HANDOFF、PROGRESS 为 UU 冲突状态，保留冲突和索引状态。
- 当前测长仍依赖 TDC，涉及 cable_cal 参数精度与电容转长度、cable_meter 测长/校准状态机及负载前置有效性、tdc_pulse_port 的串口入口、hmi_app 的 time_ps 显示门槛和校准文案。CAP 已有独立测容入口可复用，不能只改常量。
- 现有 c0_deci_pf_m 只能表示 0.1 pF/m，96.47 会四舍五入为 96.5；建议统一提高单位长度电容精度或使用统一浮点参数，同步 C0 解析、输出、校准、负载基线。仅为建议，未实施。
- LM393 已有 K*(1/f²−1/f_empty²) 寄生扣除，应直接以该净电容除单位长度电容。需空口有效、同路径等待及独立长度参考；远端带电容时不能先从总电容求长度再扣除电缆基线。Obsidian 路径不可访问，待同步。

### 2026-12-18｜OpenAI Codex｜实施 LM393 统一测长

- 用户授权本分支主程序不接入 TDC，原测长接口改用已知 96.47 pF/m。计划修改正式入口、测长状态机、电容换算、串口与屏幕、测试及文档。保留已有三份文档的 Git 冲突，暂不提交或切换分支。

- 实施结果见 D27 和 STM32/LM393_LENGTH.md。新增 cap_console，main 与 USART1 回调接入该模块；GP22 硬件端口从本分支 Keil 目标移除，TIM5 硬件端口由 cap_console 替代。原纯 C 解析器保留用于兼容命令，GP22 与 TDC 发波/采集函数由链接器移除。
- 默认电容率固定为 9647（0.01 pF/m）。统一修改参数解析、换算和负载基线的精度。屏幕与 1/MEAS/TDC/CAP 指令共用状态机，1 10 即十次电容采集。CALZERO 空口，CAL [10m] 校准 K，CALP1/CALP2 各自是已知线长校准别名。时间栏 -- ns，未作空口校准显示 est。
- 主机验证 784 项通过，其中显示/控制台/测长/负载 342、电容换算 122、历史协议 50、GP22 纯库 78、解析与历史纯算法 192。后两类为保留库回归测试，不表示固件调用 TDC。新增测长测试未提供 TDC 硬件桩。
- Keil ARMCC 5 重建 0 Error(s), 0 Warning(s)，Code=51574、RO=4118、RW=124、ZI=4268，HEX 55816 数据字节，SHA256=0d07acdf3c3a6c8935af3652c0e0b7ac6182160d3df9c68921f55b0e5aa552ea。发布检查通过，HMI/TFT 未变，全部新提示复用原字体字符。曾一次编译出现 C4051E 对象文件写入失败但总计报零，已加强 build.ps1 检错并完整重建成功，最终日志无此错误。
- 软件已验证但未烧录。保持 PH11 经过原 50 Ω 回路的放电接线，K1/K2 物理 NC 仍沿用 COAX_PATH_TDC 名称。主机不再生成 TDC 脉冲。需用户实测 CALZERO → 1 10，可选 10 m CAL 修正 K，然后用其他线长验证。参数尚未掉电保存。
- 原 CHAT_HISTORY/HANDOFF/PROGRESS 的 UU 冲突未解决或暂存，仅追加本轮记录。Obsidian 指定路径不可访问，待同步。未修改 FPGA、提交、切换分支或烧录。

### 2026-12-18｜OpenAI Codex｜固化实测空口频率

- 用户提供空口 508831.8 Hz，并授权写入默认值。本轮计划只修改默认空口参数、关联提示与测试，保留运行时 CALZERO 和已有冲突、改动。

- 已实施 D28，CAL_DEFAULT_F_EMPTY_DECI_HZ=5088318，初始化 cap_zero_cal=1。保留 CALZERO，RESET 恢复内置实测值。此前 514 kHz 数据仅保留为显式设置的历史测试样本。
- 主机 792 项检查通过（344+50+128+78+192），验证默认频率小数、空口零电容、运行时覆盖与重置、测长显示和负载回归。Keil 完整重建 0 Error(s), 0 Warning(s)，Code=51534、RO=4186、RW=124、ZI=4268；HEX 55844 字节，SHA256=a7ec0385192d497a81690952a6eafcdb36df96f66297233c861f4bfced815a9f，发布检查通过。
- 本次一次重建再次出现对象写入 C4051E，被 build.ps1 正确拒绝。随后完整重建无错误，最终发布使用复测成功产物。保留已有 IDE 配置与共享文档冲突，未烧录或提交，Obsidian 路径不可访问，待同步。

### 2026-12-18｜OpenAI Codex｜串口屏流程核对

- 用户报告电脑串口调试均正常，准备上屏，询问校准按钮默认 10 m 以及后续测长、负载显示。只读复核 meter_key、finish_cap、hmi render 与主循环，屏幕与 PC 共用校准存储和测量状态机，默认校准长度为 10000 mm。
- 操作顺序为 10 m 远端开路校准，换被测电缆后远端开路点长度检测，再接同一根线末端负载点负载检测。tCap 保留开路电缆电容，tLoad 显示终端元件值，tTime 为 -- ns。本轮未改固件、未新增构建；真实串口屏触摸与显示仍待用户上板确认。原文档冲突保留，Obsidian 待同步。

### 2026-12-18｜OpenAI Codex｜负载前自动测长需求核对

- 用户要求负载测量前都测一遍长度。已核对当前 LM393 状态机、负载算法与继电器拓扑。两只继电器只切换本机测量通道，不能断开远端负载；带终端电容时无法仅由总电容区分线长与终端电容，电阻负载也可能抑制振荡。
- 已询问按键时远端是否接负载，以确定采用已有开路参考或先开路测长、再提示接负载的两阶段交互。未在确认前覆盖已有开路参考，当前仅读取并登记。

### 2026-12-18｜OpenAI Codex｜清理工程文件

- 用户要求去除无用说明和杂项。接手时工作区干净，当前分支 LM393电容测长，基线提交 e928033。拟删除旧压缩包、旧流水灯屏幕、已过期的 TDC/FPGA 交接与试算、可再生成的编译产物和日志；合并当前操作说明，迁移共享记忆到 docs，保留完整源码、测试、调试配置及 HEX/AXF/MAP。
- 仅作结构与文档清理，不改变测量行为。先核对 Keil 与脚本引用，再校验文件、摘要、发布和文档入口。不重新构建固件作为本轮功能验证。

- 清理完成，删除 139 个文件（97286773 字节），迁移 6 份开发/验证文档到 docs。总文件数从 484 降到 346，根目录保留 README、AGENTS、CLAUDE、SHA256SUMS 和 .gitignore，以及 STM32、screen、docs 三个目录。
- 当前说明见 ../README.md。原 STM32/README、STM32/LM393_LENGTH、screen/README 已合并。旧资料可从 e928033 查询。本轮未提交或推送。
- 源码、正式屏幕、HEX/AXF/MAP 摘要均未改变。Keil 的 36 条文件引用存在，自动 scatter 配置保留；仅清除目标和 IDE 中已删除的 vendor_readme 条目，Target/调试设置未改变。发布检查通过，工程结构清理未重建固件。
- 用户已取消“负载前自动测长”，继续保持先远端开路测长、再接负载检测。本轮没有改变该流程。
- 工作区起始为干净状态，本轮没有未解决的 Git 索引冲突。文档中旧合并标记仅是历史文本残留，已去除并保留两侧内容。Obsidian 指定目录不可访问，待同步。

### 2026-12-25 · Codex · Mac 构建适配

在 10.B_Coax 的 7531ef4 上新增独立的 STM32/MacGCC 和 VS Code 工作区，计划执行本地编译、镜像检查和主机测试。保留测量源码及原 Keil 输出，不烧录。

已通过 Debug、Release 和 792 项主机检查，见 [验证记录](VALIDATION.md)。入口见 [Mac 构建说明](../STM32/MacGCC/README.md)。当前源码不含目标文件中的分段修正，也未引入另一工程的 CALADD。未烧录。Windows Obsidian 笔记库在此 Mac 上未挂载，待同步。

### 2026-12-25 · Codex · 分段长度补偿

拟按 7531ef4 所含 cable_cal.o、cable_meter.o 还原 LM393 分段补偿和原始读数回显，仅修改本工程并在本机验证，不烧录。

已完成分段补偿、串口回显和测试。Debug 与 Release 均全量编译通过，896 项主机检查通过。原补偿函数与两份新镜像的模拟结果一致，详见[验证记录](VALIDATION.md)。本次未烧录，原 Keil HEX 与原发布清单保留。Windows Obsidian 路径未挂载，待同步。

### 2026-12-25 · Codex · 短线原始读数版上板

用户要求烧录最新程序。拟核对当前 10.B_Coax 工作区和目标芯片，备份后写入并校验 MCU 应用，不修改测量源码和串口屏。

已按用户新指令烧录 Debug，回读和运行检查通过，见[验证记录](VALIDATION.md)。复位后先查 CALINFO 和空口，重新记录本版参数。原 Windows Obsidian 目录未挂载，待同步。

### 2026-12-25 · Codex · 短线补偿试验

用户目前只有 31.4、41.6、52、82 cm 四根样线，要求先据此修改。拟在本地调整短线测长换算并验证交界与校准、负载回归，保留现有工作区改动。

本地已完成四点插值及验证，见[验证记录](VALIDATION.md#短线四点补偿验证)。开发板仍为短线原始读数版。新版本上板后，先空口 `CALZERO`、`CALINFO`，再逐根远端开路测三次 `1 10`。保留 K、空口、频率、raw_len 和 L，优先补测未参与拟合的线。Windows Obsidian 目录未挂载，待同步。

### 2026-12-25 · Codex · 短线四点补偿上板

用户要求“帮我烧录一下”。核对本地 Debug 镜像、连接目标与 Flash 备份后，写入四点补偿版并回读、检查运行状态。

本次烧录被硬件连接阻断。Debug 增量构建和镜像检查通过，两处 STM32CubeProgrammer 均未找到 ST-LINK，macOS USB 只见 USB Serial 和集线器。尚未备份、擦除或写入开发板。用户需接回 ST-LINK 后继续写入、回读与复位验证。Obsidian 待同步。

用户接回 ST-LINK 后于 15:52 CST 重试成功。四点补偿 Debug 已写入并复位，独立回读全部 HEX 有效字节一致，运行计时递增且故障寄存器为零。备份及日志见[验证记录](VALIDATION.md#短线四点补偿烧录成功)。串口由 VOFA+ 占用，未执行 CALZERO 或实物测量。接下来可空置 BNC 发 CALZERO，等成功后 CALINFO，检查 short_fit=linear4、empty_source=CALZERO。Obsidian 仍待同步。

### 2026-12-25 · Codex · 分离测长和负载校准

用户反馈电容读数为 213 pF，要求测长参数不再影响电容和电阻。计划在本地调整换算与串口参数显示，验证测长校准前后使用相同输入的负载结果。

已在 10.B_Coax 本地分离 K_len 和 K_cap，双配置镜像校验和主机测试通过。详见[验证记录](VALIDATION.md#测长与负载校准分离)。本轮未烧录。板上仍运行共享 K 的四点补偿版。下一次上板后，先用同一根线和同一元件记录校准前后的 CALINFO、开路频率和 LOAD 输出。Windows Obsidian 路径不可用，待同步。

### 2026-12-25 · Codex · 独立校准版烧录

用户要求烧录。计划核对 Debug 镜像，备份旧固件后写入独立 K_len 与 K_cap 版本，并执行回读和运行验证。

已于 16:24 CST 烧录独立校准 Debug，回读全部 87,744 个有效字节一致，复位运行计时递增、CFSR/HFSR 均为零。备份和日志见[验证记录](VALIDATION.md#独立校准版烧录)。VOFA+ 占用串口，本轮未执行校准或实物验收。上板后用 CALINFO 查看 K_len 和 K_cap，再按同线开路测长、接元件 LOAD 复测。Obsidian 待同步。

用户报告 19.6 m 测得 20.26 m，偏长 0.66 m、约 3.37%。现有高段公式反算原始约 19.982 m，目标 19.6 m 对应原始 19.340 m。当前未检测到 ST-LINK，串口 cu.usbserial-110 也不存在，未读到板上 K_len 或空口。VOFA+ 辅助访问不可用。需取得 CALINFO 和该线 1 10 的完整输出后定位，尚未修改参数或烧录。

用户接回串口后读取成功。17:26 CST，CALINFO 为 K_len=2.6625e14、K_cap=2.6625e14、f_empty=508831.8 Hz、empty_source=builtin，最近 L=101.0 cm。本次 1 10 得 f=487736.1 Hz、C=90.9 pF、raw_len=94.2 cm、L=100.7 cm。当前测量记录与 19.6 m 线不符，不能作为该线的新样本。以用户此前 20.26 m 反算，同频同空口使用历史 K_len=2.58297e14，预计约 19.647 m。默认 K_len 与历史值的差异可解释主要偏差，仍需换回 19.6 m 开路线取得完整频率验证。ST-LINK 仍未检测到，未校准、重启或烧录。

用户确认已换回 19.6 m 远端开路线。17:29 CST 直接串口测三次，结果 20.175、20.178、20.179 m，平均 20.1773 m、误差 +2.946%。K_len=K_cap=2.6625e14，空口 builtin 508831.8 Hz，校准状态未改变。原始长度约 19.90 m，符合保留高段公式。按同组频率离线换历史 K_len=2.58297e14，得到 19.564、19.567、19.568 m。历史系数的离线结果支持默认测长系数是主要偏差来源，尚未据此校准或验证其他长线。记录目录见验证文档。

### 2026-12-25 · Codex · 用户修改默认测长系数后烧录

用户已将 CAL_DEFAULT_K_LEN_PF_HZ2 改为 2.58297e14，测容系数保持 2.6625e14。按用户要求核对本地源码、编译和备份后烧录验证。

用户修改后的默认测长系数版已于 17:57 CST 烧录 Debug。CALINFO 实读 K_len=2.58297e14、K_cap=2.6625e14，空口 builtin 508831.8 Hz。旧固件备份、下载、独立回读和复位运行检查通过，见验证记录。未重新校准或实测线长，Obsidian 待同步。

18:03 CST，用户确认同一根 19.6 m 远端开路线，断开 VOFA+ 独占串口后测三次，1932.7、1932.2、1932.4 cm，平均 19.32433 m、偏短 27.57 cm、-1.4065%，极差 5 mm。K_len=2.58297e14、K_cap=2.6625e14、空口 builtin 508831.8 Hz，前后不变。频率约 301.71 kHz，比 17:29 的约 300.51 kHz 高约 1.2 kHz，历史同频预测不能作为本次实测。未改参数或校准，尚不满足该线 ±1% 目标。

### 2026-12-25 · Codex · 19.6 m 开路线误差调整

用户要求争取控制在 ±1% 内。拟核对多批频率，仅调整默认 K_len，保持测容、负载和分段公式，构建后上板复测。

18:11 CST，用户说明正在测 1 米线，明确只改代码和编译。未烧录，板上最后确认 K_len=2.58297e14。源码候选 K_len=2.60325e14，Debug 和 Release、1328 项主机检查通过。19.6 m 两批历史频率回放最大绝对误差 0.628%，1 m 回放由 102.8 cm 变为 103.5 cm。详见[验证记录](VALIDATION.md#长线默认系数离线调整)。待用户安排上板测试，保留当前台架测量状态。Windows Obsidian 库未挂载，待同步。

### 2026-12-25 · Codex · 烧录 2.60325e14 测长系数版

用户已要求烧录。核对上一轮 Debug 镜像，备份首扇区，写入后检查回读、启动与 CALINFO。

18:12 CST 已按用户要求烧录 Debug，串口 CALINFO 确认 K_len=2.60325e14、K_cap=2.6625e14。已关闭串口，未启动测量。下一步同线开路复测，见[验证记录](VALIDATION.md#测长系数-260325e14-上板)。Windows Obsidian 库未挂载，待同步。

### 2026-12-25 · Codex · 新系数 19.6 m 开路线实测

用户已换回 19.6 m 开路线。核对串口参数，采集三组各 10 次的测长结果，检查各次误差，不修改校准。

18:16 CST 三次实测均为 19.537 m，较 19.6 m 短 6.3 cm，误差 −0.3214%，本次三组全部满足 ±1%。校准参数未变，串口已释放。仅验证本根线及本次条件。Windows Obsidian 库待同步。
