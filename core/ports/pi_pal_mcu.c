/**
 * @file pi_pal_mcu.c
 * @brief Reference bare-metal microcontroller (MCU) PAL template.
 *
 * Compile with:
 *   arm-none-eabi-gcc -O2 -std=c99 -DPI_CFG_MCU=1 -DPI_CFG_ENABLE_THREADS=0 -DPI_CFG_ENABLE_NTT=0
 *
 * Provide your own monotonic timer hook (e.g., HAL_GetTick() * 1000000ULL on STM32,
 * or to_us_since_boot(get_absolute_time()) * 1000ULL on RP2040/Pico).
 */
#if defined(PI_CFG_MCU) && PI_CFG_MCU

#include "../pi_pal.h"
#include <stdlib.h>
#include <string.h>

/* Override this weak hook in your MCU firmware with your hardware timer. */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((weak))
#endif
uint64_t pi_mcu_get_time_ns(void) {
    return 0; /* Replace with DWT->CYCCNT / HAL_GetTick() / systick conversion */
}

int pi_pal_get_topology(PiCpuTopology *out_topo) {
    memset(out_topo, 0, sizeof(*out_topo));
    strncpy(out_topo->cpu_name, "MCU Bare-Metal Core", sizeof(out_topo->cpu_name) - 1);
    out_topo->physical_core_count = 1;
    out_topo->logical_core_count = 1;
    out_topo->cores[0].physical_id = 0;
    out_topo->cores[0].processor_group = 0;
    out_topo->cores[0].affinity_mask = 1ULL;
    out_topo->cores[0].logical_ids[0] = 0;
    out_topo->cores[0].logical_count = 1;
    return 0;
}

uint64_t pi_pal_time_ns(void) {
    return pi_mcu_get_time_ns();
}

void pi_pal_sleep_ms(uint32_t ms) {
    uint64_t start = pi_pal_time_ns();
    uint64_t target = start + (uint64_t)ms * 1000000ULL;
    while (pi_pal_time_ns() < target) {
        /* busy wait */
    }
}

void *pi_pal_malloc(size_t size) { return malloc(size); }
void *pi_pal_calloc(size_t count, size_t size) { return calloc(count, size); }
void *pi_pal_realloc(void *ptr, size_t size) { return realloc(ptr, size); }
void  pi_pal_free(void *ptr) { free(ptr); }

int pi_pal_pin_current_thread(const PiCpuTopology *topo, int32_t physical_id, int use_all) {
    (void)topo; (void)physical_id; (void)use_all;
    return 0;
}

PiThreadHandle *pi_pal_thread_create_pinned(PiThreadFunc fn, void *arg,
                                            const PiCpuTopology *topo,
                                            int32_t physical_id, int use_all) {
    (void)fn; (void)arg; (void)topo; (void)physical_id; (void)use_all;
    return NULL;
}

void pi_pal_thread_join(PiThreadHandle *handle) {
    (void)handle;
}

uint64_t pi_pal_atomic_add_u64(volatile uint64_t *ptr, uint64_t val) {
    uint64_t v = *ptr + val;
    *ptr = v;
    return v;
}

uint64_t pi_pal_atomic_load_u64(volatile const uint64_t *ptr) {
    return *ptr;
}

void pi_pal_atomic_store_u64(volatile uint64_t *ptr, uint64_t val) {
    *ptr = val;
}

void pi_pal_atomic_store_i32(volatile int32_t *ptr, int32_t val) {
    *ptr = val;
}

int32_t pi_pal_atomic_load_i32(volatile const int32_t *ptr) {
    return *ptr;
}

#endif /* PI_CFG_MCU */
