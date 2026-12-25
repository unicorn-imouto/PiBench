/**
 * @file cli_main.c
 * @brief Lightweight CLI runner for automated verification & headless benchmarking.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../core/pi_bench.h"

static void on_progress(const PiBenchProgress *p, void *user_data) {
    (void)user_data;
    if (p->running) {
        printf("\r[%5.1f / %.1f s] 位数: %llu | 速度: %.0f 位/秒 | 十万分: %.2f | 千万分: %.4f   ",
               (double)p->elapsed_ms / 1000.0,
               (double)p->duration_ms / 1000.0,
               (unsigned long long)p->decimal_digits,
               p->digits_per_sec,
               p->score_100k,
               p->score_10m);
        fflush(stdout);
    }
}

int main(int argc, char **argv) {
    int do_selftest = 0;
    int multi = 0;
    uint32_t duration_ms = 5000;
    int single_core_id = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--selftest") == 0) do_selftest = 1;
        else if (strcmp(argv[i], "--multi") == 0) multi = 1;
        else if (strcmp(argv[i], "--single") == 0) multi = 0;
        else if (strcmp(argv[i], "--core") == 0 && i + 1 < argc) single_core_id = atoi(argv[++i]);
        else if (strcmp(argv[i], "--ms") == 0 && i + 1 < argc) duration_ms = (uint32_t)atoi(argv[++i]);
    }

    if (do_selftest) {
        int rc = pi_bench_self_test();
        if (rc == 0) {
            printf("SELF_TEST PASS: 100 digits of Pi match exact reference.\n");
            char buf[64];
            if (pi_compute_pi_string(40, buf, sizeof(buf)) == 0) {
                printf("Pi(40) = %s\n", buf);
            }
            return 0;
        }
        printf("SELF_TEST FAIL (code %d)\n", rc);
        return 1;
    }

    PiCpuTopology topo;
    if (pi_pal_get_topology(&topo) != 0) {
        fprintf(stderr, "Failed to query CPU topology.\n");
        return 1;
    }

    printf("CPU: %s\n", topo.cpu_name);
    printf("Physical cores: %u | Logical processors: %u\n",
           topo.physical_core_count, topo.logical_core_count);

    PiBenchConfig cfg;
    pi_bench_config_default(&cfg);
    cfg.mode = multi ? PI_MODE_MULTI_CORE : PI_MODE_SINGLE_CORE;
    cfg.duration_ms = duration_ms;
    if (multi) {
        cfg.core_count = 0; /* all physical cores */
    } else {
        cfg.core_count = 1;
        cfg.physical_core_ids[0] = (uint32_t)single_core_id;
    }

    PiBenchResult res;
    if (pi_bench_run(&topo, &cfg, NULL, on_progress, NULL, &res) != 0) {
        fprintf(stderr, "\nBenchmark failed (code %d).\n", res.error_code);
        return 1;
    }

    printf("\n=== DONE ===\n");
    printf("Mode: %s | Cores used: %u | Elapsed: %llu ms\n",
           res.mode == PI_MODE_MULTI_CORE ? "Multi-Core" : "Single-Core",
           res.cores_used,
           (unsigned long long)res.elapsed_ms);
    printf("Blocks: %llu | Terms: %llu | Digits: %llu\n",
           (unsigned long long)res.blocks_completed,
           (unsigned long long)res.terms_completed,
           (unsigned long long)res.decimal_digits);
    printf("Score (/100k 十万): %.4f\n", res.score_100k);
    printf("Score (/10M  千万): %.6f\n", res.score_10m);
    printf("Speed: %.0f digits/s | Checksum: 0x%016llX\n",
           res.digits_per_sec,
           (unsigned long long)res.checksum);
    return 0;
}
