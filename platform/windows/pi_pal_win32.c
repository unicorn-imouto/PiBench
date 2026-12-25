/**
 * @file pi_pal_win32.c
 * @brief Windows x86_64 Platform Abstraction Layer (PAL).
 *
 * Features:
 * - Accurate physical core enumeration via GetLogicalProcessorInformationEx
 *   (properly groups Hyper-Threading/SMT siblings and supports Intel Hybrid
 *   P-core / E-core EfficiencyClass as well as >64-core processor groups).
 * - Exact thread affinity pinning via SetThreadGroupAffinity.
 * - High-resolution monotonic timer via QueryPerformanceCounter.
 * - Lock-free 64-bit / 32-bit atomics via Win32 Interlocked intrinsics.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../core/pi_pal.h"

struct PiThreadHandle {
    HANDLE               handle;
    PiThreadFunc         fn;
    void                *arg;
    const PiCpuTopology *topo;
    int32_t              physical_id;
    int                  use_all_logical_in_core;
};

static double g_qpc_ns_per_tick = 0.0;
static volatile LONG g_qpc_init = 0;

static void ensure_qpc_init(void) {
    if (InterlockedCompareExchange(&g_qpc_init, 1, 0) == 0) {
        LARGE_INTEGER freq;
        QueryPerformanceFrequency(&freq);
        if (freq.QuadPart > 0) {
            g_qpc_ns_per_tick = 1000000000.0 / (double)freq.QuadPart;
        }
        InterlockedExchange(&g_qpc_init, 2);
    } else {
        while (InterlockedCompareExchange(&g_qpc_init, 2, 2) != 2) {
            Sleep(0);
        }
    }
}

static void read_cpu_brand_string(char *buf, size_t buf_size) {
    HKEY hKey = NULL;
    buf[0] = '\0';
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
                      "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                      0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD type = 0;
        DWORD size = (DWORD)buf_size;
        if (RegQueryValueExA(hKey, "ProcessorNameString", NULL, &type, (LPBYTE)buf, &size) == ERROR_SUCCESS) {
            buf[buf_size - 1] = '\0';
            /* Trim leading spaces */
            char *p = buf;
            while (*p == ' ' || *p == '\t') p++;
            if (p != buf) {
                memmove(buf, p, strlen(p) + 1);
            }
            /* Trim trailing spaces */
            size_t len = strlen(buf);
            while (len > 0 && (buf[len - 1] == ' ' || buf[len - 1] == '\t' || buf[len - 1] == '\r' || buf[len - 1] == '\n')) {
                buf[--len] = '\0';
            }
        }
        RegCloseKey(hKey);
    }
    if (buf[0] == '\0') {
        snprintf(buf, buf_size, "x86_64 Windows Processor");
    }
}

