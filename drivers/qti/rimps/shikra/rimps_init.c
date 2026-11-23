/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * RIMPS CPU PLL bring-up for shikra.
 *
 * The vendor TZ reference enables each CPU PLL and parks its domain's mux on
 * it at a safe frequency. This file handles that static bring-up; rimps.c
 * configures the LUT-driven OSM/DCVS runtime and ACD/BCL/APM.
 *
 * PLL_CONFIG_CTL/PLL_TEST_CTL/PLL_USER_CTL are left at their power-on-reset
 * values, same as the vendor reference (its own comment marks them
 * "not urgent for RUMI"); this is carried forward as an open caveat rather
 * than silently resolved.
 */

#include <stddef.h>
#include <stdint.h>

#include <common/debug.h>
#include <drivers/delay_timer.h>
#include <lib/mmio.h>
#include <lib/utils_def.h>

#include <drivers/qti/rimps/rimps.h>

#include "rimps_hwio.h"

/* Cold-boot safe CPU PLL frequency: 652.8 MHz / 19.2 MHz XO = L-val 34. */
#define RIMPS_COLD_BOOT_L_VAL		34U

/* CFG_GFMUX source select to run the domain from its CPU PLL. */
#define RIMPS_GFMUX_SRC_CPUPLL_EARLY	2U

#define RIMPS_PLL_LOCK_POLL_RETRIES		1000U

static const uintptr_t rimps_pll_bases[] = {
	L3_APSS_KRYO_CLK_CTL_BASE,
	SILVER_APSS_KRYO_CLK_CTL_BASE,
	GOLD_APSS_KRYO_CLK_CTL_BASE,
};

static void rimps_enable_cpu_pll(uintptr_t base)
{
	uint32_t retry = RIMPS_PLL_LOCK_POLL_RETRIES;

	if (base == GOLD_APSS_KRYO_CLK_CTL_BASE) {
		mmio_write_32(GOLD_PLL_APC_PDN, 0U);
	}

	mmio_setbits_32(PLL_MODE(base), PLL_MODE_BYPASSNL_BMSK);
	udelay(5U);
	mmio_setbits_32(PLL_MODE(base), PLL_MODE_RESET_N_BMSK);

	while (((mmio_read_32(PLL_MODE(base)) &
		 PLL_MODE_PLL_LOCK_DET_BMSK) == 0U) &&
	       (--retry > 0U)) {
		udelay(1U);
	}

	if (retry == 0U) {
		WARN("rimps: CPU PLL @ 0x%lx lock timed out\n", base);
	}

	mmio_setbits_32(PLL_MODE(base), PLL_MODE_OUTCTRL_BMSK);
}

void rimps_cpu_pll_init(void)
{
	size_t i;

	for (i = 0U; i < ARRAY_SIZE(rimps_pll_bases); i++) {
		uintptr_t base = rimps_pll_bases[i];

		mmio_write_32(PLL_L_VAL(base), RIMPS_COLD_BOOT_L_VAL);
		rimps_enable_cpu_pll(base);
		mmio_clrsetbits_32(CFG_GFMUX(base),
				   CFG_GFMUX_GFMUX_SRC_SEL_LF_BMSK,
				   RIMPS_GFMUX_SRC_CPUPLL_EARLY <<
				   CFG_GFMUX_GFMUX_SRC_SEL_LF_SHFT);
	}
}
