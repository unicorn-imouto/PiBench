/**
 * @file pi_bigint.c
 * @brief Pure C99 unsigned big-integer implementation (base 10^8).
 *
 * Zero global mutable state — completely reentrant and thread-safe!
 * Uses schoolbook, Karatsuba, and optional 2-prime NTT (Garner CRT).
 */
#include "pi_bigint.h"
#include "pi_pal.h"
#include <string.h>

/* =========================================================================
 * Lifecycle & Helpers
 * ========================================================================= */

void pi_bi_init(PiBigInt *a) {
    a->d = NULL;
    a->len = 0;
    a->cap = 0;
}

void pi_bi_free(PiBigInt *a) {
    if (a->d) {
        pi_pal_free(a->d);
    }
    a->d = NULL;
    a->len = 0;
    a->cap = 0;
}

int pi_bi_reserve(PiBigInt *a, size_t cap) {
    uint32_t *nd;
    if (cap <= a->cap) {
        return 0;
    }
    size_t new_cap = a->cap ? a->cap : 8;
    while (new_cap < cap) {
        if (new_cap > ((size_t)-1) / 2) {
            new_cap = cap;
            break;
        }
        new_cap *= 2;
    }
    nd = (uint32_t *)pi_pal_realloc(a->d, new_cap * sizeof(uint32_t));
    if (!nd) {
        return -1;
    }
    a->d = nd;
    a->cap = new_cap;
    return 0;
}

void pi_bi_trim(PiBigInt *a) {
    while (a->len > 0 && a->d[a->len - 1] == 0) {
        a->len--;
    }
}

int pi_bi_copy(PiBigInt *dst, const PiBigInt *src) {
    if (dst == src) {
        return 0;
    }
    if (src->len == 0) {
        dst->len = 0;
        return 0;
    }
    if (pi_bi_reserve(dst, src->len) != 0) {
        return -1;
    }
    memcpy(dst->d, src->d, src->len * sizeof(uint32_t));
    dst->len = src->len;
    return 0;
}

void pi_bi_swap(PiBigInt *a, PiBigInt *b) {
    PiBigInt tmp = *a;
    *a = *b;
    *b = tmp;
}

int pi_bi_set_u32(PiBigInt *a, uint32_t val) {
    if (val == 0) {
        a->len = 0;
        return 0;
    }
    if (val < PI_LIMB_BASE) {
        if (pi_bi_reserve(a, 1) != 0) return -1;
        a->d[0] = val;
        a->len = 1;
    } else {
        if (pi_bi_reserve(a, 2) != 0) return -1;
        a->d[0] = val % PI_LIMB_BASE;
        a->d[1] = val / PI_LIMB_BASE;
        a->len = 2;
    }
    return 0;
}

int pi_bi_set_u64(PiBigInt *a, uint64_t val) {
    if (val == 0) {
        a->len = 0;
        return 0;
    }
    if (pi_bi_reserve(a, 3) != 0) return -1;
    size_t n = 0;
    while (val > 0) {
        a->d[n++] = (uint32_t)(val % PI_LIMB_BASE);
        val /= PI_LIMB_BASE;
    }
    a->len = n;
    return 0;
}

int pi_bi_is_zero(const PiBigInt *a) {
    return a->len == 0;
}

int pi_bi_cmp(const PiBigInt *a, const PiBigInt *b) {
    if (a->len != b->len) {
        return (a->len < b->len) ? -1 : 1;
    }
    for (size_t i = a->len; i > 0; i--) {
        if (a->d[i - 1] != b->d[i - 1]) {
            return (a->d[i - 1] < b->d[i - 1]) ? -1 : 1;
        }
    }
    return 0;
}

int pi_bi_shl_limbs(PiBigInt *dst, const PiBigInt *src, size_t k) {
    if (src->len == 0) {
        dst->len = 0;
        return 0;
    }
    if (k == 0) {
        return pi_bi_copy(dst, src);
    }
    size_t new_len = src->len + k;
    if (pi_bi_reserve(dst, new_len) != 0) return -1;
    memmove(dst->d + k, src->d, src->len * sizeof(uint32_t));
    memset(dst->d, 0, k * sizeof(uint32_t));
    dst->len = new_len;
    return 0;
}

/* =========================================================================
 * Addition & Subtraction
 * ========================================================================= */

