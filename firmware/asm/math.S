/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 AsianMoscow */
/* Этап A05: целочисленная fixed-point математика Q16.16 без libm/soft-float. */

    .section .text.math, "ax", @progbits
    .align 4
    .literal_position

/* int32_t fix_mul(int32_t a, int32_t b) — (a*b) >> 16 */
    .global fix_mul
fix_mul:
    mull    a4, a2, a3
    mulsh   a5, a2, a3
    srli    a4, a4, 16
    slli    a5, a5, 16
    or      a2, a4, a5
    ret.n

/* int32_t fix_from_int(int32_t v) */
    .global fix_from_int
fix_from_int:
    slli    a2, a2, 16
    ret.n

/* int32_t fix_to_int(int32_t v) — усечение к нулю */
    .global fix_to_int
fix_to_int:
    srai    a2, a2, 16
    ret.n

/* int32_t fix_div(int32_t a, int32_t b) — (a << 16) / b, Q16.16 */
    .global fix_div
fix_div:
    beqz    a3, .Lfd_zero
    movi.n  a4, 0
    bltz    a2, .Lfd_neg_a
    j       .Lfd_a_ok
.Lfd_neg_a:
    neg     a2, a2
    movi.n  a4, 1
.Lfd_a_ok:
    bltz    a3, .Lfd_neg_b
    j       .Lfd_b_ok
.Lfd_neg_b:
    neg     a3, a3
    movi    a5, 1
    xor     a4, a4, a5
.Lfd_b_ok:
    /* Делимое 48 бит: a6 = hi (a2 >> 16), a5 = lo (a2 << 16). */
    srli    a6, a2, 16
    slli    a5, a2, 16
    movi.n  a7, 0               /* remainder */
    movi.n  a8, 0               /* quotient (младшие 32 бита) */
    movi    a9, 48
.Lfd_loop:
    srli    a10, a6, 15
    srli    a11, a5, 31
    slli    a5, a5, 1
    slli    a6, a6, 1
    or      a6, a6, a11
    slli    a7, a7, 1
    or      a7, a7, a10
    slli    a8, a8, 1
    bltu    a7, a3, .Lfd_skip
    sub     a7, a7, a3
    movi    a10, 1
    or      a8, a8, a10
.Lfd_skip:
    addi    a9, a9, -1
    bnez    a9, .Lfd_loop
    beqz    a4, .Lfd_done
    neg     a8, a8
.Lfd_done:
    mov.n   a2, a8
    ret.n
.Lfd_zero:
    movi    a2, 0x7fffffff
    ret.n
