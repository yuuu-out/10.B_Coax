# 当前状态与接手操作

更新日期：2026-12-03。最近交接者：Google Antigravity（已完成 CJMCU-22 实物照片核对，并在 `main.c` 接入上电非阻塞 TDC-GP22 SPI2 自检日志，199 项主机单测通过、Keil 全量编译 0 错误/0 警告并产出新 HEX，待用户烧录实测）。项目路径 `E:\task\10.B_Coax`。

## 一、先记住当前停在哪里

第二阶段的模拟检测软件和新屏幕已完成。配套 HEX、HMI、TFT 均在磁盘。2026-12-03 已在 `STM32/User/main.c` 中加入**上电非阻塞 TDC-GP22 SPI2 自检与 USART1 诊断打印**（自检成败均不阻塞 `while (1) { hmi_app_task(); }` 模拟主循环，串口屏模拟界面与交互保持完全兼容）。最新构建结果：主机测试 **199 项全部通过**（75 模型 + 46 HMI + 78 TDC-GP22），Keil ARMCC V5.06 全量编译 **0 Error(s), 0 Warning(s)**（`Code=27942 RO=1090 RW=76 ZI=3660`），新 `CoaxCable_HMI_Link.hex` 校验和与 EOF 检查通过。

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
| 交付文件哈希 | SHA256SUMS.txt，9 项，本次读取核对全部匹配 |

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