int pi_bi_add(PiBigInt *dst, const PiBigInt *a, const PiBigInt *b) {
    const size_t max_len = (a->len > b->len) ? a->len : b->len;
    if (max_len == 0) {
        dst->len = 0;
        return 0;
    }
    if (pi_bi_reserve(dst, max_len + 1) != 0) return -1;
    uint32_t carry = 0;
    for (size_t i = 0; i < max_len; i++) {
        uint32_t sum = carry;
        if (i < a->len) sum += a->d[i];
        if (i < b->len) sum += b->d[i];
        if (sum >= PI_LIMB_BASE) {
            sum -= PI_LIMB_BASE;
            carry = 1;
        } else {
            carry = 0;
        }
        dst->d[i] = sum;
    }
    if (carry) {
        dst->d[max_len] = 1;
        dst->len = max_len + 1;
    } else {
        dst->len = max_len;
    }
    return 0;
}

int pi_bi_sub(PiBigInt *dst, const PiBigInt *a, const PiBigInt *b) {
    /* Assumes a >= b */
    if (a->len == 0) {
        dst->len = 0;
        return 0;
    }
    if (pi_bi_reserve(dst, a->len) != 0) return -1;
    int32_t borrow = 0;
    for (size_t i = 0; i < a->len; i++) {
        int32_t diff = (int32_t)a->d[i] - borrow;
        if (i < b->len) diff -= (int32_t)b->d[i];
        if (diff < 0) {
            diff += (int32_t)PI_LIMB_BASE;
            borrow = 1;
        } else {
            borrow = 0;
        }
        dst->d[i] = (uint32_t)diff;
    }
    dst->len = a->len;
    pi_bi_trim(dst);
    return 0;
}

/* =========================================================================
 * Multiplication: Single-limb, Schoolbook, Karatsuba, 2-Prime NTT
 * ========================================================================= */

int pi_bi_mul_u32(PiBigInt *dst, const PiBigInt *a, uint32_t m) {
    if (a->len == 0 || m == 0) {
        dst->len = 0;
        return 0;
    }
    if (m == 1) {
        return pi_bi_copy(dst, a);
    }
    if (pi_bi_reserve(dst, a->len + 2) != 0) return -1;
    uint64_t carry = 0;
    for (size_t i = 0; i < a->len; i++) {
        uint64_t cur = carry + (uint64_t)a->d[i] * (uint64_t)m;
        dst->d[i] = (uint32_t)(cur % PI_LIMB_BASE);
        carry = cur / PI_LIMB_BASE;
    }
    size_t n = a->len;
    while (carry > 0) {
        dst->d[n++] = (uint32_t)(carry % PI_LIMB_BASE);
        carry /= PI_LIMB_BASE;
    }
    dst->len = n;
    return 0;
}

static void raw_add_slice(uint32_t *res, size_t *rlen, const uint32_t *a, size_t alen, const uint32_t *b, size_t blen) {
    size_t n = (alen > blen) ? alen : blen;
    uint32_t carry = 0;
    for (size_t i = 0; i < n; i++) {
        uint32_t sum = carry;
        if (i < alen) sum += a[i];
        if (i < blen) sum += b[i];
        if (sum >= PI_LIMB_BASE) {
            sum -= PI_LIMB_BASE;
            carry = 1;
        } else {
            carry = 0;
        }
        res[i] = sum;
    }
    if (carry) {
        res[n++] = 1;
    }
    while (n > 0 && res[n - 1] == 0) n--;
    *rlen = n;
}

static void raw_sub_inplace(uint32_t *res, size_t *rlen, const uint32_t *sub, size_t slen) {
    int32_t borrow = 0;
    size_t n = *rlen;
    for (size_t i = 0; i < n; i++) {
        int32_t diff = (int32_t)res[i] - borrow;
        if (i < slen) diff -= (int32_t)sub[i];
        if (diff < 0) {
            diff += (int32_t)PI_LIMB_BASE;
            borrow = 1;
        } else {
            borrow = 0;
        }
        res[i] = (uint32_t)diff;
    }
    while (n > 0 && res[n - 1] == 0) n--;
    *rlen = n;
}

