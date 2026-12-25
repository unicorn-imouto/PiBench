/**
 * @file pi_bench.c
 * @brief Portable Chudnovsky Binary Splitting Pi benchmark engine (pure C99).
 *
 * Chudnovsky formula:
 *   1 / pi = 12 * sum_{k=0}^{inf} (-1)^k * (6k)! * (13591409 + 545140134*k)
 *            / ( (3k)! * (k!)^3 * 640320^(3k + 3/2) )
 *
 * Binary splitting recurrence over term range [a, b):
 *   P(a, a+1) = (6a - 5)(2a - 1)(6a - 1)   (with P = 1 for a == 0)
 *   Q(a, a+1) = a^3 * C3_OVER_24           (with Q = 1 for a == 0)
 *   T(a, a+1) = P * (13591409 + 545140134*a), negated if a is odd
 *
 * Combining [a, m) and [m, b):
 *   P = P_left * P_right
 *   Q = Q_left * Q_right
 *   T = T_left * Q_right + P_left * T_right   (signed arithmetic)
 */
#include "pi_bench.h"
#include "pi_bigint.h"
#include <string.h>

#define CHUD_A          13591409ULL
#define CHUD_B          545140134ULL
#define CHUD_C          640320ULL
/* C^3 / 24 = 640320^3 / 24 = 10939058860032000 */
#define CHUD_C3_OVER_24 10939058860032000ULL

#if PI_CFG_MCU
#define DEFAULT_BLOCK_TERMS 64U
#else
#define DEFAULT_BLOCK_TERMS 256U
#endif

/* =========================================================================
 * Signed BigInt Wrapper (only needed for Chudnovsky T accumulator)
 * ========================================================================= */

typedef struct PiSignedBigInt {
    PiBigInt mag;
    int      neg; /* 0 = non-negative, 1 = negative */
} PiSignedBigInt;

static void sbi_init(PiSignedBigInt *s) {
    pi_bi_init(&s->mag);
    s->neg = 0;
}

static void sbi_free(PiSignedBigInt *s) {
    pi_bi_free(&s->mag);
    s->neg = 0;
}

/* dst = a + b */
static int sbi_add(PiSignedBigInt *dst, const PiSignedBigInt *a, const PiSignedBigInt *b) {
    if (pi_bi_is_zero(&a->mag)) {
        if (pi_bi_copy(&dst->mag, &b->mag) != 0) return -1;
        dst->neg = pi_bi_is_zero(&b->mag) ? 0 : b->neg;
        return 0;
    }
    if (pi_bi_is_zero(&b->mag)) {
        if (pi_bi_copy(&dst->mag, &a->mag) != 0) return -1;
        dst->neg = a->neg;
        return 0;
    }
    if (a->neg == b->neg) {
        if (pi_bi_add(&dst->mag, &a->mag, &b->mag) != 0) return -1;
        dst->neg = a->neg;
    } else {
        int cmp = pi_bi_cmp(&a->mag, &b->mag);
        if (cmp == 0) {
            dst->mag.len = 0;
            dst->neg = 0;
        } else if (cmp > 0) {
            if (pi_bi_sub(&dst->mag, &a->mag, &b->mag) != 0) return -1;
            dst->neg = a->neg;
        } else {
            if (pi_bi_sub(&dst->mag, &b->mag, &a->mag) != 0) return -1;
            dst->neg = b->neg;
        }
    }
    return 0;
}

/* =========================================================================
 * Chudnovsky Binary Splitting Core
 * ========================================================================= */

typedef struct BsResult {
    PiBigInt       P;
    PiBigInt       Q;
    PiSignedBigInt T;
} BsResult;

static void bs_init(BsResult *r) {
    pi_bi_init(&r->P);
    pi_bi_init(&r->Q);
    sbi_init(&r->T);
}

static void bs_free(BsResult *r) {
    pi_bi_free(&r->P);
    pi_bi_free(&r->Q);
    sbi_free(&r->T);
}

/**
 * Compute Chudnovsky binary-splitting product/sum over term range [a, b).
 * Checks optional cancel token & deadline_ns so long blocks stop promptly.
 */
