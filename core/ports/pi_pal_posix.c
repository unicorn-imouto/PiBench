/**
 * @file pi_pal_posix.c
 * @brief Reference POSIX PAL implementation for Linux and Android (NDK).
 *
 * Uses clock_gettime(CLOCK_MONOTONIC), pthread, and sched_setaffinity().
 * On Linux, reads /sys/devices/system/cpu/cpuN/topology/core_id to accurately
 * group SMT siblings into physical cores.
 */
#if defined(__linux__) || defined(__ANDROID__) || defined(__unix__)

#define _GNU_SOURCE
#include "../pi_pal.h"

#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

struct PiThreadHandle {
    pthread_t thread;
    PiThreadFunc fn;
    void *arg;
    const PiCpuTopology *topo;
    int32_t physical_id;
    int use_all_logical_in_core;
};

static int read_int_file(const char *path, int *out_val) {
    FILE *fp = fopen(path, "r");
    if (!fp) return -1;
    int ok = (fscanf(fp, "%d", out_val) == 1);
    fclose(fp);
    return ok ? 0 : -1;
}

int pi_pal_get_topology(PiCpuTopology *out_topo) {
    memset(out_topo, 0, sizeof(*out_topo));
    long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
    if (ncpu <= 0) ncpu = 1;
    if (ncpu > PI_MAX_CORES) ncpu = PI_MAX_CORES;
    out_topo->logical_core_count = (uint32_t)ncpu;

#if defined(__ANDROID__)
    snprintf(out_topo->cpu_name, sizeof(out_topo->cpu_name), "Android ARM/x86 CPU (%ld cores)", ncpu);
#else
    snprintf(out_topo->cpu_name, sizeof(out_topo->cpu_name), "Linux CPU (%ld logical)", ncpu);
    FILE *fp = fopen("/proc/cpuinfo", "r");
    if (fp) {
        char line[256];
        while (fgets(line, sizeof(line), fp)) {
            if (strncmp(line, "model name", 10) == 0) {
                char *colon = strchr(line, ':');
                if (colon) {
                    colon++;
                    while (*colon == ' ' || *colon == '\t') colon++;
                    size_t len = strlen(colon);
                    while (len > 0 && (colon[len - 1] == '\n' || colon[len - 1] == '\r')) colon[--len] = '\0';
                    snprintf(out_topo->cpu_name, sizeof(out_topo->cpu_name), "%s", colon);
                    break;
                }
            }
        }
        fclose(fp);
    }
#endif

    int pkg_ids[PI_MAX_CORES];
    int core_ids[PI_MAX_CORES];
    uint32_t phys_count = 0;

    for (long cpu = 0; cpu < ncpu; cpu++) {
        char path[128];
        int pkg = 0, cid = (int)cpu;
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%ld/topology/physical_package_id", cpu);
        read_int_file(path, &pkg);
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%ld/topology/core_id", cpu);
        read_int_file(path, &cid);

        int found = -1;
        for (uint32_t i = 0; i < phys_count; i++) {
            if (pkg_ids[i] == pkg && core_ids[i] == cid) {
                found = (int)i;
                break;
            }
        }
        if (found < 0 && phys_count < PI_MAX_CORES) {
            found = (int)phys_count;
            pkg_ids[phys_count] = pkg;
            core_ids[phys_count] = cid;
            out_topo->cores[phys_count].physical_id = phys_count;
            out_topo->cores[phys_count].processor_group = 0;
            phys_count++;
        }
        if (found >= 0) {
            PiPhysicalCoreInfo *c = &out_topo->cores[found];
            if (c->logical_count < PI_MAX_SMT_PER_CORE) {
                c->logical_ids[c->logical_count++] = (uint32_t)cpu;
            }
            if (cpu < 64) {
                c->affinity_mask |= (1ULL << (uint32_t)cpu);
            }
        }
    }

    out_topo->physical_core_count = phys_count ? phys_count : 1;
    return 0;
}

uint64_t pi_pal_time_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

void pi_pal_sleep_ms(uint32_t ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000U;
    ts.tv_nsec = (long)(ms % 1000U) * 1000000L;
    nanosleep(&ts, NULL);
}

void *pi_pal_malloc(size_t size) { return malloc(size); }
void *pi_pal_calloc(size_t count, size_t size) { return calloc(count, size); }
void *pi_pal_realloc(void *ptr, size_t size) { return realloc(ptr, size); }
void  pi_pal_free(void *ptr) { free(ptr); }

int pi_pal_pin_current_thread(const PiCpuTopology *topo,
                              int32_t physical_id,
                              int use_all_logical_in_core) {
    if (!topo || physical_id < 0) return 0;
    const PiPhysicalCoreInfo *target = NULL;
    for (uint32_t i = 0; i < topo->physical_core_count; i++) {
        if ((int32_t)topo->cores[i].physical_id == physical_id) {
            target = &topo->cores[i];
            break;
        }
    }
    if (!target || target->logical_count == 0) return -1;

    cpu_set_t set;
    CPU_ZERO(&set);
    if (use_all_logical_in_core) {
        for (uint32_t i = 0; i < target->logical_count; i++) {
            CPU_SET(target->logical_ids[i], &set);
        }
    } else {
        CPU_SET(target->logical_ids[0], &set);
    }
    return sched_setaffinity(0, sizeof(set), &set);
}

static void *posix_trampoline(void *p) {
    PiThreadHandle *h = (PiThreadHandle *)p;
    if (h->physical_id >= 0) {
        pi_pal_pin_current_thread(h->topo, h->physical_id, h->use_all_logical_in_core);
    }
    return h->fn(h->arg);
}

PiThreadHandle *pi_pal_thread_create_pinned(PiThreadFunc fn,
                                            void *arg,
                                            const PiCpuTopology *topo,
                                            int32_t physical_id,
                                            int use_all_logical_in_core) {
    PiThreadHandle *h = (PiThreadHandle *)calloc(1, sizeof(PiThreadHandle));
    if (!h) return NULL;
    h->fn = fn;
    h->arg = arg;
    h->topo = topo;
    h->physical_id = physical_id;
    h->use_all_logical_in_core = use_all_logical_in_core;
    if (pthread_create(&h->thread, NULL, posix_trampoline, h) != 0) {
        free(h);
        return NULL;
    }
    return h;
}

void pi_pal_thread_join(PiThreadHandle *handle) {
    if (!handle) return;
    pthread_join(handle->thread, NULL);
    free(handle);
}

uint64_t pi_pal_atomic_add_u64(volatile uint64_t *ptr, uint64_t val) {
    return __atomic_add_fetch(ptr, val, __ATOMIC_SEQ_CST);
}

uint64_t pi_pal_atomic_load_u64(volatile const uint64_t *ptr) {
    return __atomic_load_n(ptr, __ATOMIC_SEQ_CST);
}

void pi_pal_atomic_store_u64(volatile uint64_t *ptr, uint64_t val) {
    __atomic_store_n(ptr, val, __ATOMIC_SEQ_CST);
}

void pi_pal_atomic_store_i32(volatile int32_t *ptr, int32_t val) {
    __atomic_store_n(ptr, val, __ATOMIC_SEQ_CST);
}

int32_t pi_pal_atomic_load_i32(volatile const int32_t *ptr) {
    return __atomic_load_n(ptr, __ATOMIC_SEQ_CST);
}

#endif /* POSIX */