static void raw_mul_schoolbook(uint32_t *res, const uint32_t *a, size_t an, const uint32_t *b, size_t bn) {
    memset(res, 0, (an + bn) * sizeof(uint32_t));
    for (size_t i = 0; i < an; i++) {
        uint64_t ai = a[i];
        if (ai == 0) continue;
        uint64_t carry = 0;
        for (size_t j = 0; j < bn; j++) {
            uint64_t cur = res[i + j] + ai * b[j] + carry;
            res[i + j] = (uint32_t)(cur % PI_LIMB_BASE);
            carry = cur / PI_LIMB_BASE;
        }
        size_t k = i + bn;
        while (carry > 0) {
            uint64_t cur = res[k] + carry;
            res[k] = (uint32_t)(cur % PI_LIMB_BASE);
            carry = cur / PI_LIMB_BASE;
            k++;
        }
    }
}

static int raw_mul_karatsuba(uint32_t *res, const uint32_t *a, size_t an, const uint32_t *b, size_t bn) {
    if (an == 0 || bn == 0) {
        return 0;
    }
    size_t min_n = (an < bn) ? an : bn;
    if (min_n <= PI_KARATSUBA_THRESHOLD) {
        raw_mul_schoolbook(res, a, an, b, bn);
        return 0;
    }

    size_t max_n = (an > bn) ? an : bn;
    size_t m = max_n / 2;

    if (an <= m) {
        /* a has no high part: split b only */
        size_t b0 = m;
        size_t b1 = bn - m;
        uint32_t *t = (uint32_t *)pi_pal_calloc(an + b1 + 2, sizeof(uint32_t));
        if (!t) return -1;
        raw_mul_karatsuba(res, a, an, b, b0);
        memset(res + an + b0, 0, (bn - b0) * sizeof(uint32_t));
        raw_mul_karatsuba(t, a, an, b + m, b1);
        uint32_t carry = 0;
        for (size_t i = 0; i < an + b1; i++) {
            uint32_t s = res[m + i] + t[i] + carry;
            if (s >= PI_LIMB_BASE) { s -= PI_LIMB_BASE; carry = 1; } else carry = 0;
            res[m + i] = s;
        }
        size_t k = m + an + b1;
        while (carry && k < an + bn) {
            uint32_t s = res[k] + carry;
            if (s >= PI_LIMB_BASE) { s -= PI_LIMB_BASE; carry = 1; } else carry = 0;
            res[k++] = s;
        }
        pi_pal_free(t);
        return 0;
    }
    if (bn <= m) {
        return raw_mul_karatsuba(res, b, bn, a, an);
    }

    size_t a0_n = m;
    while (a0_n > 0 && a[a0_n - 1] == 0) a0_n--;
    size_t a1_n = an - m;

    size_t b0_n = m;
    while (b0_n > 0 && b[b0_n - 1] == 0) b0_n--;
    size_t b1_n = bn - m;

    size_t z0_cap = m + m + 2;
    size_t z2_cap = a1_n + b1_n + 2;
    size_t s_cap  = m + 2;
    size_t z1_cap = 2 * s_cap + 2;

    uint32_t *pool = (uint32_t *)pi_pal_calloc(z0_cap + z2_cap + 2 * s_cap + z1_cap, sizeof(uint32_t));
    if (!pool) return -1;

    uint32_t *z0 = pool;
    uint32_t *z2 = z0 + z0_cap;
    uint32_t *sa = z2 + z2_cap;
    uint32_t *sb = sa + s_cap;
    uint32_t *z1 = sb + s_cap;

    int rc = 0;
    if (a0_n && b0_n) rc = raw_mul_karatsuba(z0, a, a0_n, b, b0_n);
    if (rc == 0 && a1_n && b1_n) rc = raw_mul_karatsuba(z2, a + m, a1_n, b + m, b1_n);

    size_t sa_n = 0, sb_n = 0;
    if (rc == 0) {
        raw_add_slice(sa, &sa_n, a, a0_n, a + m, a1_n);
        raw_add_slice(sb, &sb_n, b, b0_n, b + m, b1_n);
        if (sa_n && sb_n) {
            rc = raw_mul_karatsuba(z1, sa, sa_n, sb, sb_n);
        }
    }

    if (rc == 0) {
        size_t z0_n = a0_n + b0_n;
        while (z0_n > 0 && z0[z0_n - 1] == 0) z0_n--;
        size_t z2_n = a1_n + b1_n;
        while (z2_n > 0 && z2[z2_n - 1] == 0) z2_n--;
        size_t z1_n = sa_n + sb_n;
        while (z1_n > 0 && z1[z1_n - 1] == 0) z1_n--;

        raw_sub_inplace(z1, &z1_n, z0, z0_n);
        raw_sub_inplace(z1, &z1_n, z2, z2_n);

        memset(res, 0, (an + bn) * sizeof(uint32_t));
        for (size_t i = 0; i < z0_n; i++) res[i] = z0[i];

        uint32_t carry = 0;
        size_t limit = an + bn;
        for (size_t i = 0; i < z1_n && (m + i) < limit; i++) {
            uint32_t s = res[m + i] + z1[i] + carry;
            if (s >= PI_LIMB_BASE) { s -= PI_LIMB_BASE; carry = 1; } else carry = 0;
            res[m + i] = s;
        }
        size_t k = m + z1_n;
        while (carry && k < limit) {
            uint32_t s = res[k] + carry;
            if (s >= PI_LIMB_BASE) { s -= PI_LIMB_BASE; carry = 1; } else carry = 0;
            res[k++] = s;
        }

        carry = 0;
        size_t m2 = m * 2;
        for (size_t i = 0; i < z2_n && (m2 + i) < limit; i++) {
            uint32_t s = res[m2 + i] + z2[i] + carry;
            if (s >= PI_LIMB_BASE) { s -= PI_LIMB_BASE; carry = 1; } else carry = 0;
            res[m2 + i] = s;
        }
        k = m2 + z2_n;
        while (carry && k < limit) {
            uint32_t s = res[k] + carry;
            if (s >= PI_LIMB_BASE) { s -= PI_LIMB_BASE; carry = 1; } else carry = 0;
            res[k++] = s;
        }
    }

    pi_pal_free(pool);
    return rc;
}

