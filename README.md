# PiBench 圆周率性能基准测试

一个以 **30 秒内计算的圆周率小数点后位数** 为基准分数的跨平台 CPU 性能测试程序，采用 **Chudnovsky 二分分裂算法** 与 **纯 C99 可移植整数大数引擎**。

## 主要功能

- **标准 30 秒基准测试**：以 30 秒内完成的 Chudnovsky 级数所对应的圆周率小数点后位数作为基准分数（可选 10 秒 / 30 秒 / 60 秒）。
- **双挡位分数显示**：支持随时切换 **÷ 十万 (100,000)** 与 **÷ 千万 (10,000,000)** 两个挡位（测试完成后也可实时切换对比）。
- **单核 / 多核物理核心精确控制**：
  - **单核心模式**：通过 `GetLogicalProcessorInformationEx` 精确枚举物理核心（自动识别超线程兄弟核与混合架构 P/E 核），可指定任意一个物理核心进行测试。
  - **多核心模式**：支持自由勾选参与测试的物理核心，或一键全选/清空。
- **内置算法自检**：一键计算圆周率小数点后前 100 位并与精确标准值逐位比对。
- **便于跨平台移植**：核心代码完全与平台解耦，已附带 Linux / Android (POSIX) 和单片机 (MCU) 移植模板与文档。

## 目录结构

```text
E:\ai project\pi calculator\
├── core\                        # 100% 纯 C99 可移植核心源码
│   ├── pi_config.h              # 跨平台配置宏（支持 MCU 裁剪）
│   ├── pi_pal.h                 # 平台抽象层 (PAL) 接口
│   ├── pi_bigint.h / .c         # 大整数引擎（竖式 / Karatsuba / 双质数 NTT）
│   ├── pi_bench.h / .c          # Chudnovsky 二分分裂基准引擎
│   └── ports\
│       ├── pi_pal_posix.c       # Linux / Android 参考实现
│       └── pi_pal_mcu.c         # 单片机裸机参考实现模板
├── platform\
│   └── windows\                 # Windows x86_64 完整源码（Win32 PAL + GUI + CLI）
│       ├── pi_pal_win32.c       # 物理核心拓扑枚举 + 绑核 + 高精度计时
│       ├── gui_main.c           # 原生 Win32 GUI 界面
│       ├── cli_main.c           # 命令行测试与自动化校验入口
│       ├── app.rc / app.manifest / resource.h
├── docs\
│   └── PORTING.md               # Linux / Android / 单片机移植指南
├── CMakeLists.txt               # 跨平台 CMake 构建脚本
├── build_windows.bat            # Windows 一键编译脚本
└── dist\
    ├── PiBench_x64.exe          # 成品 x86_64 Windows GUI 软件（静态链接，零依赖）
    └── PiBench_cli.exe          # 命令行验证工具
```

## 构建方法

在安装有 LLVM-MinGW (`clang`) 或 MinGW-w64 (`gcc`) 的环境中运行：
```bat
build_windows.bat
```
输出成品位于 `dist\PiBench_x64.exe`。

前面的描述都是Gemini写的啦，后面的这部分才是我自己写的。做这个也不是有什么天马行空的想法，也不是有什么惊天动地的技术，也没有解决什么重要问题，做这个单纯就是想试试Gemini能力怎么样。没想到Gemini就用了免费订阅大概一周的额度就做出来了，做的还挺完善的，有点震惊，大概很快我也就没什么用了，成为只能依赖AI的废人了吧（悲）。
我让Gemini做了能适配多个平台的核心代码，然后编译了一个Windows版本的成品，Gemini好像是写了移植说明，你如果有需要可以让你的AI帮你看看。其他的代码和文件我大抵也是不太懂的，毕竟这个项目纯AI无手工，我也就学过一点点C语言，没啥软件开发经验，你也可以让你的AI帮你看看。至于软件有没有啥漏洞，至少我试用了好像没大的问题，那应该是没啥大问题的。
