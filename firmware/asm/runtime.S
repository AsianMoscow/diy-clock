/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 AsianMoscow */
/* Этап A04: минимальный собственный рантайм (call0 ABI, без libgcc/newlib).
   Экспортирует функции памяти и строк, целочисленное деление/остаток,
   а также FNV-1a 32 (им же считается CRC истории давления в RTC). */

    .section .text.runtime, "ax", @progbits
    .align 4
    .literal_position
    .literal .Lfnv_basis, 0x811c9dc5
    .literal .Lfnv_prime, 0x01000193

/* void* memcpy(void* dst, const void* src, size_t n) */
    .global memcpy
memcpy:
    mov.n   a5, a2
.Lmc_loop:
    beqz    a4, .Lmc_done
    l8ui    a6, a3, 0
    s8i     a6, a2, 0
    addi.n  a2, a2, 1
    addi.n  a3, a3, 1
    addi    a4, a4, -1
    j       .Lmc_loop
.Lmc_done:
    mov.n   a2, a5
    ret.n

/* void* memset(void* dst, int byte, size_t n) */
    .global memset
memset:
    mov.n   a5, a2
.Lms_loop:
    beqz    a4, .Lmemset_done
    s8i     a3, a2, 0
    addi.n  a2, a2, 1
    addi    a4, a4, -1
    j       .Lms_loop
.Lmemset_done:
    mov.n   a2, a5
    ret.n

/* void* memmove(void* dst, const void* src, size_t n) */
    .global memmove
memmove:
    mov.n   a5, a2              /* вернуть исходный dst */
    beqz    a4, .Lmm_done
    /* forward, если dst < src || dst >= src + n */
    bltu    a2, a3, .Lmm_fwd
    add.n   a6, a3, a4
    bgeu    a2, a6, .Lmm_fwd
    /* backward: копируем с конца */
    add.n   a2, a2, a4
    add.n   a3, a3, a4
.Lmm_back:
    beqz    a4, .Lmm_done
    addi    a2, a2, -1
    addi    a3, a3, -1
    l8ui    a6, a3, 0
    s8i     a6, a2, 0
    addi    a4, a4, -1
    j       .Lmm_back
.Lmm_fwd:
    beqz    a4, .Lmm_done
    l8ui    a6, a3, 0
    s8i     a6, a2, 0
    addi.n  a2, a2, 1
    addi.n  a3, a3, 1
    addi    a4, a4, -1
    j       .Lmm_fwd
.Lmm_done:
    mov.n   a2, a5
    ret.n

/* int memcmp(const void* a, const void* b, size_t n) */
    .global memcmp
memcmp:
.Lmcmp_loop:
    beqz    a4, .Lmcmp_eq
    l8ui    a5, a2, 0
    l8ui    a6, a3, 0
    bne     a5, a6, .Lmcmp_diff
    addi.n  a2, a2, 1
    addi.n  a3, a3, 1
    addi    a4, a4, -1
    j       .Lmcmp_loop
.Lmcmp_eq:
    movi.n  a2, 0
    ret.n
.Lmcmp_diff:
    sub     a2, a5, a6
    ret.n

/* size_t strlen(const char* s) */
    .global strlen
strlen:
    mov.n   a3, a2
.Lsl_loop:
    l8ui    a4, a3, 0
    beqz    a4, .Lsl_done
    addi.n  a3, a3, 1
    j       .Lsl_loop
.Lsl_done:
    sub     a2, a3, a2
    ret.n

/* int strcmp(const char* a, const char* b) */
    .global strcmp
strcmp:
.Lsc_loop:
    l8ui    a4, a2, 0
    l8ui    a5, a3, 0
    bne     a4, a5, .Lsc_diff
    beqz    a4, .Lsc_eq
    addi.n  a2, a2, 1
    addi.n  a3, a3, 1
    j       .Lsc_loop
.Lsc_eq:
    movi.n  a2, 0
    ret.n
.Lsc_diff:
    sub     a2, a4, a5
    ret.n

/* int strncmp(const char* a, const char* b, size_t n) */
    .global strncmp
strncmp:
.Lsn_loop:
    beqz    a4, .Lsn_eq
    l8ui    a5, a2, 0
    l8ui    a6, a3, 0
    bne     a5, a6, .Lsn_diff
    beqz    a5, .Lsn_eq
    addi.n  a2, a2, 1
    addi.n  a3, a3, 1
    addi    a4, a4, -1
    j       .Lsn_loop
.Lsn_eq:
    movi.n  a2, 0
    ret.n
.Lsn_diff:
    sub     a2, a5, a6
    ret.n