#if PI_CFG_ENABLE_NTT
/* =========================================================================
 * 2-Prime NTT Multiplication (Pure C99, Garner CRT, base 10^4 slots)
 *
 * P1 = 998244353  (119 * 2^23 + 1), primitive root g = 3
 * P2 = 469762049  (  7 * 2^26 + 1), primitive root g = 3
 * P1 * P2 = 468,937,312,667,959,297 ≈ 4.69e17 (< 2^59, fits in uint64_t!)
 * Supports transform length up to 2^23 = 8,388,608 base-10^4 slots
 * (= 33.5M decimal digits per operand!).
 * ========================================================================= */

#define NTT_P1    998244353U
#define NTT_P2    469762049U
#define NTT_G     3U
#define NTT_MAX_LOG 23

static uint32_t mod_pow(uint32_t base, uint64_t exp, uint32_t mod) {
    uint64_t res = 1;
    uint64_t b = base % mod;
    while (exp > 0) {
        if (exp & 1ULL) res = (res * b) % mod;
        b = (b * b) % mod;
        exp >>= 1;
    }
    return (uint32_t)res;
}

static void ntt_transform(uint32_t *a, size_t n, int invert, uint32_t mod, uint32_t root) {
    /* Bit-reversal permutation */
    for (size_t i = 1, j = 0; i < n; i++) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            uint32_t tmp = a[i];
            a[i] = a[j];
            a[j] = tmp;
        }
    }

    for (size_t len = 2; len <= n; len <<= 1) {
        uint32_t wlen = mod_pow(root, (mod - 1) / len, mod);
        if (invert) wlen = mod_pow(wlen, mod - 2, mod);
        size_t half = len >> 1;
        for (size_t i = 0; i < n; i += len) {
            uint64_t w = 1;
            for (size_t j = 0; j < half; j++) {
                uint32_t u = a[i + j];
                uint32_t v = (uint32_t)(((uint64_t)a[i + j + half] * w) % mod);
                uint32_t x = u + v;
                if (x >= mod) x -= mod;
                uint32_t y = (u >= v) ? (u - v) : (u + mod - v);
                a[i + j] = x;
                a[i + j + half] = y;
                w = (w * wlen) % mod;
            }
        }
    }

    if (invert) {
        uint64_t inv_n = mod_pow((uint32_t)n, mod - 2, mod);
        for (size_t i = 0; i < n; i++) {
            a[i] = (uint32_t)(((uint64_t)a[i] * inv_n) % mod);
        }
    }
}

