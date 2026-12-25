/**
 * @file pi_bigint.h
 * @brief Portable unsigned big-integer arithmetic (base 10^8) in pure C99.
 *
 * Uses uint32_t limbs in base PI_LIMB_BASE (10^8), storing 8 decimal digits per
 * limb in little-endian limb order (d[0] is least significant).
 * Supports schoolbook, Karatsuba, and 2-prime NTT multiplication.
 */
#ifndef PI_BIGINT_H
#define PI_BIGINT_H

#include <stddef.h>
#include <stdint.h>
#include "pi_config.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PiBigInt {
    uint32_t *d;    /* Little-endian limbs, each in [0, PI_LIMB_BASE - 1] */
    size_t    len;  /* Active limb count (0 represents value zero) */
    size_t    cap;  /* Allocated limb capacity */
} PiBigInt;

/* Lifecycle */
void pi_bi_init(PiBigInt *a);
void pi_bi_free(PiBigInt *a);
int  pi_bi_reserve(PiBigInt *a, size_t cap);
void pi_bi_trim(PiBigInt *a);
int  pi_bi_copy(PiBigInt *dst, const PiBigInt *src);
void pi_bi_swap(PiBigInt *a, PiBigInt *b);

/* Assignment */
int pi_bi_set_u32(PiBigInt *a, uint32_t val);
int pi_bi_set_u64(PiBigInt *a, uint64_t val);
int pi_bi_is_zero(const PiBigInt *a);

/* Comparison: returns -1 if a < b, 0 if a == b, +1 if a > b */
int pi_bi_cmp(const PiBigInt *a, const PiBigInt *b);

/* Limb shift (multiply/divide by PI_LIMB_BASE^k = 10^(8*k)) */
int pi_bi_shl_limbs(PiBigInt *dst, const PiBigInt *src, size_t k);

/* Addition & subtraction (for sub, assumes a >= b) */
int pi_bi_add(PiBigInt *dst, const PiBigInt *a, const PiBigInt *b);
int pi_bi_sub(PiBigInt *dst, const PiBigInt *a, const PiBigInt *b);

/* Multiplication */
int pi_bi_mul_u32(PiBigInt *dst, const PiBigInt *a, uint32_t m);
int pi_bi_mul(PiBigInt *dst, const PiBigInt *a, const PiBigInt *b);

/* Integer division: dst = floor(a / b). Returns 0 on success. */
int pi_bi_div_u32(PiBigInt *dst, const PiBigInt *a, uint32_t m, uint32_t *rem_out);
int pi_bi_div(PiBigInt *dst, const PiBigInt *a, const PiBigInt *b);

/* Integer square root of N * 10^(8*frac_limbs*2) or plain floor(sqrt(a)) */
int pi_bi_isqrt(PiBigInt *dst, const PiBigInt *a);

/* Decimal formatting: writes up to buf_size-1 chars (including null terminator).
 * Formats integer big-int with exact decimal digits. */
size_t pi_bi_to_dec(const PiBigInt *a, char *buf, size_t buf_size);

/* Number of decimal digits (0 returns 1). */
size_t pi_bi_dec_digits(const PiBigInt *a);

/* Optional: compute reciprocal / division with Newton's method for large operands */
int pi_bi_div_fast(PiBigInt *dst, const PiBigInt *a, const PiBigInt *b);

#ifdef __cplusplus
}
#endif

#endif /* PI_BIGINT_H */
