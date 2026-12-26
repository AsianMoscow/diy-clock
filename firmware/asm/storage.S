/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 AsianMoscow */
/* Этап A09: EEPROM-эмуляция (сектор 0x405FB000, 900 байт), журнал питания
   и история давления в RTC user memory. Форматы совместимы с 4.10.11. */

    .equ EE_FLASH_OFF, 0x003FB000
    .equ EE_SECTOR,    0x000003FB
    .equ EE_SIZE,      900
    .equ EE_BASE_LOG,  128
    .equ PL_CAP,       192
    .equ PL_EPOCH,     1577836800
    .equ RTC_HIST_OFF, 32
    .equ HIST_WORDS,   76

    .section .bss.storage, "aw", @nobits
    .align 4
ee_buf:
    .space EE_SIZE
ee_open_flag:
    .space 4
pl_scratch:
    .space 16

    .section .text.storage, "ax", @progbits
    .align 4
    .literal_position
    .literal .Lee_buf, ee_buf
    .literal .Lee_flag, ee_open_flag
    .literal .Lee_off, EE_FLASH_OFF
    .literal .Lee_sec, EE_SECTOR
    .literal .Lpl_scratch, pl_scratch
    .literal .Lmemcpy, memcpy
    .literal .Lmemset, memset
    .literal .Lfnv, fnv1a32
    .literal .Lflash_read, hal_flash_read
    .literal .Lflash_write, hal_flash_write
    .literal .Lflash_erase, hal_flash_erase_sector
    .literal .Lrtc_read, hal_rtc_read
    .literal .Lrtc_write, hal_rtc_write
    .literal .Lhist_magic, 0xBA20C10D
    .literal .Lpl_magic, 0xB701
    .literal .Lpl_epoch, 1577836800

/* bool ee_opened(void) */
    .global ee_opened
ee_opened:
    l32r    a2, .Lee_flag
    l8ui    a2, a2, 0
    ret.n

/* bool ee_open(void) */
    .global ee_open
ee_open:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    l32r    a2, .Lee_flag
    l8ui    a3, a2, 0
    bnez    a3, .Lee_open_ok
    l32r    a2, .Lee_off
    l32r    a3, .Lee_buf
    movi    a4, EE_SIZE
    l32r    a5, .Lflash_read
    callx0  a5
    bnez    a2, .Lee_open_fail
    l32r    a2, .Lee_flag
    movi    a3, 1
    s8i     a3, a2, 0
.Lee_open_ok:
    movi    a2, 1
    j       .Lee_open_ret
.Lee_open_fail:
    movi    a2, 0
.Lee_open_ret:
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

/* void ee_end(void) */
    .global ee_end
ee_end:
    l32r    a2, .Lee_flag
    movi    a3, 0
    s8i     a3, a2, 0
    ret.n

/* bool ee_commit(void) */
    .global ee_commit
ee_commit:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    l32r    a2, .Lee_flag
    l8ui    a3, a2, 0
    beqz    a3, .Lee_commit_fail
    l32r    a2, .Lee_sec
    l32r    a5, .Lflash_erase
    callx0  a5
    bnez    a2, .Lee_commit_fail
    l32r    a2, .Lee_off
    l32r    a3, .Lee_buf
    movi    a4, EE_SIZE
    l32r    a5, .Lflash_write
    callx0  a5
    bnez    a2, .Lee_commit_fail
    l32r    a2, .Lee_flag
    movi    a3, 0
    s8i     a3, a2, 0
    movi    a2, 1
    j       .Lee_commit_ret
.Lee_commit_fail:
    movi    a2, 0
.Lee_commit_ret:
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

/* bool ee_read_block(int addr, void* out, size_t len) */
    .global ee_read_block