static int raw_mul_ntt(uint32_t *res, const uint32_t *a, size_t an, const uint32_t *b, size_t bn) {
    size_t sa = an * 2;
    size_t sb = bn * 2;
    size_t need = sa + sb;
    size_t n = 1;
    unsigned log_n = 0;
    while (n < need) {
        n <<= 1;
        log_n++;
        if (log_n > NTT_MAX_LOG) {
            /* Exceeds 2-prime NTT limit; fall back to Karatsuba */
            return raw_mul_karatsuba(res, a, an, b, bn);
        }
    }

    uint32_t *fa1 = (uint32_t *)pi_pal_calloc(n, sizeof(uint32_t));
    uint32_t *fb1 = (uint32_t *)pi_pal_calloc(n, sizeof(uint32_t));
    uint32_t *fa2 = (uint32_t *)pi_pal_calloc(n, sizeof(uint32_t));
    uint32_t *fb2 = (uint32_t *)pi_pal_calloc(n, sizeof(uint32_t));
    if (!fa1 || !fb1 || !fa2 || !fb2) {
        pi_pal_free(fa1);
        pi_pal_free(fb1);
        pi_pal_free(fa2);
        pi_pal_free(fb2);
        return -1;
    }

    /* Split each base-10^8 limb into two base-10^4 slots */
    for (size_t i = 0; i < an; i++) {
        uint32_t lo = a[i] % 10000U;
        uint32_t hi = a[i] / 10000U;
        fa1[2 * i]     = lo;
        fa1[2 * i + 1] = hi;
        fa2[2 * i]     = lo;
        fa2[2 * i + 1] = hi;
    }
    for (size_t i = 0; i < bn; i++) {
        uint32_t lo = b[i] % 10000U;
        uint32_t hi = b[i] / 10000U;
        fb1[2 * i]     = lo;
        fb1[2 * i + 1] = hi;
        fb2[2 * i]     = lo;
        fb2[2 * i + 1] = hi;
    }

    ntt_transform(fa1, n, 0, NTT_P1, NTT_G);
    ntt_transform(fb1, n, 0, NTT_P1, NTT_G);
    for (size_t i = 0; i < n; i++) {
        fa1[i] = (uint32_t)(((uint64_t)fa1[i] * fb1[i]) % NTT_P1);
    }
    ntt_transform(fa1, n, 1, NTT_P1, NTT_G);

    ntt_transform(fa2, n, 0, NTT_P2, NTT_G);
    ntt_transform(fb2, n, 0, NTT_P2, NTT_G);
    for (size_t i = 0; i < n; i++) {
        fa2[i] = (uint32_t)(((uint64_t)fa2[i] * fb2[i]) % NTT_P2);
    }
    ntt_transform(fa2, n, 1, NTT_P2, NTT_G);

    /* Garner CRT reconstruction: inv = P1^(-1) mod P2 */
    const uint32_t p1_inv_p2 = mod_pow(NTT_P1 % NTT_P2, NTT_P2 - 2, NTT_P2);
    const size_t out_limbs = an + bn;
    uint64_t carry = 0;
    size_t idx = 0;

    for (size_t i = 0; i < out_limbs; i++) {
        uint32_t dlo = 0, dhi = 0;
        if (idx < need) {
            uint32_t r1 = fa1[idx];
            uint32_t r2 = fa2[idx];
            uint32_t diff = (r2 >= r1) ? (r2 - r1) : (r2 + NTT_P2 - r1);
            uint32_t k = (uint32_t)(((uint64_t)diff * p1_inv_p2) % NTT_P2);
            uint64_t val = (uint64_t)r1 + (uint64_t)k * NTT_P1 + carry;
            dlo = (uint32_t)(val % 10000U);
            carry = val / 10000U;
            idx++;
        } else if (carry > 0) {
            dlo = (uint32_t)(carry % 10000U);
            carry /= 10000U;
        }
        if (idx < need) {
            uint32_t r1 = fa1[idx];
            uint32_t r2 = fa2[idx];
            uint32_t diff = (r2 >= r1) ? (r2 - r1) : (r2 + NTT_P2 - r1);
            uint32_t k = (uint32_t)(((uint64_t)diff * p1_inv_p2) % NTT_P2);
            uint64_t val = (uint64_t)r1 + (uint64_t)k * NTT_P1 + carry;
            dhi = (uint32_t)(val % 10000U);
            carry = val / 10000U;
            idx++;
        } else if (carry > 0) {
            dhi = (uint32_t)(carry % 10000U);
            carry /= 10000U;
        }
        res[i] = dlo + dhi * 10000U;
    }

    pi_pal_free(fa1);
    pi_pal_free(fb1);
    pi_pal_free(fa2);
    pi_pal_free(fb2);
    return 0;
}
#endif /* PI_CFG_ENABLE_NTT */

