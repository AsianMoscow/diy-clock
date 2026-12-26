/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 AsianMoscow */
/* Этап A08: HAL без Arduino core — GPIO, pinmux, UART0, RTC user memory,
   FRC2-микросекунды, ROM-чтение/запись/стирание флеша, HSPI. */

    .section .text.hal, "ax", @progbits
    .align 4
    .literal_position
    .literal .Lmux_base, 0x60000800
    .literal .Lmux_table, gpio_mux_table
    .literal .Lgpio_out_w1ts, 0x60000304
    .literal .Lgpio_out_w1tc, 0x60000308
    .literal .Lgpio_en_w1ts, 0x60000310
    .literal .Lgpio_en_w1tc, 0x60000314
    .literal .Lgpio_in, 0x60000318
    .literal .Luart_base, 0x60000000
    .literal .Ltimer_now, 0x60000624
    .literal .Lrtc_mem, 0x60001200
    .literal .Lspi_cmd, 0x60000100
    .literal .Lspi_clk, 0x60000118
    .literal .Lspi_u, 0x6000011c
    .literal .Lspi_u1, 0x60000120
    .literal .Lspi_w0, 0x60000140
    .literal .Lspi_busy, 0x00040000
    .literal .Lspi_cfg_u, 0x08000041
    .literal .Lspi_cfg_u1, 0x000E0700
    .literal .Lspi_40m, 0x00001001
    .literal .Ldelays, ets_delay_us
    .literal .Lspiread, 0x40004b1c
    .literal .Lspiwrite, 0x40004a4c
    .literal .Lspierase, 0x40004a00

/* void hal_gpio_pinmux(uint32_t pin, uint32_t func) */
    .global hal_gpio_pinmux
hal_gpio_pinmux:
    movi    a4, 16
    bltu    a4, a2, .Lpm_ret
    l32r    a4, .Lmux_table
    add     a4, a4, a2
    l8ui    a4, a4, 0
    l32r    a5, .Lmux_base
    add     a4, a5, a4
    l32i    a5, a4, 0
    movi    a6, -113          /* ~0x70 */
    and     a5, a5, a6
    slli    a3, a3, 4
    movi    a6, 0x70
    and     a3, a3, a6
    or      a5, a5, a3
    s32i    a5, a4, 0
.Lpm_ret:
    ret.n

/* uint32_t hal_pin_mask(uint32_t pin) -> a4 (внутренний helper, не вызывает) */
    .global hal_pin_mask
hal_pin_mask:
    movi    a4, 1
    movi    a5, 0
.Lsh_loop:
    beq     a5, a2, .Lsh_done
    slli    a4, a4, 1
    addi    a5, a5, 1
    j       .Lsh_loop
.Lsh_done:
    ret.n

/* void hal_gpio_output(uint32_t pin) — GPIO-функция + выход */
    .global hal_gpio_output
hal_gpio_output:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    s32i    a2, a1, 4
    movi    a3, 3
    call0   hal_gpio_pinmux
    l32i    a2, a1, 4
    call0   hal_pin_mask
    l32r    a5, .Lgpio_en_w1ts
    s32i    a4, a5, 0
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

/* void hal_gpio_input(uint32_t pin) */
    .global hal_gpio_input
hal_gpio_input:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    s32i    a2, a1, 4
    movi    a3, 3
    call0   hal_gpio_pinmux
    l32i    a2, a1, 4
    call0   hal_pin_mask
    l32r    a5, .Lgpio_en_w1tc
    s32i    a4, a5, 0
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

/* void hal_gpio_write(uint32_t pin, uint32_t level) */
    .global hal_gpio_write
hal_gpio_write:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    s32i    a3, a1, 4
    call0   hal_pin_mask
    l32i    a3, a1, 4
    beqz    a3, .Lgw_low
    l32r    a5, .Lgpio_out_w1ts
    j       .Lgw_store
.Lgw_low:
    l32r    a5, .Lgpio_out_w1tc
.Lgw_store:
    s32i    a4, a5, 0
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

/* uint32_t hal_gpio_read(uint32_t pin) */
    .global hal_gpio_read
hal_gpio_read:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    call0   hal_pin_mask
    l32r    a5, .Lgpio_in
    l32i    a5, a5, 0
    and     a2, a5, a4
    bnez    a2, .Lgr_one
    movi.n  a2, 0
    j       .Lgr_ret
.Lgr_one:
    movi.n  a2, 1
.Lgr_ret:
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

/* void hal_gpio_pullup(uint32_t pin) — включить pull-up в pinmux */
    .global hal_gpio_pullup
hal_gpio_pullup:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    s32i    a2, a1, 4
    movi    a3, 3
    call0   hal_gpio_pinmux
    l32i    a2, a1, 4
    /* повторно читаем mux и ставим бит 7 */
    movi    a4, 16
    bltu    a4, a2, .Lpu_ret
    l32r    a4, .Lmux_table
    add     a4, a4, a2
    l8ui    a4, a4, 0
    l32r    a5, .Lmux_base
    add     a4, a5, a4
    l32i    a5, a4, 0
    movi    a6, 0x80
    or      a5, a5, a6
    s32i    a5, a4, 0
.Lpu_ret:
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

/* void hal_uart_putc(uint32_t ch) */
    .global hal_uart_putc
hal_uart_putc:
    l32r    a4, .Luart_base
