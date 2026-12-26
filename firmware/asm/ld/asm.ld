/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 AsianMoscow */
/* Линкерный скрипт ассемблерной прошивки ESP8266 (T-056).
   Раскладка 4 МБ D1 mini сохранена:
   dport0 0x3FF00000, DRAM 0x3FFE8000 (80 КБ), IRAM 0x40100000 (32 КБ),
   IROM0 0x40201010 (0xFEFF0). Загрузчик и разделы уточняются в A11. */
MEMORY
{
  dport0_0_seg : org = 0x3FF00000, len = 0x10
  dram0_0_seg  : org = 0x3FFE8000, len = 0x14000
  iram1_0_seg  : org = 0x40100000, len = 0x8000
  irom0_0_seg  : org = 0x40201010, len = 0xFEFF0
}

/* ROM-функции, разрешённые для старта/радио (см. eagle.rom.addr.v6.ld). */
PROVIDE ( Cache_Read_Enable = 0x40004678 );
PROVIDE ( ets_printf = 0x400024cc );
PROVIDE ( ets_wdt_disable = 0x400030f0 );
PROVIDE ( ets_wdt_enable = 0x40002fa0 );
PROVIDE ( ets_delay_us = 0x40002ecc );
PROVIDE ( ets_bzero = 0x40002ae8 );
PROVIDE ( ets_memcpy = 0x400018b4 );
PROVIDE ( ets_memset = 0x400018a4 );
PROVIDE ( rom_uart_div_modify = 0x400039d8 );

ENTRY(app_entry)

SECTIONS
{
  _dram_start = 0x3FFE8000;
  _dram_end = 0x3FFFE000;
  _stack_top = 0x3FFFEB30;

  .data : ALIGN(4)
  {
    _data_start = ABSOLUTE(.);
    *(.data)
    *(.data.*)
    LONG(0)
    _data_end = ABSOLUTE(.);
  } >dram0_0_seg

  .rodata : ALIGN(4)
  {
    _rodata_start = ABSOLUTE(.);
    *(.rodata)
    *(.rodata.*)
    *(.rodata1)
    LONG(0)
    _rodata_end = ABSOLUTE(.);
  } >dram0_0_seg

  .bss ALIGN(4) (NOLOAD) : ALIGN(4)
  {
    _bss_start = ABSOLUTE(.);
    *(.bss)
    *(.bss.*)
    *(COMMON)
    LONG(0)
    _bss_end = ABSOLUTE(.);
  } >dram0_0_seg

  .text : ALIGN(4)
  {
    _stext = ABSOLUTE(.);
    *(.UserEnter.text)
    . = ALIGN(16);
    KEEP(*(.DebugExceptionVector.text))
    . = ALIGN(16);
    KEEP(*(.NMIExceptionVector.text))
    . = ALIGN(16);
    KEEP(*(.KernelExceptionVector.text))
    . = ALIGN(16);
    KEEP(*(.UserExceptionVector.text))
    . = ALIGN(16);
    KEEP(*(.DoubleExceptionVector.text))
    . = ALIGN(16);
    *(.text.app_entry*)
    *(.text)
    *(.text.*)
    *(.literal)
    *(.literal.*)
    . = ALIGN(4);
    _text_end = ABSOLUTE(.);
  } >iram1_0_seg

  .text1 : ALIGN(4)
  {
    _text1_start = ABSOLUTE(.);
    *(.text1)
    *(.iram1.*)
    LONG(0)
    _text1_end = ABSOLUTE(.);
  } >iram1_0_seg

  .irom0.text : ALIGN(4)
  {
    _irom0_text_start = ABSOLUTE(.);
    /* 8 байт под CRC образа: elf2bin пишет их по смещению 0x1010/0x1014. */
    __crc_len = ABSOLUTE(.);
    LONG(0);
    __crc_val = ABSOLUTE(.);
    LONG(0);
    *(.irom0.text)
    KEEP(*(.irom0.text.generated))
    *(.irom0.text.*)
    LONG(0)
    _irom0_text_end = ABSOLUTE(.);
  } >irom0_0_seg
}
