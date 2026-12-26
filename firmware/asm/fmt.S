/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 AsianMoscow */
/* Этап A05: целочисленное форматирование в буфер (десятичное, знаковое, hex). */

    .section .text.fmt, "ax", @progbits
    .align 4
    .literal_position

/* char* fmt_u32(char* out, uint32_t v) — возвращает указатель на NUL */
    .global fmt_u32
fmt_u32:
    addi    a1, a1, -48
    s32i    a0, a1, 0
    s32i    a2, a1, 4           /* out */
    s32i    a3, a1, 8           /* v */
    addi    a5, a1, 32          /* конец локального буфера (a1+20..a1+32) */
    s32i    a5, a1, 12          /* курсор: его нужно сохранять через call0 */
    bnez    a3, .Lfu_digits
    addi.n  a5, a5, -1
    movi    a7, 48              /* '0' */
    s8i     a7, a5, 0
    s32i    a5, a1, 12
    j       .Lfu_copy
.Lfu_digits:
    l32i    a3, a1, 8
    beqz    a3, .Lfu_copy
    mov.n   a2, a3
    movi    a3, 10
    call0   __udivsi3
    l32i    a10, a1, 8          /* исходное v */
    movi    a4, 10
    mull    a4, a2, a4          /* q * 10 */
    sub     a4, a10, a4         /* remainder */
    l32i    a5, a1, 12
    addi    a5, a5, -1
    addi    a4, a4, 48          /* '0' */
    s8i     a4, a5, 0
    s32i    a5, a1, 12
    s32i    a2, a1, 8           /* v = quotient */
    j       .Lfu_digits
.Lfu_copy:
    l32i    a2, a1, 4
    mov.n   a4, a2
    l32i    a5, a1, 12
    addi    a6, a1, 32
.Lfu_copy_loop:
    bgeu    a5, a6, .Lfu_copy_done
    l8ui    a7, a5, 0
    s8i     a7, a4, 0
    addi.n  a5, a5, 1
    addi.n  a4, a4, 1
    j       .Lfu_copy_loop
.Lfu_copy_done:
    movi.n  a7, 0
    s8i     a7, a4, 0
    mov.n   a2, a4
    l32i    a0, a1, 0
    addi    a1, a1, 48
    ret.n

/* char* fmt_i32(char* out, int32_t v) — возвращает указатель на NUL */
    .global fmt_i32
fmt_i32:
    addi    a1, a1, -32
    s32i    a0, a1, 0
    s32i    a2, a1, 4           /* out */
    s32i    a3, a1, 8           /* v */
    bgez    a3, .Lfi_pos
    movi    a4, 45              /* '-' */
    s8i     a4, a2, 0
    addi.n  a2, a2, 1
    s32i    a2, a1, 4
    neg     a3, a3
    s32i    a3, a1, 8
.Lfi_pos:
    l32i    a2, a1, 4
    l32i    a3, a1, 8
    call0   fmt_u32
    l32i    a0, a1, 0
    addi    a1, a1, 32
    ret.n

/* char* fmt_hex32(char* out, uint32_t v, uint8_t digits) — A-F, возвращает
   указатель на NUL. digits=0 трактуется как 8; >8 ограничивается 8. */
    .global fmt_hex32
fmt_hex32:
    bnez    a4, .Lfh_have_digits
    movi    a4, 8
.Lfh_have_digits:
    movi    a5, 8
    bltu    a5, a4, .Lfh_clamp
    j       .Lfh_ok
.Lfh_clamp:
    mov.n   a4, a5
.Lfh_ok:
    movi    a6, 8
    sub     a6, a6, a4          /* сколько раз сдвинуть влево */
    beqz    a6, .Lfh_shifted
.Lfh_pre_shift:
    slli    a3, a3, 4
    addi    a6, a6, -1
    bnez    a6, .Lfh_pre_shift
.Lfh_shifted:
    mov.n   a6, a2              /* курсор вывода */
.Lfh_loop:
    beqz    a4, .Lfh_done
    srli    a5, a3, 28
    slli    a3, a3, 4
    movi    a7, 10
    bltu    a5, a7, .Lfh_digit
    addi    a5, a5, 55          /* 'A' - 10 */
    j       .Lfh_store
.Lfh_digit:
    addi    a5, a5, 48          /* '0' */
.Lfh_store:
    s8i     a5, a6, 0
    addi.n  a6, a6, 1
    addi    a4, a4, -1
    j       .Lfh_loop
.Lfh_done:
    movi.n  a5, 0
    s8i     a5, a6, 0
    mov.n   a2, a6
    ret.n