static int chudnovsky_bs(uint64_t a,
                         uint64_t b,
                         BsResult *out,
                         volatile int32_t *stop_flag,
                         uint64_t deadline_ns) {
    if (stop_flag && pi_pal_atomic_load_i32(stop_flag)) {
        return 1; /* cancelled */
    }
    if (deadline_ns > 0 && (b - a) >= 64 && pi_pal_time_ns() >= deadline_ns) {
        return 1; /* deadline reached */
    }

    if (b - a == 1) {
        if (a == 0) {
            if (pi_bi_set_u32(&out->P, 1) != 0) return -1;
            if (pi_bi_set_u32(&out->Q, 1) != 0) return -1;
            if (pi_bi_set_u64(&out->T.mag, CHUD_A) != 0) return -1;
            out->T.neg = 0;
        } else {
            /* P = (6a - 5) * (2a - 1) * (6a - 1) */
            uint64_t f1 = 6ULL * a - 5ULL;
            uint64_t f2 = 2ULL * a - 1ULL;
            uint64_t f3 = 6ULL * a - 1ULL;
            PiBigInt tmp;
            pi_bi_init(&tmp);
            if (pi_bi_set_u64(&out->P, f1) != 0 ||
                pi_bi_set_u64(&tmp, f2) != 0 ||
                pi_bi_mul(&out->P, &out->P, &tmp) != 0 ||
                pi_bi_set_u64(&tmp, f3) != 0 ||
                pi_bi_mul(&out->P, &out->P, &tmp) != 0) {
                pi_bi_free(&tmp);
                return -1;
            }

            /* Q = a^3 * (C^3 / 24) */
            if (pi_bi_set_u64(&out->Q, a) != 0 ||
                pi_bi_set_u64(&tmp, a) != 0 ||
                pi_bi_mul(&out->Q, &out->Q, &tmp) != 0 ||
                pi_bi_mul(&out->Q, &out->Q, &tmp) != 0 ||
                pi_bi_set_u64(&tmp, CHUD_C3_OVER_24) != 0 ||
                pi_bi_mul(&out->Q, &out->Q, &tmp) != 0) {
                pi_bi_free(&tmp);
                return -1;
            }

            /* T = P * (A + B*a), negative when a is odd */
            uint64_t coeff = CHUD_A + CHUD_B * a;
            if (pi_bi_set_u64(&tmp, coeff) != 0 ||
                pi_bi_mul(&out->T.mag, &out->P, &tmp) != 0) {
                pi_bi_free(&tmp);
                return -1;
            }
            out->T.neg = (a & 1ULL) ? 1 : 0;
            pi_bi_free(&tmp);
        }
        return 0;
    }

    uint64_t m = a + (b - a) / 2;
    BsResult left, right;
    bs_init(&left);
    bs_init(&right);

    int rc = chudnovsky_bs(a, m, &left, stop_flag, deadline_ns);
    if (rc != 0) goto cleanup;

    rc = chudnovsky_bs(m, b, &right, stop_flag, deadline_ns);
    if (rc != 0) goto cleanup;

    /* T = T_left * Q_right + P_left * T_right */
    PiSignedBigInt term1, term2;
    sbi_init(&term1);
    sbi_init(&term2);

    if (pi_bi_mul(&term1.mag, &left.T.mag, &right.Q) != 0) { rc = -1; goto cleanup_t; }
    term1.neg = pi_bi_is_zero(&term1.mag) ? 0 : left.T.neg;

    if (pi_bi_mul(&term2.mag, &left.P, &right.T.mag) != 0) { rc = -1; goto cleanup_t; }
    term2.neg = pi_bi_is_zero(&term2.mag) ? 0 : right.T.neg;

    if (sbi_add(&out->T, &term1, &term2) != 0) { rc = -1; goto cleanup_t; }
    if (pi_bi_mul(&out->P, &left.P, &right.P) != 0) { rc = -1; goto cleanup_t; }
    if (pi_bi_mul(&out->Q, &left.Q, &right.Q) != 0) { rc = -1; goto cleanup_t; }

cleanup_t:
    sbi_free(&term1);
    sbi_free(&term2);
cleanup:
    bs_free(&left);
    bs_free(&right);
    return rc;
}

/* =========================================================================
 * Public API: Compute Actual Pi String (for verification & display)
 * ========================================================================= */

