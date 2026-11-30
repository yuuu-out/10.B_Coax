# 当前状态与接手操作

更新日期：2026-11-29。最近交接者：Google Antigravity。项目路径 `E:\task\10.B_Coax`。

## 一、先记住当前停在哪里

第二阶段的模拟检测软件和新屏幕已完成。配套 HEX、HMI、TFT 均在磁盘，固件与屏幕既有编译记录均 0 错误/警告，主机 121 项检查通过。没有本项目实物烧录、串口联调或任何真实测量数据。所有结果均为预设，真实 FPGA/前端、校准和连续数值显示尚未接入。

本轮（Google Antigravity 首次接手）已完成全部共享记忆读取与 9 项核心交付物哈希一致性核实，并按用户要求草拟了给 FPGA／硬件队友的最小接口协议清单（草案 v0.1，待队友确认），已同步写入 Obsidian `接口协议.md` 与 `讨论记录.md`。本轮严格未修改任何源代码、工程配置、HMI/TFT 或 HEX，没有待恢复的中途代码编辑，也没有后台构建。接手后先读 AGENTS 和全部共享记忆，核对实际文件与用户最新要求再工作。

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
| 无实物验收 | 用户最后明确“未接线”，后续未收到成功反馈 | 按上节逐项验证并记录 |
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

### 后续交接追加格式

每次追加日期/智能体/任务、已读材料、改动文件、验证命令和真实结果、未完成与原因、下一步动作、Obsidian 同步情况。结束后把上方“当前状态”更新为唯一最新版本，保留本节历史，不删除旧决策依据。
