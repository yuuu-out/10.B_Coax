# 10.B_Coax 在 macOS 上的构建与检查

打开仓库根目录的 [Open-10.B_Coax.command](../../Open-10.B_Coax.command)，它会用 VS Code 的 STM32 Development 配置打开 [10.B_Coax.code-workspace](../../10.B_Coax.code-workspace)。本机工作区使用 STM32Cube 安装的工具路径。若移动工程，请同步更新 clangd 参数中的编译数据库路径。

- 按 ⇧⌘B 构建 Debug。选择“终端 → 运行任务”可构建 Release 或执行主机测试。
- 终端也可在仓库根目录运行以下命令。任务仅编译、运行主机测试或离线检查文件，不访问开发板。

```zsh
./STM32/MacGCC/build.zsh Debug
./STM32/MacGCC/build.zsh Release
/usr/bin/python3 STM32/MacGCC/host_tests.py
```

## 编译输入和产物

构建使用 STM32Cube Arm GCC 15.3.1、CMake 4.4.3、Ninja 1.13.2。GNU 启动代码沿用 H743II 外部供电配置，依次调用 ExitRun0Mode、SystemInit、C 运行时和 main。CMake 在构建目录生成关闭 ARMCC 专用输出代码的 usart.c 副本，串口输出适配见 syscalls.c。未修改原始驱动。

CMake 使用本仓库的源码。Keil 构建目录 STM32/Output 不参与链接。原始长度超过 1 m 时沿用按提交 7531ef4 目标文件还原的分段修正，短线加入四点插值试验，保留原单线校准与本工程的默认参数。串口输出说明见[分段补偿](../../README.md#分段补偿)。此版本不包含独立 Coax-LM393 工程的 CALADD 功能。

两种配置分别写入本目录的 build/Debug 和 build/Release，产物为 Coax_10B_LM393.elf、.hex、.bin 和 .map。各自的 validation.json 保存大小和 SHA-256。构建日志在 build/logs，测试结果在 build/host/result.json。脚本用 GDB 离线读取 ELF 符号，不启动调试服务器。

验证脚本检查 Keil 工程的 C 文件清单、向量表、地址范围、启动顺序、浮点 ABI、串口及测量入口和 HEX/BIN 一致性。主机测试使用桩，实际时序、测量精度和屏幕交互仍需上板验证。
