# 跨平台移植指南 (PORTING.md)

`core/` 目录下的圆周率基准测试核心引擎使用 **100% 纯标准 C99** 编写，不依赖任何操作系统 API、第三方大数库（如 GMP）或非标准扩展（如 `__int128`）。通过 **PAL（Platform Abstraction Layer，平台抽象层）** 实现与操作系统的完全解耦。

## 1. 架构分层

```text
core/
  pi_config.h       # 编译期配置宏（桌面 vs 单片机、线程开关、NTT 开关）
  pi_pal.h          # 平台抽象层接口定义（移植时只需实现此头文件）
  pi_bigint.h/.c    # 可移植无符号大整数库（基数 10^8，支持竖式 / Karatsuba / 双质数 NTT）
  pi_bench.h/.c     # Chudnovsky 二分分裂基准引擎与校验接口
  ports/
    pi_pal_posix.c  # Linux / Android 参考实现
    pi_pal_mcu.c    # 裸机单片机（MCU）参考实现模板
```

## 2. 移植到 Linux

本项目已提供 `core/ports/pi_pal_posix.c`，使用：
- `clock_gettime(CLOCK_MONOTONIC)` 作为单调高精度计时器
- `pthread_create` / `pthread_join` 作为多线程引擎
- `/sys/devices/system/cpu/cpuN/topology/core_id` 精确识别物理核心与超线程兄弟核
- `sched_setaffinity()` 实现单核/多核物理核心绑核

编译命令示例：
```bash
gcc -std=c99 -O3 -pthread -Icore \
    core/pi_bigint.c core/pi_bench.c core/ports/pi_pal_posix.c \
    platform/windows/cli_main.c -o pi_bench_linux
```

## 3. 移植到 Android (NDK / JNI)

Android 基于 Linux 内核，可以直接复用 `core/ports/pi_pal_posix.c`：
1. 在 Android Studio 的 `CMakeLists.txt` 中引入 `core/pi_bigint.c`、`core/pi_bench.c`、`core/ports/pi_pal_posix.c`。
2. 在 JNI 层（Kotlin/Java 调用）封装以下三个函数即可：
   - `pi_pal_get_topology()` -> 返回手机大核/小核/超大核数量
   - `pi_bench_run()` -> 在后台线程运行并将 `PiProgressCallback` 回调给 UI
   - `pi_bench_self_test()` -> 校验前 100 位圆周率
3. Android 上建议同时留意 `sched_setaffinity` 对 big.LITTLE 架构的绑核效果（通常无需额外修改）。

## 4. 移植到单片机（ARM Cortex-M / RISC-V / STM32 / RP2040 / ESP32）

针对内存受限的单片机，项目已在 `core/pi_config.h` 和 `core/ports/pi_pal_mcu.c` 中预置了裁剪宏：

| 编译宏 | 作用 |
| :--- | :--- |
| `-DPI_CFG_MCU=1` | 启用单片机低内存默认配置，默认块大小降至 64 项 |
| `-DPI_CFG_ENABLE_THREADS=0` | 禁用多线程代码，纯单核运行 |
| `-DPI_CFG_ENABLE_NTT=0` | 禁用 NTT（节省数 KB 代码与临时数组 RAM），仅使用竖式 + Karatsuba |
| `-DPI_MAX_CORES=1` | 缩减拓扑结构体体积 |

只需在你的单片机工程中实现一个函数（覆盖弱符号 `pi_mcu_get_time_ns()`）：
```c
// STM32 HAL 示例
uint64_t pi_mcu_get_time_ns(void) {
    return (uint64_t)HAL_GetTick() * 1000000ULL;
}

// RP2040 Pico SDK 示例
uint64_t pi_mcu_get_time_ns(void) {
    return to_us_since_boot(get_absolute_time()) * 1000ULL;
}
```

编译验证示例（ARM Cortex-M）：
```bash
arm-none-eabi-gcc -std=c99 -O2 -mcpu=cortex-m4 -mthumb \
    -DPI_CFG_MCU=1 -DPI_CFG_ENABLE_THREADS=0 -DPI_CFG_ENABLE_NTT=0 \
    -Icore -c core/pi_bigint.c core/pi_bench.c core/ports/pi_pal_mcu.c
```