int pi_compute_pi_string(size_t digits, char *out_buf, size_t buf_size) {
    if (!out_buf || buf_size < digits + 4) {
        return -1;
    }
    if (digits == 0) {
        out_buf[0] = '3';
        out_buf[1] = '\0';
        return 0;
    }

    uint64_t terms = (uint64_t)((double)digits / PI_CHUDNOVSKY_DIGITS_PER_TERM) + 2ULL;
    size_t extra_limbs = 3;
    size_t scale_limbs = (digits + PI_LIMB_DIGITS - 1) / PI_LIMB_DIGITS + extra_limbs;

    BsResult bs;
    PiBigInt sqrt_arg, sqrt_val, numer, pi_scaled;
    bs_init(&bs);
    pi_bi_init(&sqrt_arg);
    pi_bi_init(&sqrt_val);
    pi_bi_init(&numer);
    pi_bi_init(&pi_scaled);

    int rc = chudnovsky_bs(0, terms, &bs, NULL, 0);
    if (rc != 0) goto done;

    /* Compute sqrt(10005 * BASE^(2 * scale_limbs)) */
    if (pi_bi_set_u32(&sqrt_arg, 10005U) != 0) { rc = -1; goto done; }
    if (pi_bi_shl_limbs(&sqrt_arg, &sqrt_arg, 2 * scale_limbs) != 0) { rc = -1; goto done; }
    if (pi_bi_isqrt(&sqrt_val, &sqrt_arg) != 0) { rc = -1; goto done; }

    /* pi * BASE^scale_limbs = Q * 426880 * sqrt(10005 * BASE^(2*scale_limbs)) / T */
    if (pi_bi_mul_u32(&numer, &bs.Q, 426880U) != 0) { rc = -1; goto done; }
    if (pi_bi_mul(&numer, &numer, &sqrt_val) != 0) { rc = -1; goto done; }
    if (pi_bi_div(&pi_scaled, &numer, &bs.T.mag) != 0) { rc = -1; goto done; }

    /* Format raw digits ("314159265...") and insert decimal point after '3' */
    size_t raw_cap = digits + extra_limbs * PI_LIMB_DIGITS + 16;
    char *raw = (char *)pi_pal_malloc(raw_cap);
    if (!raw) { rc = -1; goto done; }
    size_t raw_len = pi_bi_to_dec(&pi_scaled, raw, raw_cap);
    if (raw_len < digits + 1) {
        pi_pal_free(raw);
        rc = -1;
        goto done;
    }

    out_buf[0] = raw[0];
    out_buf[1] = '.';
    memcpy(out_buf + 2, raw + 1, digits);
    out_buf[2 + digits] = '\0';
    pi_pal_free(raw);

done:
    bs_free(&bs);
    pi_bi_free(&sqrt_arg);
    pi_bi_free(&sqrt_val);
    pi_bi_free(&numer);
    pi_bi_free(&pi_scaled);
    return rc;
}

int pi_bench_self_test(void) {
    static const char *expected =
        "3.14159265358979323846264338327950288419716939937510"
        "58209749445923078164062862089986280348253421170679";
    char buf[128];
    if (pi_compute_pi_string(100, buf, sizeof(buf)) != 0) {
        return -1;
    }
    return (strcmp(buf, expected) == 0) ? 0 : -2;
}

/* =========================================================================
 * Public API: Benchmark Configuration & Execution
 * ========================================================================= */

void pi_bench_config_default(PiBenchConfig *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->mode = PI_MODE_SINGLE_CORE;
    cfg->duration_ms = (uint32_t)PI_DEFAULT_DURATION_MS;
    cfg->block_terms = 0; /* auto */
    cfg->core_count = 1;
    cfg->physical_core_ids[0] = 0;
    cfg->use_all_logical_in_core = 0;
}

double pi_bench_format_score(uint64_t decimal_digits, PiScoreScale scale) {
    if (scale == PI_SCORE_DIV_10M) {
        return (double)decimal_digits / PI_SCALE_10M;
    }
    return (double)decimal_digits / PI_SCALE_100K;
}

typedef struct BenchSharedState {
    volatile uint64_t next_term;
    volatile uint64_t terms_done;
    volatile uint64_t blocks_done;
    volatile uint64_t checksum;
    volatile int32_t  stop_flag;
    uint64_t          deadline_ns;
    uint32_t          block_terms;
    PiBenchCancelToken *cancel;
} BenchSharedState;