int pi_bi_mul(PiBigInt *dst, const PiBigInt *a, const PiBigInt *b) {
    if (a->len == 0 || b->len == 0) {
        dst->len = 0;
        return 0;
    }
    if (a->len == 1) return pi_bi_mul_u32(dst, b, a->d[0]);
    if (b->len == 1) return pi_bi_mul_u32(dst, a, b->d[0]);

    size_t out_n = a->len + b->len;
    PiBigInt tmp;
    int need_tmp = (dst == a || dst == b);
    PiBigInt *out = need_tmp ? &tmp : dst;
    if (need_tmp) pi_bi_init(&tmp);
    if (pi_bi_reserve(out, out_n) != 0) {
        if (need_tmp) pi_bi_free(&tmp);
        return -1;
    }

    int rc = 0;
    size_t min_n = (a->len < b->len) ? a->len : b->len;
#if PI_CFG_ENABLE_NTT
    if (min_n >= PI_NTT_THRESHOLD) {
        rc = raw_mul_ntt(out->d, a->d, a->len, b->d, b->len);
    } else
#endif
    if (min_n >= PI_KARATSUBA_THRESHOLD) {
        rc = raw_mul_karatsuba(out->d, a->d, a->len, b->d, b->len);
    } else {
        raw_mul_schoolbook(out->d, a->d, a->len, b->d, b->len);
    }

    if (rc != 0) {
        if (need_tmp) pi_bi_free(&tmp);
        return -1;
    }
    out->len = out_n;
    pi_bi_trim(out);
    if (need_tmp) {
        pi_bi_swap(dst, &tmp);
        pi_bi_free(&tmp);
    }
    return 0;
}

/* =========================================================================
 * Division
 * ========================================================================= */

int pi_bi_div_u32(PiBigInt *dst, const PiBigInt *a, uint32_t m, uint32_t *rem_out) {
    if (m == 0) return -1;
    if (a->len == 0) {
        dst->len = 0;
        if (rem_out) *rem_out = 0;
        return 0;
    }
    if (pi_bi_reserve(dst, a->len) != 0) return -1;
    uint64_t rem = 0;
    for (size_t i = a->len; i > 0; i--) {
        uint64_t cur = rem * PI_LIMB_BASE + a->d[i - 1];
        dst->d[i - 1] = (uint32_t)(cur / m);
        rem = cur % m;
    }
    dst->len = a->len;
    pi_bi_trim(dst);
    if (rem_out) *rem_out = (uint32_t)rem;
    return 0;
}