ee_read_block:
    addi    a1, a1, -32
    s32i    a0, a1, 0
    s32i    a2, a1, 4
    s32i    a3, a1, 8
    s32i    a4, a1, 12
    bltz    a2, .Lee_rb_fail0
    beqz    a3, .Lee_rb_fail0
    add     a5, a2, a4
    movi    a6, EE_SIZE
    bltu    a6, a5, .Lee_rb_fail0
    call0   ee_open
    beqz    a2, .Lee_rb_fail0
    l32i    a2, a1, 8          /* out */
    l32r    a3, .Lee_buf
    l32i    a4, a1, 4          /* addr */
    add     a3, a3, a4
    l32i    a4, a1, 12         /* len */
    l32r    a5, .Lmemcpy
    callx0  a5
    call0   ee_end
    movi    a2, 1
    j       .Lee_rb_ret
.Lee_rb_fail0:
    movi    a2, 0
.Lee_rb_ret:
    l32i    a0, a1, 0
    addi    a1, a1, 32
    ret.n

/* bool ee_write_block(int addr, const void* data, size_t len) */
    .global ee_write_block
ee_write_block:
    addi    a1, a1, -32
    s32i    a0, a1, 0
    s32i    a2, a1, 4
    s32i    a3, a1, 8
    s32i    a4, a1, 12
    bltz    a2, .Lee_wb_fail
    beqz    a3, .Lee_wb_fail
    add     a5, a2, a4
    movi    a6, EE_SIZE
    bltu    a6, a5, .Lee_wb_fail
    call0   ee_open
    beqz    a2, .Lee_wb_fail
    l32r    a2, .Lee_buf
    l32i    a3, a1, 4
    add     a2, a2, a3         /* dst */
    l32i    a3, a1, 8          /* src */
    l32i    a4, a1, 12         /* len */
    l32r    a5, .Lmemcpy
    callx0  a5
    call0   ee_commit
    j       .Lee_wb_ret
.Lee_wb_fail:
    movi    a2, 0
.Lee_wb_ret:
    l32i    a0, a1, 0
    addi    a1, a1, 32
    ret.n

/* bool rtc_hist_load(PressureHistory* h) — 304 байта, magic в +0, count +8,
   head +10, массив uint16 v[144] +12, crc +300. */
    .global rtc_hist_load
rtc_hist_load:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    s32i    a2, a1, 4
    movi    a2, RTC_HIST_OFF
    l32i    a3, a1, 4
    movi    a4, HIST_WORDS
    l32r    a5, .Lrtc_read
    callx0  a5
    l32i    a3, a1, 4
    l32i    a4, a3, 0
    l32r    a5, .Lhist_magic
    bne     a4, a5, .Lehist_reset
    l16ui   a4, a3, 8
    movi    a5, 144
    bltu    a5, a4, .Lehist_reset
    l16ui   a4, a3, 10
    bgeu    a4, a5, .Lehist_reset
    mov.n   a2, a3
    movi    a3, 300
    l32r    a5, .Lfnv
    callx0  a5
    l32i    a3, a1, 4
    l32i    a4, a3, 300
    bne     a2, a4, .Lehist_reset
    movi    a2, 1
    j       .Lehist_ret
.Lehist_reset:
    l32i    a2, a1, 4
    movi    a3, 0
    movi    a4, 304
    l32r    a5, .Lmemset
    callx0  a5
    l32i    a3, a1, 4
    l32r    a4, .Lhist_magic
    s32i    a4, a3, 0
    movi    a2, 0
.Lehist_ret:
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

/* void rtc_hist_save(PressureHistory* h) */
    .global rtc_hist_save
rtc_hist_save:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    s32i    a2, a1, 4
    movi    a3, 300
    l32r    a5, .Lfnv
    callx0  a5
    l32i    a3, a1, 4
    s32i    a2, a3, 300
    movi    a2, RTC_HIST_OFF
    movi    a4, HIST_WORDS
    l32r    a5, .Lrtc_write
    callx0  a5
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

/* void rtc_hist_push(PressureHistory* h, uint16_t enc, uint32_t epoch) */
    .global rtc_hist_push
rtc_hist_push:
    addi    a1, a1, -32
    s32i    a0, a1, 0
    s32i    a2, a1, 4
    s32i    a3, a1, 8
    s32i    a4, a1, 12
    l16ui   a5, a2, 8          /* count */
    beqz    a5, .Lhp_empty
    l32i    a6, a2, 4          /* lastEpoch */
    sub     a7, a4, a6
    movi    a6, 1800
    bgeu    a6, a7, .Lhp_have
    movi    a5, 0
    s16i    a5, a2, 8