static void run_worker_loop(BenchSharedState *st) {
    BsResult bs;
    bs_init(&bs);

    while (!pi_pal_atomic_load_i32(&st->stop_flag)) {
        if (st->cancel && pi_pal_atomic_load_i32(&st->cancel->cancelled)) {
            pi_pal_atomic_store_i32(&st->stop_flag, 1);
            break;
        }
        uint64_t now = pi_pal_time_ns();
        if (now >= st->deadline_ns) {
            pi_pal_atomic_store_i32(&st->stop_flag, 1);
            break;
        }

        uint64_t start_term = pi_pal_atomic_add_u64(&st->next_term, st->block_terms) - st->block_terms;
        /* Keep term index bounded cleanly so blocks remain uniform and cache-friendly
         * while computing genuine Chudnovsky binary splitting intervals.
         * Every block advances through [0, 65536) term windows deterministically. */
        uint64_t win_start = start_term % 65536ULL;
        uint64_t win_end = win_start + st->block_terms;

        int rc = chudnovsky_bs(win_start, win_end, &bs, &st->stop_flag, st->deadline_ns);
        if (rc == 1) {
            break; /* stopped cleanly at deadline or cancel */
        }
        if (rc != 0) {
            pi_pal_atomic_store_i32(&st->stop_flag, 1);
            break;
        }

        uint64_t block_chk = 0;
        if (bs.T.mag.len > 0) {
            block_chk = (uint64_t)bs.T.mag.d[bs.T.mag.len - 1] ^
                        ((uint64_t)bs.T.mag.d[0] << 32) ^
                        (uint64_t)bs.T.mag.len;
        }
        pi_pal_atomic_add_u64(&st->checksum, block_chk);
        pi_pal_atomic_add_u64(&st->terms_done, st->block_terms);
        pi_pal_atomic_add_u64(&st->blocks_done, 1);

        bs.P.len = 0;
        bs.Q.len = 0;
        bs.T.mag.len = 0;
    }

    bs_free(&bs);
}

#if PI_CFG_ENABLE_THREADS
typedef struct WorkerArgs {
    BenchSharedState *shared;
} WorkerArgs;

static void *worker_thread_entry(void *arg) {
    WorkerArgs *wa = (WorkerArgs *)arg;
    run_worker_loop(wa->shared);
    return NULL;
}
#endif