int pi_pal_get_topology(PiCpuTopology *out_topo) {
    memset(out_topo, 0, sizeof(*out_topo));
    read_cpu_brand_string(out_topo->cpu_name, sizeof(out_topo->cpu_name));

    DWORD len = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, NULL, &len);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || len == 0) {
        /* Fallback: treat active processors as individual cores */
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        DWORD n = si.dwNumberOfProcessors;
        if (n == 0) n = 1;
        if (n > PI_MAX_CORES) n = PI_MAX_CORES;
        out_topo->physical_core_count = n;
        out_topo->logical_core_count = n;
        for (DWORD i = 0; i < n; i++) {
            out_topo->cores[i].physical_id = i;
            out_topo->cores[i].processor_group = 0;
            out_topo->cores[i].affinity_mask = (i < 64) ? (1ULL << i) : 0;
            out_topo->cores[i].logical_ids[0] = i;
            out_topo->cores[i].logical_count = 1;
            out_topo->cores[i].efficiency_class = 0;
        }
        return 0;
    }

    unsigned char *buffer = (unsigned char *)malloc(len);
    if (!buffer) return -1;

    if (!GetLogicalProcessorInformationEx(RelationProcessorCore,
                                          (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)buffer,
                                          &len)) {
        free(buffer);
        return -1;
    }

    DWORD offset = 0;
    uint32_t phys_idx = 0;
    uint32_t total_logical = 0;

    while (offset < len && phys_idx < PI_MAX_CORES) {
        PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX info =
            (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)(buffer + offset);

        if (info->Relationship == RelationProcessorCore) {
            PiPhysicalCoreInfo *c = &out_topo->cores[phys_idx];
            c->physical_id = phys_idx;
            c->efficiency_class = info->Processor.EfficiencyClass;
            c->logical_count = 0;
            c->affinity_mask = 0;
            c->processor_group = 0;

            if (info->Processor.GroupCount > 0) {
                const GROUP_AFFINITY *ga = &info->Processor.GroupMask[0];
                c->processor_group = ga->Group;
                c->affinity_mask = (uint64_t)ga->Mask;
                for (uint32_t bit = 0; bit < 64; bit++) {
                    if (ga->Mask & ((KAFFINITY)1ULL << bit)) {
                        if (c->logical_count < PI_MAX_SMT_PER_CORE) {
                            c->logical_ids[c->logical_count++] = bit + (uint32_t)ga->Group * 64U;
                        }
                        total_logical++;
                    }
                }
            }
            phys_idx++;
        }

        if (info->Size == 0) break;
        offset += info->Size;
    }

    free(buffer);
    out_topo->physical_core_count = phys_idx ? phys_idx : 1;
    out_topo->logical_core_count = total_logical ? total_logical : out_topo->physical_core_count;
    return 0;
}

uint64_t pi_pal_time_ns(void) {
    ensure_qpc_init();
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (uint64_t)((double)now.QuadPart * g_qpc_ns_per_tick);
}

void pi_pal_sleep_ms(uint32_t ms) {
    Sleep(ms);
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
    if (!target || target->affinity_mask == 0) return -1;

    GROUP_AFFINITY ga;
    memset(&ga, 0, sizeof(ga));
    ga.Group = (WORD)target->processor_group;

    if (use_all_logical_in_core) {
        ga.Mask = (KAFFINITY)target->affinity_mask;
    } else if (target->logical_count > 0) {
        uint32_t bit = target->logical_ids[0] % 64U;
        ga.Mask = (KAFFINITY)(1ULL << bit);
    } else {
        ga.Mask = (KAFFINITY)target->affinity_mask;
    }

    if (!SetThreadGroupAffinity(GetCurrentThread(), &ga, NULL)) {
        return -1;
    }
    return 0;
}

static DWORD WINAPI win32_thread_trampoline(LPVOID param) {
    PiThreadHandle *h = (PiThreadHandle *)param;
    if (h->physical_id >= 0) {
        pi_pal_pin_current_thread(h->topo, h->physical_id, h->use_all_logical_in_core);
    }
    h->fn(h->arg);
    return 0;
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

    h->handle = CreateThread(NULL, 4 * 1024 * 1024, win32_thread_trampoline, h, 0, NULL);
    if (!h->handle) {
        free(h);
        return NULL;
    }
    return h;
}

void pi_pal_thread_join(PiThreadHandle *handle) {
    if (!handle) return;
    WaitForSingleObject(handle->handle, INFINITE);
    CloseHandle(handle->handle);
    free(handle);
}

uint64_t pi_pal_atomic_add_u64(volatile uint64_t *ptr, uint64_t val) {
    return (uint64_t)InterlockedAdd64((volatile LONG64 *)ptr, (LONG64)val);
}

uint64_t pi_pal_atomic_load_u64(volatile const uint64_t *ptr) {
    return (uint64_t)InterlockedCompareExchange64((volatile LONG64 *)ptr, 0, 0);
}

void pi_pal_atomic_store_u64(volatile uint64_t *ptr, uint64_t val) {
    InterlockedExchange64((volatile LONG64 *)ptr, (LONG64)val);
}

void pi_pal_atomic_store_i32(volatile int32_t *ptr, int32_t val) {
    InterlockedExchange((volatile LONG *)ptr, (LONG)val);
}

int32_t pi_pal_atomic_load_i32(volatile const int32_t *ptr) {
    return (int32_t)InterlockedCompareExchange((volatile LONG *)ptr, 0, 0);
}