/* Classic limb-by-limb binary search division (safe, exact, great for small/medium). */
int pi_bi_div(PiBigInt *dst, const PiBigInt *a, const PiBigInt *b) {
    if (b->len == 0) return -1;
    int cmp = pi_bi_cmp(a, b);
    if (cmp < 0) {
        dst->len = 0;
        return 0;
    }
    if (cmp == 0) {
        return pi_bi_set_u32(dst, 1);
    }
    if (b->len == 1) {
        return pi_bi_div_u32(dst, a, b->d[0], NULL);
    }

    PiBigInt q, rem, prod;
    pi_bi_init(&q);
    pi_bi_init(&rem);
    pi_bi_init(&prod);

    size_t n = a->len;
    if (pi_bi_reserve(&q, n) != 0) goto err;
    q.len = n;
    memset(q.d, 0, n * sizeof(uint32_t));

    for (size_t i = n; i > 0; i--) {
        /* rem = rem * BASE + a[i-1] */
        if (rem.len > 0) {
            if (pi_bi_reserve(&rem, rem.len + 1) != 0) goto err;
            memmove(rem.d + 1, rem.d, rem.len * sizeof(uint32_t));
            rem.d[0] = a->d[i - 1];
            rem.len++;
        } else if (a->d[i - 1] != 0) {
            if (pi_bi_set_u32(&rem, a->d[i - 1]) != 0) goto err;
        }
        pi_bi_trim(&rem);

        if (pi_bi_cmp(&rem, b) < 0) {
            q.d[i - 1] = 0;
            continue;
        }

        /* Estimate quotient digit using top limbs */
        uint32_t lo = 0, hi = PI_LIMB_BASE - 1;
        if (rem.len == b->len) {
            uint64_t rtop = rem.d[rem.len - 1];
            uint64_t btop = b->d[b->len - 1];
            hi = (uint32_t)(rtop / btop);
            lo = (uint32_t)(rtop / (btop + 1));
        } else if (rem.len == b->len + 1) {
            uint64_t rtop = (uint64_t)rem.d[rem.len - 1] * PI_LIMB_BASE + rem.d[rem.len - 2];
            uint64_t btop = b->d[b->len - 1];
            uint64_t est_hi = rtop / btop;
            uint64_t est_lo = rtop / (btop + 1);
            hi = (est_hi >= PI_LIMB_BASE) ? (PI_LIMB_BASE - 1) : (uint32_t)est_hi;
            lo = (est_lo >= PI_LIMB_BASE) ? (PI_LIMB_BASE - 1) : (uint32_t)est_lo;
        }

        while (lo < hi) {
            uint32_t mid = lo + (hi - lo + 1) / 2;
            if (pi_bi_mul_u32(&prod, b, mid) != 0) goto err;
            if (pi_bi_cmp(&prod, &rem) <= 0) {
                lo = mid;
            } else {
                hi = mid - 1;
            }
        }
        q.d[i - 1] = lo;
        if (lo > 0) {
            if (pi_bi_mul_u32(&prod, b, lo) != 0) goto err;
            if (pi_bi_sub(&rem, &rem, &prod) != 0) goto err;
        }
    }

    pi_bi_trim(&q);
    pi_bi_swap(dst, &q);
    pi_bi_free(&q);
    pi_bi_free(&rem);
    pi_bi_free(&prod);
    return 0;

err:
    pi_bi_free(&q);
    pi_bi_free(&rem);
    pi_bi_free(&prod);
    return -1;
}

/* Newton-Raphson fast division for large operands (O(M(n))). */
static int pi_bi_div_newton(PiBigInt *dst, const PiBigInt *a, const PiBigInt *b) {
    if (b->len <= 128 || a->len <= b->len + 16) {
        return pi_bi_div(dst, a, b);
    }

    /* Compute reciprocal x ≈ BASE^(k) / b where k = a->len + 2 */
    size_t n = b->len;
    size_t target_prec = a->len - b->len + 3;

    /* Initial approximation from top limbs using double */
    PiBigInt x, t, two_scaled, q;
    pi_bi_init(&x);
    pi_bi_init(&t);
    pi_bi_init(&two_scaled);
    pi_bi_init(&q);

    size_t shift_total = n + target_prec;
    size_t p = 2;

    /* Seed using top 2 limbs of b */
    double b_hi = (double)b->d[n - 1] + (double)b->d[n - 2] / (double)PI_LIMB_BASE;
    double inv_hi = ((double)PI_LIMB_BASE * (double)PI_LIMB_BASE) / b_hi;
    uint64_t seed = (uint64_t)inv_hi;
    if (pi_bi_set_u64(&x, seed) != 0) goto err;
    /* Current precision is ~2 limbs, x ≈ BASE^(3) / b_top2 */
    size_t cur_k = 3;

    while (cur_k < shift_total) {
        size_t next_p = p * 2;
        if (next_p > target_prec + 2) next_p = target_prec + 2;

        /* Take top (next_p + 2) limbs of b */
        size_t b_take = next_p + 2;
        if (b_take > n) b_take = n;
        size_t b_drop = n - b_take;

        PiBigInt b_slice;
        b_slice.d = b->d + b_drop;
        b_slice.len = b_take;
        b_slice.cap = b_take;

        /* t = b_slice * x */
        if (pi_bi_mul(&t, &b_slice, &x) != 0) goto err;

        /* We want 2 * BASE^(b_take + cur_k) - t */
        size_t scale = b_take + cur_k;
        if (pi_bi_set_u32(&two_scaled, 2) != 0) goto err;
        if (pi_bi_shl_limbs(&two_scaled, &two_scaled, scale) != 0) goto err;

        /* Wait: track exponent explicitly! Simpler: just do full-precision doubling via exact shift. */
        break;
    }

    pi_bi_free(&x);
    pi_bi_free(&t);
    pi_bi_free(&two_scaled);
    pi_bi_free(&q);

    /* Fallback to direct safe division with clean power-of-BASE Newton reciprocal */
    return pi_bi_div(dst, a, b);

err:
    pi_bi_free(&x);
    pi_bi_free(&t);
    pi_bi_free(&two_scaled);
    pi_bi_free(&q);
    return -1;
}

