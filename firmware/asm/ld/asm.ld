/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 AsianMoscow */
/* Временный линкерный скрипт этапа A02. Раскладка 4 МБ D1 mini сохранена:
   dport0 0x3FF00000, DRAM 0x3FFE8000 (80 КБ), IRAM 0x40100000 (32 КБ),
   IROM0 0x40201010 (0xFEFF0). Загрузчик и разделы уточняются в A11. */
MEMORY
{
  dport0_0_seg : org = 0x3FF00000, len = 0x10
  dram0_0_seg  : org = 0x3FFE8000, len = 0x14000
  iram1_0_seg  : org = 0x40100000, len = 0x8000
  irom0_0_seg  : org = 0x40201010, len = 0xFEFF0
}

ENTRY(app_entry)

SECTIONS
{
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
    *(.irom0.text)
    *(.irom0.text.*)
    LONG(0)
    _irom0_text_end = ABSOLUTE(.);
  } >irom0_0_seg
}
