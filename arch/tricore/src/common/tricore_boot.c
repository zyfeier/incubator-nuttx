/****************************************************************************
 * arch/tricore/src/common/tricore_boot.c
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed to the Apache Software Foundation (ASF) under one or more
 * contributor license agreements.  See the NOTICE file distributed with
 * this work for additional information regarding copyright ownership.  The
 * ASF licenses this file to you under the Apache License, Version 2.0
 * (the "License"); you may not use this file except in compliance with
 * the License.  You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 ****************************************************************************/

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <nuttx/config.h>

#include <stdint.h>

#include <nuttx/arch.h>
#include <nuttx/init.h>
#include <nuttx/tls.h>

#include <arch/arch.h>
#include <chip.h>

#include <nuttx/mm/mm.h>
#include <nuttx/percpu.h>

#include "tricore_internal.h"

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

/* Kick another core by setting its entry address and clear halt flag */

#define tricore_start_core(cpu, start)                               \
  do                                                                 \
    {                                                                \
      putreg32((uint32_t)(uintptr_t)(start), TRICORE_START_PC(cpu)); \
      UP_DSB();                                                      \
      modreg32(0, TRICORE_START_BHALT, TRICORE_START_HALT(cpu));     \
      UP_DSB();                                                      \
      up_udelay(100);                                                \
    }                                                                \
  while (0)

/****************************************************************************
 * Private Function Prototypes
 ****************************************************************************/

/* Common entry of all cpus. */

void __start(void);

/****************************************************************************
 * Private Functions
 ****************************************************************************/

/****************************************************************************
 * Name: tricore_tp_boot
 ****************************************************************************/

static void tricore_tp_boot(int cpu)
{
#ifdef CONFIG_UP
  uintptr_t val = g_idle_topstack;
#else
  uintptr_t val = g_idle_topstack[cpu];
#endif

  val -= CONFIG_IDLETHREAD_STACKSIZE - sizeof(struct tls_info_s);

  tricore_set_tls_info(val);
}

/****************************************************************************
 * Name: tricore_start_cores
 ****************************************************************************/

#ifdef CONFIG_ARCH_RELEASE_CORES
static void tricore_start_cores(void)
{
  int i;

  if (up_cpu_index() != 0)
    {
      return;
    }

  for (i = 1; i < CONFIG_NCPUS; i++)
    {
      tricore_start_core(i, __start);
    }
}
#endif

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: tricore_percpu_init
 *
 * Description:
 *   Initialize the per-CPU copy of the .percpu data and bss of this core.
 *   Each core's copy lives at the offset of CPU0 in its own DSPR window.
 *
 ****************************************************************************/

#ifdef CONFIG_BMP
static void tricore_percpu_init(void)
{
#ifdef CONFIG_PERCPU_SECTION
  int cpu = up_cpu_index();

  memcpy((FAR void *)((uintptr_t)_sdata_percpu + PERCPU_OFFSET * cpu),
         _ldata_percpu,
         (uintptr_t)_edata_percpu - (uintptr_t)_sdata_percpu);
  memset((FAR void *)((uintptr_t)_sbss_percpu + PERCPU_OFFSET * cpu),
         0, (uintptr_t)_ebss_percpu - (uintptr_t)_sbss_percpu);
#else
#  warning "BMP requires CONFIG_PERCPU_SECTION on this architecture"
#endif
}
#endif

/****************************************************************************
 * Name: tricore_boot_primary
 *
 * Description:
 *   C entry of the primary core, called from tricore_head.S once the
 *   C environment is up.  Never returns.
 *
 ****************************************************************************/

void tricore_boot_primary(void)
{
  tricore_tp_boot(up_cpu_index());

#ifdef CONFIG_BMP
  tricore_percpu_init();
#endif

  tricore_boot();

#ifdef CONFIG_ARCH_HAVE_FPU
  tricore_fpuinit();
#endif

#ifdef CONFIG_ARCH_USE_MPU
  tricore_mpuinit();
#endif

#ifdef CONFIG_ARCH_PERF_EVENTS
  up_perf_init((void *)CONFIG_CPU_CLOCK_FREQUENCY);
#endif

#ifdef USE_EARLYSERIALINIT
  tricore_earlyserialinit();
#endif

#ifdef CONFIG_BUILD_PROTECTED
  tricore_userspace();
#endif

  tricore_mtcr(TRICORE_CPU_PSW, TRICORE_PSW_DEFAULT);
  UP_ISB();

  /* Release other cores */

#ifdef CONFIG_ARCH_RELEASE_CORES
  tricore_start_cores();
#endif

  nx_start();
}

/****************************************************************************
 * Name: tricore_boot_secondary
 *
 * Description:
 *   C entry of the secondary cores, called from tricore_head.S once the
 *   C environment is up.  Never returns.
 *
 ****************************************************************************/

#if CONFIG_NCPUS > 1
void tricore_boot_secondary(void)
{
  tricore_tp_boot(up_cpu_index());

#ifdef CONFIG_BMP
  tricore_percpu_init();

  /* The per-CPU heap of this core: the CPU0 window layout mirrored to
   * the base of this core's DSPR window.  The per-CPU heap descriptor
   * keeps the heaps independent, so no lock is shared with CPU0.
   */

#  ifdef MM_KERNEL_USRHEAP_INIT
  {
    uintptr_t delta = (uintptr_t)PERCPU_OFFSET * up_cpu_index();

    umm_initialize((FAR void *)((uintptr_t)_sheap + delta),
                   (uintptr_t)_eheap - (uintptr_t)_sheap);
  }
#  endif
#endif

#ifdef CONFIG_ARCH_HAVE_FPU
  tricore_fpuinit();
#endif

#ifdef CONFIG_ARCH_USE_MPU
  tricore_mpuinit();
#endif

#ifdef CONFIG_ARCH_PERF_EVENTS
  up_perf_init((void *)CONFIG_CPU_CLOCK_FREQUENCY);
#endif

  tricore_cpu_boot(up_cpu_index());

#ifdef CONFIG_BUILD_PROTECTED
  tricore_userspace();
#endif

  tricore_mtcr(TRICORE_CPU_PSW, TRICORE_PSW_DEFAULT);
  UP_ISB();

#ifdef CONFIG_BMP
  /* The secondary CPUs park in the idle loop until the per-CPU scheduler
   * picks them up; the boot CPU is the only one that brings up NuttX.
   */

  for (; ; )
    {
      up_idle();
    }
#else
  nx_start();
#endif
}
#endif
