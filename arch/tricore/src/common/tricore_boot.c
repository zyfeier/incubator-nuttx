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
#include <assert.h>

#include <nuttx/arch.h>
#include <nuttx/init.h>
#include <nuttx/tls.h>

#include <arch/arch.h>
#include <chip.h>

#include <nuttx/mm/mm.h>

#include "tricore_internal.h"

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

#if !defined(CONFIG_UP) && defined(CONFIG_ARCH_CHIP_TC4X)
/****************************************************************************
 * Name: tricore_grant_access
 *
 * Description:
 *   On TC4x only CPU0 may write the peripherals and the memories of the
 *   other CPUs after reset.  Let every CPU route and trigger interrupts
 *   to every CPU, use the data scratchpad RAM and the DLMU of every CPU,
 *   where the kernel data and the CSA frames are, and program the STM of
 *   CPU0, which is the system timer: every CPU arms its alarm, so they
 *   all need the STM and the SFRs of CPU0 the STM is in.
 *
 ****************************************************************************/

static void tricore_grant_ranges(uintptr_t prot, uintptr_t cfg,
                                 uintptr_t active, int nranges,
                                 int nwords, uint32_t tags)
{
  uintptr_t range;
  int r;
  int i;

  for (r = 0; r < nranges; r++)
    {
      range = active + r * TC4X_ACCEN_RANGE_SIZE;

      putreg32(TC4X_PROT_SET(r, TC4X_PROT_STATE_RUN), prot);
      putreg32(TC4X_PROT_SET(r, TC4X_PROT_STATE_CONFIG), prot);

      for (i = 0; i < nwords; i++)
        {
          putreg32(getreg32(range + i * sizeof(uint32_t)),
                   cfg + i * sizeof(uint32_t));
        }

      modreg32(tags, tags, cfg + TC4X_ACCEN_WRA);
      putreg32(TC4X_PROT_SET(r, TC4X_PROT_STATE_RUN), prot);
    }
}

static void tricore_grant_access(void)
{
  uint32_t tags = TC4X_CPU_TAGS_ALL(CONFIG_NCPUS);
  int cpu;

  for (cpu = 0; cpu < CONFIG_NCPUS; cpu++)
    {
      modreg32(tags, tags, TC4X_IR_ACCENSCFG_WRA(TRICORE_SRC_TOS_CPU(cpu)));
      modreg32(tags, tags, TC4X_IR_ACCENSCTRL_WRA(TRICORE_SRC_TOS_CPU(cpu)));
      modreg32(TC4X_CPU_TAGS(cpu), TC4X_CPU_TAGS(cpu),
               TC4X_IR_ACCENSRB_WRA(cpu));

      tricore_grant_ranges(TC4X_CPU_PROTSPRSE(cpu),
                           TC4X_CPU_ACCENSPRCFG(cpu),
                           TC4X_CPU_ACCENSPR(cpu, 0), TC4X_PROT_RANGES,
                           TC4X_ACCEN_WORDS, tags);
      tricore_grant_ranges(TC4X_CPU_PROTDLMUSE(cpu),
                           TC4X_CPU_ACCENDLMUCFG(cpu),
                           TC4X_CPU_ACCENDLMU(cpu, 0), TC4X_PROT_RANGES,
                           TC4X_ACCEN_WORDS, tags);
    }

  tricore_grant_ranges(TC4X_CPU_PROTSFRSE(0), TC4X_CPU_ACCENSFRCFG(0),
                       TC4X_CPU_ACCENSFR(0), TC4X_PROT_SFR_RANGES,
                       TC4X_ACCEN_SFR_WORDS, tags);

  putreg32(TC4X_PROT_STM(TC4X_PROT_STATE_RUN), TC4X_CPU_PROTSTMSE(0));
  putreg32(TC4X_PROT_STM(TC4X_PROT_STATE_CONFIG), TC4X_CPU_PROTSTMSE(0));
  modreg32(tags, tags, TC4X_CPU_ACCENSTMCFG_WRA(0));
  putreg32(TC4X_PROT_STM(TC4X_PROT_STATE_RUN), TC4X_CPU_PROTSTMSE(0));
}
#endif

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: up_cpu_start
 *
 * Description:
 *   Release a CPU at the common startup entry.
 *
 ****************************************************************************/

int up_cpu_start(int cpu)
{
  DEBUGASSERT(cpu >= 0 && cpu < CONFIG_NCPUS);

  putreg32((uint32_t)(uintptr_t)__start, TRICORE_START_PC(cpu));
  UP_DSB();
  modreg32(0, TRICORE_START_BHALT, TRICORE_START_HALT(cpu));
  UP_DSB();
  up_udelay(100);

  return OK;
}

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
  tricore_tp_boot(this_cpu());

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

#if !defined(CONFIG_UP) && defined(CONFIG_ARCH_CHIP_TC4X)
  /* Grant the cores access to each other's memories before the kernel
   * releases them.
   */

  tricore_grant_access();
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
  tricore_tp_boot(this_cpu());

#ifdef CONFIG_BMP
  /* The per-CPU heap of this core: the CPU0 window layout mirrored to
   * the base of this core's DSPR window.  The per-CPU heap descriptor
   * keeps the heaps independent, so no lock is shared with CPU0.
   */

#  ifdef MM_KERNEL_USRHEAP_INIT
  {
    uintptr_t delta = 0 - ((uintptr_t)up_cpu_index() << 28);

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

  tricore_cpu_boot(this_cpu());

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
