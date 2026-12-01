/****************************************************************************
 * boards/tricore/tc4x/triboard_tc4x9_com/scripts/tricore.ld
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed to the Apache Software Foundation (ASF) under one or more
 * contributor license agreements.  See the NOTICE file distributed with
 * this work for additional information regarding copyright ownership.  The
 * ASF licenses this file to you under the Apache License, Version 2.0 (the
 * "License"); you may not use this file except in compliance with the
 * License.  You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS, WITHOUT
 * WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.  See the
 * License for the specific language governing permissions and limitations
 * under the License.
 *
 ****************************************************************************/

#include <nuttx/config.h>

#include "arch/board/board_memorymap.h"

OUTPUT_FORMAT("elf32-tricore")
OUTPUT_ARCH("tricore")
ENTRY(__start)

/* CPU0 only: program flash bank A, the data scratchpad RAM and a window of the
 * DLMU of CPU0.
 * The CSA, the interrupt stack and the idle stack are at the top of the
 * data scratchpad RAM, the heap below them.
 */

/* In the protected build, the user image has its stack in the DSPR below
 * CORE0_DSPR_KERNEL_START, so the kernel takes only the DSPR above it
 */

#ifdef CONFIG_BUILD_PROTECTED
#  define DSPR_ORIGIN CORE0_DSPR_KERNEL_START
#  define DSPR_LENGTH CORE0_DSPR_KERNEL_SIZE
#else
#  define DSPR_ORIGIN 0x70000000
#  define DSPR_LENGTH 240K
#endif

MEMORY
{
  pfls (rx!p) : ORIGIN = 0x80000000, LENGTH = 1024K
  dspr (w!xp) : ORIGIN = DSPR_ORIGIN, LENGTH = DSPR_LENGTH
  dspr_local (w!xp) : ORIGIN = 0xd0000000, LENGTH = 240K
  /* The 0x8-0x9 cached window is per-CPU on TC4x: a secondary core
   * accessing it does not reach CPU0's DLMU copy, so the shared kernel
   * data has to live in the 0xB noncached window that all cores see.
   */

  dlmu (w!xp) : ORIGIN = 0xB0020400, LENGTH = 171K
}

REGION_ALIAS("DATA", dlmu)

__csa_size    = 40K;
__istack_size = CONFIG_ARCH_INTERRUPTSTACK;
__ustack_size = CONFIG_IDLETHREAD_STACKSIZE;

__csa_end     = ORIGIN(dspr) + LENGTH(dspr);
__csa_begin   = __csa_end - __csa_size;
__istack      = __csa_begin;
__ustack      = __istack - __istack_size;

__ustack_end  = __ustack - __ustack_size;
__istack_end  = __istack - __istack_size;

/* Per-CPU idle and interrupt stack tops consumed by __ustack_table and
 * __istack_table: CPU0's layout mirrored to the DSPR window of every
 * core.
 */

__ustack0 = __ustack;
__istack0 = __istack;
__ustack1 = 0x60000000 + (__ustack0 - 0x70000000);
__istack1 = 0x60000000 + (__istack0 - 0x70000000);
#if CONFIG_NCPUS > 2
__ustack2 = 0x50000000 + (__ustack0 - 0x70000000);
__istack2 = 0x50000000 + (__istack0 - 0x70000000);
#endif

/* Boot stack and single boot CSA in the PSPR, which the startup code uses
 * to disable the virtualization before it links the CSAs
 */

_pspr_ustack       = 0x7010eb00;
_pspr_boot_csa     = 0x7010ec00;
_pspr_boot_csa_end = 0x7010fc00;

#ifdef CONFIG_ARCH_IRQPRIO
#  define INTTAB_OFFSET 0x20
#else
#  define INTTAB_OFFSET 0x1fe0
#endif

SECTIONS
{
  /* Reset entry at +0, full BIV table at +0x20, single-entry BIV at
   * +0x1fe0, trap table at +0x2000, and text at +0x2100.
   */

  .start ORIGIN(pfls) :
  {
    KEEP(*(.start))
  } > pfls

  .traptab ORIGIN(pfls) + 0x2000 :
  {
    __traptab_cpu = .;
    KEEP(*(.traptab))
  } > pfls

  .intvec ORIGIN(pfls) + INTTAB_OFFSET :
  {
#ifdef CONFIG_ARCH_IRQPRIO
    __inttab_cpu = ORIGIN(pfls);
#else
    __inttab_cpu = ORIGIN(pfls) + INTTAB_OFFSET;
#endif
    KEEP(*(.inttab))
  } > pfls

  .text ORIGIN(pfls) + 0x2100 :
  {
    *(.text .text.*)
    *(.gnu.linkonce.t.*)
    . = ALIGN(8);
  } > pfls

  .rodata :
  {
    *(.rodata .rodata.*)
    *(.zrodata .zrodata.*)
    *(.gnu.linkonce.r.*)
    . = ALIGN(4);
  } > pfls

  /* Small constants, addressed relative to A1 */

  .srodata :
  {
    *(.srodata .srodata.*)
  } > pfls

  __a1_mem = ADDR(.srodata) + 32K;

  .ctors :
  {
    _sinit = ABSOLUTE(.);
    KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*) SORT_BY_INIT_PRIORITY(.ctors.*)))
    KEEP(*(.init_array .ctors))
    _einit = ABSOLUTE(.);
    . = ALIGN(8);
  } > pfls

  .eh_frame :
  {
    KEEP(*(.eh_frame))
  } > pfls

