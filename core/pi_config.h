/**
 * @file pi_config.h
 * @brief Compile-time configuration for the portable Pi Benchmark core.
 *
 * This header has zero OS dependencies and works across Windows, Linux,
 * Android (NDK), and bare-metal/RTOS microcontrollers (ARM Cortex-M, RISC-V).
 */
#ifndef PI_CONFIG_H
#define PI_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

/* Version info */
#define PI_BENCH_VERSION_MAJOR 1
#define PI_BENCH_VERSION_MINOR 0
#define PI_BENCH_VERSION_PATCH 0
#define PI_BENCH_VERSION_STR   "1.0.0"

/* Default benchmark duration in milliseconds (30 seconds) */
#define PI_DEFAULT_DURATION_MS 30000ULL

/* Score display divisors */
#define PI_SCALE_100K 100000.0      /* 十万挡位 (divide digits by 100,000) */
#define PI_SCALE_10M  10000000.0    /* 千万挡位 (divide digits by 10,000,000) */

/*
 * Platform profile flags (override via compiler flags -DPI_CFG_MCU=1, etc.)
 *
 * PI_CFG_MCU=1:
 *   - Enables minimal memory footprint defaults
 *   - Disables threading unless PI_CFG_ENABLE_THREADS is explicitly set to 1
 *   - Uses smaller schoolbook/Karatsuba thresholds
 */
#ifndef PI_CFG_MCU
#define PI_CFG_MCU 0
#endif

#ifndef PI_CFG_ENABLE_THREADS
#if PI_CFG_MCU
#define PI_CFG_ENABLE_THREADS 0
#else
#define PI_CFG_ENABLE_THREADS 1
#endif
#endif

/* Enable NTT (Number Theoretic Transform) fast multiplication for large bigints.
 * On very tiny MCUs (< 64 KB RAM), set -DPI_CFG_ENABLE_NTT=0 to save code/RAM. */
#ifndef PI_CFG_ENABLE_NTT
#if PI_CFG_MCU
#define PI_CFG_ENABLE_NTT 0
#else
#define PI_CFG_ENABLE_NTT 1
#endif
#endif

/* Maximum number of physical/logical CPU cores tracked in topology struct. */
#ifndef PI_MAX_CORES
#if PI_CFG_MCU
#define PI_MAX_CORES 8
#else
#define PI_MAX_CORES 256
#endif
#endif

/* Maximum threads per physical core (SMT/Hyper-Threading siblings). */
#ifndef PI_MAX_SMT_PER_CORE
#define PI_MAX_SMT_PER_CORE 8
#endif

/* Big-integer internal limb base: 10^8 (8 decimal digits per uint32_t limb).
 * Splits cleanly into two base-10^4 digits for 2-prime NTT. */
#define PI_LIMB_BASE   100000000U
#define PI_LIMB_DIGITS 8

/* Multiplication algorithm crossover thresholds (in base-10^8 limbs). */
#ifndef PI_KARATSUBA_THRESHOLD
#define PI_KARATSUBA_THRESHOLD 32
#endif

#ifndef PI_NTT_THRESHOLD
#define PI_NTT_THRESHOLD 160
#endif

/* Exact digits per Chudnovsky series term: log10(640320^3 / (24*6*2*6)) */
#define PI_CHUDNOVSKY_DIGITS_PER_TERM 14.1816474627254776555

#ifdef __cplusplus
}
#endif

#endif /* PI_CONFIG_H */