.Lhp_empty:
    movi    a6, 0
    s16i    a6, a2, 10         /* head = 0 */
    j       .Lhp_store
.Lhp_have:
    l16ui   a6, a2, 10
    addi    a6, a6, 1
    movi    a7, 144
    bltu    a6, a7, .Lhp_head_ok
    movi    a6, 0
.Lhp_head_ok:
    s16i    a6, a2, 10
.Lhp_store:
    l16ui   a6, a2, 10
    slli    a6, a6, 1
    add     a6, a2, a6
    l32i    a3, a1, 8
    s16i    a3, a6, 12         /* v[head] */
    l16ui   a5, a2, 8
    movi    a7, 144
    bgeu    a5, a7, .Lhp_noinc
    addi    a5, a5, 1
    s16i    a5, a2, 8
.Lhp_noinc:
    l32i    a4, a1, 12
    s32i    a4, a2, 4
    l32i    a2, a1, 4
    call0   rtc_hist_save
    l32i    a0, a1, 0
    addi    a1, a1, 32
    ret.n

/* ---- Журнал питания: заголовок {u16 magic=0xB701, u8 next, u8 count}
   в EEPROM[128], записи по 4 байта в EEPROM[132 + slot*4]. ---- */

/* bool power_log_observe(uint32_t at, bool battery, bool boot) */
    .global power_log_observe
power_log_observe:
    addi    a1, a1, -48
    s32i    a0, a1, 0
    s32i    a2, a1, 4          /* at */
    s32i    a3, a1, 8          /* battery */
    s32i    a4, a1, 12         /* boot */
    /* at >= epoch && at-epoch <= 0x3fffffff */
    l32r    a5, .Lpl_epoch
    bltu    a2, a5, .Lob_fail
    sub     a6, a2, a5
    movi    a7, -1
    srli    a7, a7, 2          /* 0x3fffffff */
    bltu    a7, a6, .Lob_fail
    /* читаем заголовок в pl_scratch */
    l32r    a3, .Lpl_scratch
    s32i    a3, a1, 16
    movi    a2, EE_BASE_LOG
    movi    a4, 4
    call0   ee_read_block
    beqz    a2, .Lob_reset
    l32r    a3, .Lpl_scratch
    l16ui   a4, a3, 0
    l32r    a5, .Lpl_magic
    bne     a4, a5, .Lob_reset
    l8ui    a4, a3, 2
    movi    a5, PL_CAP
    bgeu    a4, a5, .Lob_reset
    l8ui    a4, a3, 3
    bltu    a5, a4, .Lob_reset
    j       .Lob_header_ok
.Lob_reset:
    l32r    a3, .Lpl_scratch
    l32r    a4, .Lpl_magic
    s16i    a4, a3, 0
    movi    a4, 0
    s8i     a4, a3, 2
    s8i     a4, a3, 3
.Lob_header_ok:
    l32r    a3, .Lpl_scratch
    l8ui    a4, a3, 2          /* next */
    l8ui    a5, a3, 3          /* count */
    beqz    a5, .Lob_write_new
    /* last slot = next ? next-1 : 191 */
    beqz    a4, .Lob_last_wrap
    addi    a6, a4, -1
    j       .Lob_last_slot
.Lob_last_wrap:
    movi    a6, PL_CAP - 1
.Lob_last_slot:
    slli    a6, a6, 2
    addi    a6, a6, EE_BASE_LOG + 4
    l32r    a3, .Lpl_scratch
    s32i    a6, a1, 20         /* last addr */
    addi    a3, a3, 4
    mov.n   a2, a6
    movi    a4, 4
    call0   ee_read_block
    beqz    a2, .Lob_fail
    l32r    a3, .Lpl_scratch
    l32i    a5, a3, 4          /* last value */
    l32i    a2, a1, 8
    movi    a7, 1
    and     a2, a2, a7
    and     a6, a5, a7
    beq     a2, a6, .Lob_fail
    /* at < epoch + (last >> 2) -> отказ */
    srli    a5, a5, 2
    l32r    a6, .Lpl_epoch
    add     a5, a5, a6
    l32i    a2, a1, 4
    bltu    a2, a5, .Lob_fail
