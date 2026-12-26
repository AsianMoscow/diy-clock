/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 AsianMoscow */
/* Этап A03: минимальный старт ассемблерной прошивки ESP8266.
   - временный стек в области ROM BSS (как в Arduino core);
   - обнуление .bss;
   - отключение WDT до появления полноценного таймера (A08);
   - приветствие через собственный UART-драйвер (74880 бод от загрузчика).
   Полноценный SDK-старт и пользовательский цикл появятся на этапах A08-A10. */

    .section .DebugExceptionVector.text, "ax", @progbits
    .global _DebugExceptionVector
_DebugExceptionVector:
    j exception_halt

    .section .NMIExceptionVector.text, "ax", @progbits
    .global _NMIExceptionVector
_NMIExceptionVector:
    j exception_halt

    .section .KernelExceptionVector.text, "ax", @progbits
    .global _KernelExceptionVector
_KernelExceptionVector:
    j exception_halt

    .section .UserExceptionVector.text, "ax", @progbits
    .global _UserExceptionVector
_UserExceptionVector:
    j exception_halt

    .section .DoubleExceptionVector.text, "ax", @progbits
    .global _DoubleExceptionVector
_DoubleExceptionVector:
    j exception_halt

    .section .text.app_entry, "ax", @progbits
    .align 4
    .literal_position
    .literal .Lbss_start, _bss_start
    .literal .Lbss_end, _bss_end
    .literal .Lboot_msg, boot_msg
    .literal .Lexc_msg, exc_msg
    .literal .Luart_puts, hal_uart_puts
    .global app_entry
    .type app_entry, @function
app_entry:
    /* Временный стек в ROM BSS: 0x3FFFE000..0x3FFFEB30. */
    movi    a1, 0x3fffeb30

    /* Обнуляем .bss (eboot загружает только инициализированные сегменты). */
    l32r    a2, .Lbss_start
    l32r    a3, .Lbss_end
.Lbss_loop:
    bgeu    a2, a3, .Lbss_done
    s32i.n  a4, a2, 0
    addi.n  a2, a2, 4
    j       .Lbss_loop
.Lbss_done:

    /* До появления драйвера таймеров WDT выключен (A08 включит и будет кормить). */
    call0   ets_wdt_disable

    /* Приветствие: UART уже настроен загрузчиком на 74880 бод. */
    l32r    a2, .Lboot_msg
    call0   hal_uart_puts
    call0   diag_print_mem

.Lidle:
    j       .Lidle
    .size app_entry, .-app_entry

exception_halt:
    l32r    a2, .Lexc_msg
    call0   hal_uart_puts
.Lexc_loop:
    j       .Lexc_loop

    .section .rodata.app_entry, "a"
boot_msg:
    .asciz "DIY Clock asm boot OK (T-056)\n"
exc_msg:
    .asciz "DIY Clock: exception, halted\n"
