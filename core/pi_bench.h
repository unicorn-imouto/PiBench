/**
 * @file pi_bench.h
 * @brief Public API for the portable Pi calculation CPU benchmark engine.
 *
 * Uses the Chudnovsky series with Binary Splitting and pure-integer arbitrary
 * precision arithmetic (no external libraries, zero floating-point drift).
 */
#ifndef PI_BENCH_H
#define PI_BENCH_H

#include <stddef.h>
#include <stdint.h>
#include "pi_config.h"
#include "pi_pal.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Benchmark mode selection */
typedef enum PiBenchMode {
    PI_MODE_SINGLE_CORE = 0,  /* Run on a single user-specified physical core */
    PI_MODE_MULTI_CORE  = 1   /* Run across selected physical cores (or all)  */
} PiBenchMode;

/** Score display scale selection */
typedef enum PiScoreScale {
    PI_SCORE_DIV_100K = 0,    /* Divide decimal digits by 100,000 (十万)   */
    PI_SCORE_DIV_10M  = 1     /* Divide decimal digits by 10,000,000 (千万) */
} PiScoreScale;

/** Configuration for a benchmark run */
typedef struct PiBenchConfig {
    PiBenchMode mode;
    uint32_t    duration_ms;                /* Benchmark duration (default 30000 ms) */
    uint32_t    block_terms;                /* Chudnovsky terms per work unit (0 = auto) */
    uint32_t    core_count;                 /* Number of entries in physical_core_ids */
    uint32_t    physical_core_ids[PI_MAX_CORES];
    int         use_all_logical_in_core;    /* 0 = pin 1 thread to primary logical CPU of core */
} PiBenchConfig;

/** Live progress snapshot passed to the optional progress callback */
typedef struct PiBenchProgress {
    uint64_t elapsed_ms;
    uint64_t duration_ms;
    uint64_t terms_completed;
    uint64_t blocks_completed;
    uint64_t decimal_digits;        /* Total decimal digits after point computed so far */
    double   digits_per_sec;        /* Instant/average throughput (digits / sec) */
    double   score_100k;            /* decimal_digits / 100,000 */
    double   score_10m;             /* decimal_digits / 10,000,000 */
    int      running;
} PiBenchProgress;

/** Final benchmark result */
typedef struct PiBenchResult {
    int         error_code;         /* 0 = success, non-zero = error */
    PiBenchMode mode;
    uint32_t    cores_used;
    uint64_t    elapsed_ms;
    uint64_t    terms_completed;
    uint64_t    blocks_completed;
    uint64_t    decimal_digits;     /* Baseline score: digits after decimal point */
    double      digits_per_sec;
    double      score_100k;         /* 十万挡位分数 */
    double      score_10m;          /* 千万挡位分数 */
    uint64_t    checksum;           /* Deterministic integrity checksum of T limbs */
    int         cancelled;
} PiBenchResult;

/** Progress callback invoked periodically from the coordinator loop */
typedef void (*PiProgressCallback)(const PiBenchProgress *progress, void *user_data);

/** Control handle for cancellation from another thread (e.g. GUI Stop button) */
typedef struct PiBenchCancelToken {
    volatile int32_t cancelled;
} PiBenchCancelToken;

/**
 * Initialize a PiBenchConfig with sensible defaults (30s, single-core on core 0).
 */
void pi_bench_config_default(PiBenchConfig *cfg);

/**
 * Run the Pi benchmark synchronously (call from a worker thread in GUI apps).
 *
 * @param topo      CPU topology returned by pi_pal_get_topology().
 * @param cfg       Benchmark configuration.
 * @param cancel    Optional cancellation token (may be NULL).
 * @param cb        Optional progress callback (may be NULL).
 * @param user_data Opaque pointer passed to cb.
 * @param out_res   Receives final benchmark result.
 * @return 0 on success, non-zero on error.
 */
int pi_bench_run(const PiCpuTopology *topo,
                 const PiBenchConfig *cfg,
                 PiBenchCancelToken *cancel,
                 PiProgressCallback cb,
                 void *user_data,
                 PiBenchResult *out_res);

/**
 * Helper: convert raw decimal digits to scaled score for the chosen tier.
 */
double pi_bench_format_score(uint64_t decimal_digits, PiScoreScale scale);

/**
 * Compute actual decimal digits of Pi ("3.14159265...") using the exact same
 * Chudnovsky Binary Splitting core, for verification and display.
 *
 * @param digits    Number of digits after the decimal point to compute.
 * @param out_buf   Output buffer (must hold at least digits + 4 bytes).
 * @param buf_size  Size of out_buf in bytes.
 * @return 0 on success, non-zero on error.
 */
int pi_compute_pi_string(size_t digits, char *out_buf, size_t buf_size);

/**
 * Self-test: computes 100 decimal digits of Pi and compares against known digits.
 * Returns 0 if exact match, non-zero on mismatch or error.
 */
int pi_bench_self_test(void);

#ifdef __cplusplus
}
#endif

#endif /* PI_BENCH_H */