.Lup_wait:
    l32i    a5, a4, 0x1c      /* UART_STATUS */
    srli    a5, a5, 16
    movi    a7, 0xff
    and     a5, a5, a7
    movi    a6, 128
    bltu    a5, a6, .Lup_send
    j       .Lup_wait
.Lup_send:
    s32i    a2, a4, 0         /* UART_FIFO0 */
    ret.n

/* void hal_uart_puts(const char* s) */
    .global hal_uart_puts
hal_uart_puts:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    s32i    a2, a1, 4
.Lups_loop:
    l32i    a2, a1, 4
    l8ui    a3, a2, 0
    beqz    a3, .Lups_done
    addi    a2, a2, 1
    s32i    a2, a1, 4
    mov.n   a2, a3
    call0   hal_uart_putc
    j       .Lups_loop
.Lups_done:
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

/* uint32_t hal_micros(void) — FRC2 (аппаратный счётчик, 1 тик = 1 мкс) */
    .global hal_micros
hal_micros:
    l32r    a2, .Ltimer_now
    l32i    a2, a2, 0
    ret.n

/* void hal_delay_us(uint32_t us) — ROM ets_delay_us */
    .global hal_delay_us
hal_delay_us:
    l32r    a0, .Ldelays
    jx      a0

/* void hal_rtc_read(uint32_t offset_words, uint32_t* dst, uint32_t words) */
    .global hal_rtc_read
hal_rtc_read:
    l32r    a4, .Lrtc_mem
    slli    a2, a2, 2
    add     a4, a4, a2
    mov.n   a6, a0
    beqz    a6, .Lrr_done
.Lrr_loop:
    l32i    a5, a4, 0
    s32i    a5, a3, 0
    addi    a4, a4, 4
    addi    a3, a3, 4
    addi    a6, a6, -1
    bnez    a6, .Lrr_loop
.Lrr_done:
    memw
    ret.n

/* void hal_rtc_write(uint32_t offset_words, const uint32_t* src, uint32_t words) */
    .global hal_rtc_write
hal_rtc_write:
    l32r    a4, .Lrtc_mem
    slli    a2, a2, 2
    add     a4, a4, a2
    mov.n   a6, a0
    beqz    a6, .Lrw_done
.Lrw_loop:
    l32i    a5, a3, 0
    s32i    a5, a4, 0
    addi    a4, a4, 4
    addi    a3, a3, 4
    addi    a6, a6, -1
    bnez    a6, .Lrw_loop
.Lrw_done:
    memw
    ret.n

/* void hal_spi_begin_hspi(uint32_t clock_reg = 0x1001 -> 40 МГц)
   Пины HSPI: SCK=14, MISO=12, MOSI=13 (SPECIAL/function 2). */
    .global hal_spi_begin_hspi
hal_spi_begin_hspi:
    addi    a1, a1, -16
    s32i    a0, a1, 0
    movi    a2, 12
    movi    a3, 2
    call0   hal_gpio_pinmux
    movi    a2, 13
    movi    a3, 2
    call0   hal_gpio_pinmux
    movi    a2, 14
    movi    a3, 2
    call0   hal_gpio_pinmux
    l32r    a4, .Lspi_clk
    l32r    a5, .Lspi_40m
    s32i    a5, a4, 0
    l32r    a4, .Lspi_u
    l32r    a5, .Lspi_cfg_u
    s32i    a5, a4, 0
    l32r    a4, .Lspi_u1
    l32r    a5, .Lspi_cfg_u1
    s32i    a5, a4, 0
    l32r    a4, .Lspi_cmd
    movi.n  a5, 0
    s32i    a5, a4, 0
    l32i    a0, a1, 0
    addi    a1, a1, 16
    ret.n

/* uint32_t hal_spi_transfer(uint32_t byte) — 8-битный обмен HSPI */
    .global hal_spi_transfer
hal_spi_transfer:
    l32r    a4, .Lspi_cmd
    l32r    a5, .Lspi_busy
.Lst_wait0:
    l32i    a6, a4, 0
    and     a6, a6, a5
    bnez    a6, .Lst_wait0
    /* 8 бит: U1 = (7 << 17) | (7 << 8) */
    l32r    a4, .Lspi_u1
    l32r    a6, .Lspi_cfg_u1
    s32i    a6, a4, 0
    l32r    a4, .Lspi_w0
    s32i    a2, a4, 0
    l32r    a4, .Lspi_cmd
    l32r    a5, .Lspi_busy
    l32i    a6, a4, 0
    or      a6, a6, a5
    s32i    a6, a4, 0
.Lst_wait1:
    l32i    a6, a4, 0
    and     a6, a6, a5
    bnez    a6, .Lst_wait1
    l32r    a4, .Lspi_w0
    l32i    a2, a4, 0
    movi    a7, 0xff
    and     a2, a2, a7
    ret.n

/* Обёртки ROM SPI flash (вызывать с осторожностью: кэш должен быть согласован) */
    .global hal_flash_read
hal_flash_read:
    l32r    a0, .Lspiread
    jx      a0

    .global hal_flash_write
hal_flash_write:
    l32r    a0, .Lspiwrite
    jx      a0

    .global hal_flash_erase_sector
hal_flash_erase_sector:
    l32r    a0, .Lspierase
    jx      a0

    .section .rodata.hal, "a", @progbits
gpio_mux_table:
    .byte 0x34, 0x18, 0x38, 0x14, 0x3C, 0x40, 0x1C, 0x20
    .byte 0x24, 0x28, 0x2C, 0x30, 0x44, 0x48, 0x4C, 0x50, 0x54