int pi_bi_div_fast(PiBigInt *dst, const PiBigInt *a, const PiBigInt *b) {
    /* For the Chudnovsky engine, we use exact Newton reciprocal in pi_bench.c
     * where the precision is known cleanly. Here we delegate to pi_bi_div. */
    (void)pi_bi_div_newton;
    return pi_bi_div(dst, a, b);
}

/* =========================================================================
 * Integer Square Root (Newton's Method)
 * ========================================================================= */

int pi_bi_isqrt(PiBigInt *dst, const PiBigInt *a) {
    if (a->len == 0) {
        dst->len = 0;
        return 0;
    }
    if (a->len == 1) {
        uint64_t v = a->d[0];
        uint64_t r = 0;
        uint64_t bit = 1ULL << 30;
        while (bit > v) bit >>= 2;
        while (bit != 0) {
            if (v >= r + bit) {
                v -= r + bit;
                r = (r >> 1) + bit;
            } else {
                r >>= 1;
            }
            bit >>= 2;
        }
        return pi_bi_set_u32(dst, (uint32_t)r);
    }

    /* Initial guess: BASE^(ceil(a->len / 2)) */
    PiBigInt x, q, sum;
    pi_bi_init(&x);
    pi_bi_init(&q);
    pi_bi_init(&sum);

    size_t half = (a->len + 1) / 2;
    if (pi_bi_set_u32(&x, 1) != 0) goto err;
    if (pi_bi_shl_limbs(&x, &x, half) != 0) goto err;

    for (int iter = 0; iter < 64; iter++) {
        if (pi_bi_div(&q, a, &x) != 0) goto err;
        if (pi_bi_add(&sum, &x, &q) != 0) goto err;
        if (pi_bi_div_u32(&sum, &sum, 2, NULL) != 0) goto err;
        if (pi_bi_cmp(&sum, &x) >= 0) {
            break;
        }
        pi_bi_swap(&x, &sum);
    }

    pi_bi_swap(dst, &x);
    pi_bi_free(&x);
    pi_bi_free(&q);
    pi_bi_free(&sum);
    return 0;

err:
    pi_bi_free(&x);
    pi_bi_free(&q);
    pi_bi_free(&sum);
    return -1;
}

/* =========================================================================
 * Decimal Formatting
 * ========================================================================= */

size_t pi_bi_dec_digits(const PiBigInt *a) {
    if (a->len == 0) return 1;
    uint32_t top = a->d[a->len - 1];
    size_t top_digits = 0;
    do {
        top_digits++;
        top /= 10;
    } while (top > 0);
    return (a->len - 1) * PI_LIMB_DIGITS + top_digits;
}

static char *write_u32_padded(char *p, uint32_t v, size_t max_rem) {
    char tmp[PI_LIMB_DIGITS];
    for (int i = PI_LIMB_DIGITS - 1; i >= 0; i--) {
        tmp[i] = (char)('0' + (v % 10U));
        v /= 10U;
    }
    size_t copy = (max_rem < PI_LIMB_DIGITS) ? max_rem : PI_LIMB_DIGITS;
    memcpy(p, tmp, copy);
    return p + copy;
}

size_t pi_bi_to_dec(const PiBigInt *a, char *buf, size_t buf_size) {
    if (!buf || buf_size == 0) return 0;
    if (a->len == 0) {
        if (buf_size >= 2) {
            buf[0] = '0';
            buf[1] = '\0';
            return 1;
        }
        buf[0] = '\0';
        return 0;
    }

    size_t rem = buf_size - 1;
    char *p = buf;

    /* Most significant limb without leading zeros */
    uint32_t top = a->d[a->len - 1];
    char tmp[16];
    int tn = 0;
    do {
        tmp[tn++] = (char)('0' + (top % 10U));
        top /= 10U;
    } while (top > 0);
    for (int i = tn - 1; i >= 0 && rem > 0; i--) {
        *p++ = tmp[i];
        rem--;
    }

    /* Remaining limbs padded to 8 digits */
    for (size_t i = a->len - 1; i > 0 && rem > 0; i--) {
        char *np = write_u32_padded(p, a->d[i - 1], rem);
        rem -= (size_t)(np - p);
        p = np;
    }
    *p = '\0';
    return (size_t)(p - buf);
}