/* char* strcpy(char* dst, const char* src) */
    .global strcpy
strcpy:
    mov.n   a4, a2
.Lscy_loop:
    l8ui    a5, a3, 0
    s8i     a5, a4, 0
    beqz    a5, .Lscy_done
    addi.n  a3, a3, 1
    addi.n  a4, a4, 1
    j       .Lscy_loop
.Lscy_done:
    ret.n

/* char* strncpy(char* dst, const char* src, size_t n) */
    .global strncpy
strncpy:
    mov.n   a5, a2
.Lscp_loop:
    beqz    a4, .Lscp_done
    l8ui    a6, a3, 0
    beqz    a6, .Lscp_pad
    s8i     a6, a5, 0
    addi.n  a3, a3, 1
    addi.n  a5, a5, 1
    addi    a4, a4, -1
    j       .Lscp_loop
.Lscp_pad:
    beqz    a4, .Lscp_done
    s8i     a6, a5, 0
    addi.n  a5, a5, 1
    addi    a4, a4, -1
    j       .Lscp_pad
.Lscp_done:
    ret.n

/* uint32_t rt_udivmod(uint32_t n, uint32_t d) -> a2=q, a3=r */
    .type rt_udivmod, @function
rt_udivmod:
    beqz    a3, .Lud_zero
    movi.n  a4, 0               /* q */
    movi.n  a5, 0               /* r */
    movi    a6, 32
.Lud_loop:
    srli    a7, a2, 31
    slli    a5, a5, 1
    or      a5, a5, a7
    slli    a2, a2, 1
    slli    a4, a4, 1
    bltu    a5, a3, .Lud_skip
    sub     a5, a5, a3
    movi.n  a7, 1
    or      a4, a4, a7
.Lud_skip:
    addi    a6, a6, -1
    bnez    a6, .Lud_loop
    mov.n   a2, a4
    mov.n   a3, a5
    ret.n
.Lud_zero:
    movi    a2, -1
    movi.n  a3, 0
    ret.n

/* uint32_t __udivsi3(uint32_t n, uint32_t d) */
    .global __udivsi3
__udivsi3:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    call0   rt_udivmod
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

/* uint32_t __umodsi3(uint32_t n, uint32_t d) */
    .global __umodsi3
__umodsi3:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    call0   rt_udivmod
    mov.n   a2, a3
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

/* int32_t __divsi3(int32_t n, int32_t d) */
    .global __divsi3
__divsi3:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    movi.n  a4, 0
    bltz    a2, .Lds_neg_n
    j       .Lds_n_ok
.Lds_neg_n:
    neg     a2, a2
    movi.n  a4, 1
.Lds_n_ok:
    bltz    a3, .Lds_neg_d
    j       .Lds_d_ok
.Lds_neg_d:
    neg     a3, a3
    movi    a8, 1
    xor     a4, a4, a8
.Lds_d_ok:
    s32i    a4, a1, 4
    call0   __udivsi3
    l32i    a4, a1, 4
    beqz    a4, .Lds_done
    neg     a2, a2
.Lds_done:
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

/* int32_t __modsi3(int32_t n, int32_t d) */
    .global __modsi3
__modsi3:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    movi.n  a4, 0
    bltz    a2, .Lmod_neg_n
    j       .Lmod_n_ok
.Lmod_neg_n:
    neg     a2, a2
    movi.n  a4, 1
.Lmod_n_ok:
    bltz    a3, .Lmod_neg_d
    j       .Lmod_d_ok
.Lmod_neg_d:
    neg     a3, a3
.Lmod_d_ok:
    s32i    a4, a1, 4
    call0   __umodsi3
    l32i    a4, a1, 4
    beqz    a4, .Lmod_done
    neg     a2, a2
.Lmod_done:
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

/* uint32_t __mulsi3(uint32_t a, uint32_t b) */
    .global __mulsi3
__mulsi3:
    mull    a2, a2, a3
    ret.n

/* uint32_t fnv1a32_seed(uint32_t seed, const void* data, size_t len) */
    .global fnv1a32_seed
    .global fnv1a32
rt_fnv:
    l32r    a5, .Lfnv_prime
.Lfnv_loop:
    beqz    a3, .Lfnv_done
    l8ui    a6, a2, 0
    xor     a4, a4, a6
    mull    a4, a4, a5
    addi.n  a2, a2, 1
    addi    a3, a3, -1
    j       .Lfnv_loop
.Lfnv_done:
    mov.n   a2, a4
    ret.n

/* uint32_t fnv1a32(const void* data, size_t len) */
fnv1a32:
    l32r    a4, .Lfnv_basis
    j       rt_fnv