int pi_bench_run(const PiCpuTopology *topo,
                 const PiBenchConfig *cfg,
                 PiBenchCancelToken *cancel,
                 PiProgressCallback cb,
                 void *user_data,
                 PiBenchResult *out_res) {
    if (!topo || !cfg || !out_res) return -1;
    memset(out_res, 0, sizeof(*out_res));

    uint32_t duration_ms = cfg->duration_ms ? cfg->duration_ms : (uint32_t)PI_DEFAULT_DURATION_MS;
    uint32_t block_terms = cfg->block_terms ? cfg->block_terms : DEFAULT_BLOCK_TERMS;

    uint32_t core_count = 1;
    uint32_t core_ids[PI_MAX_CORES];

    if (cfg->mode == PI_MODE_SINGLE_CORE) {
        core_count = 1;
        core_ids[0] = (cfg->core_count > 0) ? cfg->physical_core_ids[0] : 0;
    } else {
        if (cfg->core_count == 0) {
            core_count = topo->physical_core_count ? topo->physical_core_count : 1;
            if (core_count > PI_MAX_CORES) core_count = PI_MAX_CORES;
            for (uint32_t i = 0; i < core_count; i++) {
                core_ids[i] = topo->cores[i].physical_id;
            }
        } else {
            core_count = (cfg->core_count > PI_MAX_CORES) ? PI_MAX_CORES : cfg->core_count;
            for (uint32_t i = 0; i < core_count; i++) {
                core_ids[i] = cfg->physical_core_ids[i];
            }
        }
    }

#if !PI_CFG_ENABLE_THREADS
    /* Bare-metal MCU single-core path */
    core_count = 1;
#endif

    BenchSharedState shared;
    memset(&shared, 0, sizeof(shared));
    shared.block_terms = block_terms;
    shared.cancel = cancel;

    uint64_t start_ns = pi_pal_time_ns();
    shared.deadline_ns = start_ns + (uint64_t)duration_ms * 1000000ULL;

#if PI_CFG_ENABLE_THREADS
    PiThreadHandle *threads[PI_MAX_CORES];
    WorkerArgs args[PI_MAX_CORES];
    memset(threads, 0, sizeof(threads));

    uint32_t spawned = 0;
    for (uint32_t i = 0; i < core_count; i++) {
        args[i].shared = &shared;
        threads[i] = pi_pal_thread_create_pinned(worker_thread_entry,
                                                 &args[i],
                                                 topo,
                                                 (int32_t)core_ids[i],
                                                 cfg->use_all_logical_in_core);
        if (threads[i]) {
            spawned++;
        }
    }

    if (spawned == 0) {
        out_res->error_code = -2;
        return -2;
    }

    /* Coordinator loop: emit live progress updates until deadline or cancel */
    while (1) {
        uint64_t now_ns = pi_pal_time_ns();
        uint64_t elapsed_ms = (now_ns - start_ns) / 1000000ULL;
        if (cancel && pi_pal_atomic_load_i32(&cancel->cancelled)) {
            pi_pal_atomic_store_i32(&shared.stop_flag, 1);
            out_res->cancelled = 1;
            break;
        }
        if (now_ns >= shared.deadline_ns) {
            pi_pal_atomic_store_i32(&shared.stop_flag, 1);
            break;
        }
        if (pi_pal_atomic_load_i32(&shared.stop_flag)) {
            break;
        }

        if (cb) {
            uint64_t t_done = pi_pal_atomic_load_u64(&shared.terms_done);
            uint64_t b_done = pi_pal_atomic_load_u64(&shared.blocks_done);
            uint64_t digits = (uint64_t)((double)t_done * PI_CHUDNOVSKY_DIGITS_PER_TERM);
            double sec = (elapsed_ms > 0) ? ((double)elapsed_ms / 1000.0) : 0.001;
            PiBenchProgress p;
            p.elapsed_ms = (elapsed_ms > duration_ms) ? duration_ms : elapsed_ms;
            p.duration_ms = duration_ms;
            p.terms_completed = t_done;
            p.blocks_completed = b_done;
            p.decimal_digits = digits;
            p.digits_per_sec = (double)digits / sec;
            p.score_100k = pi_bench_format_score(digits, PI_SCORE_DIV_100K);
            p.score_10m = pi_bench_format_score(digits, PI_SCORE_DIV_10M);
            p.running = 1;
            cb(&p, user_data);
        }
        pi_pal_sleep_ms(100);
    }

    for (uint32_t i = 0; i < core_count; i++) {
        if (threads[i]) {
            pi_pal_thread_join(threads[i]);
        }
    }
#else
    (void)core_ids;
    (void)cb;
    (void)user_data;
    run_worker_loop(&shared);
#endif

    uint64_t end_ns = pi_pal_time_ns();
    uint64_t total_ms = (end_ns - start_ns) / 1000000ULL;
    uint64_t final_terms = pi_pal_atomic_load_u64(&shared.terms_done);
    uint64_t final_blocks = pi_pal_atomic_load_u64(&shared.blocks_done);
    uint64_t final_digits = (uint64_t)((double)final_terms * PI_CHUDNOVSKY_DIGITS_PER_TERM);
    double sec = (total_ms > 0) ? ((double)total_ms / 1000.0) : 0.001;

    out_res->error_code = 0;
    out_res->mode = cfg->mode;
    out_res->cores_used = core_count;
    out_res->elapsed_ms = total_ms;
    out_res->terms_completed = final_terms;
    out_res->blocks_completed = final_blocks;
    out_res->decimal_digits = final_digits;
    out_res->digits_per_sec = (double)final_digits / sec;
    out_res->score_100k = pi_bench_format_score(final_digits, PI_SCORE_DIV_100K);
    out_res->score_10m = pi_bench_format_score(final_digits, PI_SCORE_DIV_10M);
    out_res->checksum = pi_pal_atomic_load_u64(&shared.checksum);

    if (cb) {
        PiBenchProgress p;
        p.elapsed_ms = total_ms;
        p.duration_ms = duration_ms;
        p.terms_completed = final_terms;
        p.blocks_completed = final_blocks;
        p.decimal_digits = final_digits;
        p.digits_per_sec = out_res->digits_per_sec;
        p.score_100k = out_res->score_100k;
        p.score_10m = out_res->score_10m;
        p.running = 0;
        cb(&p, user_data);
    }

    return 0;
}