#ifdef CONFIG_PERCPU_SECTION

  /* Per-CPU data in the local DSPR window: every core sees its own copy
   * at the same address, which the copy and clear tables initialize in
   * the global window of every core.
   */

  _ldata_percpu = LOADADDR(.percpu_data);
  .percpu_data 0xd0000000 :
  {
    . = ALIGN(64);
    _sdata_percpu = ABSOLUTE(.);
    *(.data..percpu)
    . = ALIGN(8);
    _edata_percpu = ABSOLUTE(.);
  } > dspr_local AT > pfls

  .percpu_bss (NOLOAD) :
  {
    _sbss_percpu = ABSOLUTE(.);
    *(.bss..percpu)
    . = ALIGN(64);
    _ebss_percpu = ABSOLUTE(.);
  } > dspr_local

  _percpu_size = _ebss_percpu - _sdata_percpu;
  _percpu_offset = 0;

#endif

  /* Initialized data, small data (A0) first, copied from flash at startup */

  .data :
  {
    _sdata = ABSOLUTE(.);
    *(.sdata .sdata.*)
    *(.zdata .zdata.*)
    *(.data .data.*)
    *(.gnu.linkonce.d.*)
    . = ALIGN(4);
    _edata = ABSOLUTE(.);
  } > DATA AT > pfls

  _data_flash = LOADADDR(.data);

  .bss (NOLOAD) :
  {
    _sbss = ABSOLUTE(.);
    *(.sbss .sbss.*)
    *(.zbss .zbss.*)
    *(.bss .bss.*)
    *(.gnu.linkonce.b.*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = ABSOLUTE(.);
  } > DATA

  __a0_mem = _sdata + 32K;

#ifdef CONFIG_PERCPU_SECTION
  .heap ORIGIN(dspr) + _percpu_size (NOLOAD) :
#else
  .heap (NOLOAD) :
#endif
  {
    . = ALIGN(8);
    _sheap = ABSOLUTE(.);
  } > dspr

  _eheap = __ustack - __ustack_size;

  .ustack __ustack - __ustack_size (NOLOAD) :
  {
    . += __ustack_size;
  } > dspr

  .istack __istack - __istack_size (NOLOAD) :
  {
    . += __istack_size;
  } > dspr

  .csa __csa_begin (NOLOAD) :
  {
    . += __csa_size;
  } > dspr

  .clear_table :
  {
    __clear_table = .;
    LONG(_sbss);
    LONG(_ebss - _sbss);
#ifdef CONFIG_PERCPU_SECTION
    LONG(0x70000000 + (_sbss_percpu - 0xd0000000));
    LONG(_ebss_percpu - _sbss_percpu);
    LONG(0x60000000 + (_sbss_percpu - 0xd0000000));
    LONG(_ebss_percpu - _sbss_percpu);
#  if CONFIG_NCPUS > 2
    LONG(0x50000000 + (_sbss_percpu - 0xd0000000));
    LONG(_ebss_percpu - _sbss_percpu);
#  endif
#endif
    LONG(0);
    LONG(-1);
  } > pfls

  .copy_table :
  {
    __copy_table = .;
    LONG(_data_flash);
    LONG(_sdata);
    LONG(_edata - _sdata);
#ifdef CONFIG_PERCPU_SECTION
    LONG(_ldata_percpu);
    LONG(0x70000000 + (_sdata_percpu - 0xd0000000));
    LONG(_edata_percpu - _sdata_percpu);
    LONG(_ldata_percpu);
    LONG(0x60000000 + (_sdata_percpu - 0xd0000000));
    LONG(_edata_percpu - _sdata_percpu);
#  if CONFIG_NCPUS > 2
    LONG(_ldata_percpu);
    LONG(0x50000000 + (_sdata_percpu - 0xd0000000));
    LONG(_edata_percpu - _sdata_percpu);
#  endif
#endif
    LONG(0);
    LONG(0);
    LONG(-1);
  } > pfls

  /DISCARD/ :
  {
    *(.comment)
  }
}