.Lob_write_new:
    /* value = ((at-epoch)<<2) | (boot||count==0 ? 2 : 0) | battery */
    l32i    a2, a1, 4
    l32r    a6, .Lpl_epoch
    sub     a6, a2, a6
    slli    a6, a6, 2
    l32i    a7, a1, 12
    beqz    a7, .Lob_chk_count
    movi    a7, 2
    or      a6, a6, a7
    j       .Lob_add_bat
.Lob_chk_count:
    l32r    a3, .Lpl_scratch
    l8ui    a5, a3, 3
    beqz    a5, .Lob_set_boot
    j       .Lob_add_bat
.Lob_set_boot:
    movi    a7, 2
    or      a6, a6, a7
.Lob_add_bat:
    l32i    a7, a1, 8
    movi    a5, 1
    and     a7, a7, a5
    or      a6, a6, a7
    s32i    a6, a1, 24         /* value */
    l32r    a3, .Lpl_scratch
    l8ui    a4, a3, 2          /* next */
    slli    a5, a4, 2
    addi    a5, a5, EE_BASE_LOG + 4
    /* записываем значение */
    addi    a3, a1, 24
    mov.n   a2, a5
    movi    a4, 4
    call0   ee_write_block
    beqz    a2, .Lob_fail
    /* обновляем next/count */
    l32r    a3, .Lpl_scratch
    l8ui    a4, a3, 2
    addi    a4, a4, 1
    movi    a5, PL_CAP
    bltu    a4, a5, .Lob_next_ok
    movi    a4, 0
.Lob_next_ok:
    s8i     a4, a3, 2
    l8ui    a5, a3, 3
    movi    a6, PL_CAP
    bgeu    a5, a6, .Lob_count_ok
    addi    a5, a5, 1
    s8i     a5, a3, 3
.Lob_count_ok:
    movi    a2, EE_BASE_LOG
    movi    a4, 4
    call0   ee_write_block
    beqz    a2, .Lob_fail
    movi    a2, 1
    j       .Lob_ret
.Lob_fail:
    movi    a2, 0
.Lob_ret:
    l32i    a0, a1, 0
    addi    a1, a1, 48
    ret.n

/* uint32_t power_log_since(void) */
    .global power_log_since
power_log_since:
    addi    a1, a1, -32
    s32i    a0, a1, 0
    movi    a2, EE_BASE_LOG
    addi    a3, a1, 16
    movi    a4, 4
    call0   ee_read_block
    beqz    a2, .Lsince_zero
    l16ui   a4, a1, 16
    l32r    a5, .Lpl_magic
    bne     a4, a5, .Lsince_zero
    l8ui    a4, a1, 18
    movi    a5, PL_CAP
    bgeu    a4, a5, .Lsince_zero
    l8ui    a5, a1, 19
    beqz    a5, .Lsince_zero
    movi    a6, PL_CAP
    bltu    a6, a5, .Lsince_zero
    /* читаем последнюю запись */
    l8ui    a4, a1, 18
    beqz    a4, .Lsince_wrap
    addi    a4, a4, -1
    j       .Lsince_slot
.Lsince_wrap:
    movi    a4, PL_CAP - 1
.Lsince_slot:
    slli    a4, a4, 2
    addi    a2, a4, EE_BASE_LOG + 4
    addi    a3, a1, 20
    movi    a4, 4
    call0   ee_read_block
    beqz    a2, .Lsince_zero
    l32i    a2, a1, 20
    srli    a2, a2, 2
    l32r    a5, .Lpl_epoch
    add     a2, a2, a5
    j       .Lsince_ret
.Lsince_zero:
    movi    a2, 0
.Lsince_ret:
    l32i    a0, a1, 0
    addi    a1, a1, 32
    ret.n
