/**
 * @file pi_pal.h
 * @brief Platform Abstraction Layer (PAL) for portable Pi Benchmark core.
 *
 * To port this benchmark to a new OS or microcontroller, implement these
 * functions in a single source file (e.g. pi_pal_linux.c, pi_pal_mcu.c)
 * and link it with the core source files.
 */
#ifndef PI_PAL_H
#define PI_PAL_H

#include <stddef.h>
#include <stdint.h>
#include "pi_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * CPU Topology Description
 * ========================================================================= */

/**
 * Describes a single physical CPU core and its associated logical processors.
 * On non-SMT cores (or MCUs), logical_count is 1.
 */
typedef struct PiPhysicalCoreInfo {
    uint32_t physical_id;                           /* 0-based core index */
    uint32_t processor_group;                       /* Windows group ID (0 on POSIX/MCU) */
    uint64_t affinity_mask;                         /* Bitmask of logical CPUs in this core */
    uint32_t logical_ids[PI_MAX_SMT_PER_CORE];      /* Logical CPU indices belonging to this core */
    uint32_t logical_count;                         /* Number of valid entries in logical_ids */
    uint8_t  efficiency_class;                      /* 0 = standard/E-core, >0 = P-core (if known) */
} PiPhysicalCoreInfo;

typedef struct PiCpuTopology {
    char     cpu_name[128];                         /* Human-readable CPU model name */
    uint32_t physical_core_count;                   /* Total physical cores detected */
    uint32_t logical_core_count;                    /* Total logical processors detected */
    PiPhysicalCoreInfo cores[PI_MAX_CORES];
} PiCpuTopology;

/**
 * Query system CPU topology (physical cores and logical threads per core).
 * Returns 0 on success, non-zero on error.
 */
int pi_pal_get_topology(PiCpuTopology *out_topo);

/* =========================================================================
 * High-Resolution Monotonic Timer
 * ========================================================================= */

/**
 * Return monotonic elapsed time in nanoseconds from an arbitrary epoch.
 * Must be thread-safe and never jump backward.
 */
uint64_t pi_pal_time_ns(void);

/**
 * Optional millisecond sleep (may be a no-op or busy-wait on bare-metal MCU).
 */
void pi_pal_sleep_ms(uint32_t ms);

/* =========================================================================
 * Memory Allocation
 * ========================================================================= */

void *pi_pal_malloc(size_t size);
void *pi_pal_calloc(size_t count, size_t size);
void *pi_pal_realloc(void *ptr, size_t size);
void  pi_pal_free(void *ptr);

/* =========================================================================
 * Threading & CPU Affinity (optional on MCU when PI_CFG_ENABLE_THREADS == 0)
 * ========================================================================= */

typedef void *(*PiThreadFunc)(void *arg);
typedef struct PiThreadHandle PiThreadHandle;

/**
 * Spawn a thread bound to a specific physical core (or unbound if physical_id < 0).
 * If use_all_logical_in_core != 0, binds to all SMT siblings of that physical core;
 * otherwise binds to the primary logical CPU of that physical core.
 * Returns NULL on failure.
 */
PiThreadHandle *pi_pal_thread_create_pinned(PiThreadFunc fn,
                                            void *arg,
                                            const PiCpuTopology *topo,
                                            int32_t physical_id,
                                            int use_all_logical_in_core);

/**
 * Wait for thread termination and release handle resources.
 */
void pi_pal_thread_join(PiThreadHandle *handle);

/**
 * Pin the currently executing thread to the given physical core.
 * Returns 0 on success, non-zero on failure.
 */
int pi_pal_pin_current_thread(const PiCpuTopology *topo,
                              int32_t physical_id,
                              int use_all_logical_in_core);

/* =========================================================================
 * Atomics / Synchronization Helpers
 * ========================================================================= */

/**
 * Portable atomic add-and-fetch for 64-bit unsigned counters.
 */
uint64_t pi_pal_atomic_add_u64(volatile uint64_t *ptr, uint64_t val);
uint64_t pi_pal_atomic_load_u64(volatile const uint64_t *ptr);
void     pi_pal_atomic_store_u64(volatile uint64_t *ptr, uint64_t val);
void     pi_pal_atomic_store_i32(volatile int32_t *ptr, int32_t val);
int32_t  pi_pal_atomic_load_i32(volatile const int32_t *ptr);

#ifdef __cplusplus
}
#endif

#endif /* PI_PAL_H */
