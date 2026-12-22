/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <cdefs.h>
#include <stdbool.h>
#include <stdint.h>

#include <arch.h>
#include <arch_helpers.h>
#include <drivers/qti/sysdbg/sysdbg_reset.h>
#include <drivers/qti/sysdbg/sysdbg_target.h>
#include <lib/mmio.h>
#include <lib/utils_def.h>

#include <sysdbg_hwio.h>
#include <sysdbg_target_config.h>

uintptr_t sysdbg_get_shared_imem_base(void)
{
	return SYSTEM_SHAREDIMEM_BASE;
}

/* Pass 1: vote for the QDSS configuration clock */
static bool sysdbg_clock_init(void)
{
	mmio_setbits_32(HWIO_GCC_APCS_TZ_CLOCK_BRANCH_ENA_VOTE_ADDR,
			HWIO_GCC_APCS_TZ_CLOCK_BRANCH_ENA_VOTE_QDSS_CFG_AHB_CLK_ENA_BMSK);

	return true;
}

/* Pass 1: run with the instruction cache on */
static bool sysdbg_icache_enable(void)
{
	write_sctlr_el3(read_sctlr_el3() | SCTLR_I_BIT);
	isb();

	return true;
}

static const sysdbg_pass_step_t sysdbg_pass_steps[] = {
	sysdbg_clock_init,
	sysdbg_icache_enable,
};

static const sysdbg_pass_data_t sysdbg_pass_data = {
	.steps = sysdbg_pass_steps,
	.num_steps = ARRAY_SIZE(sysdbg_pass_steps),
};

const sysdbg_pass_data_t *sysdbg_pass_config(void)
{
	return &sysdbg_pass_data;
}

static void __dead2 sysdbg_wait_for_reset(void)
{
	while (true) {
		wfi();
	}
}

/*
 * End of pass 1. The reset itself comes from the AOSS reset FSM when its
 * pass 1 timer expires, so the core only waits for it.
 */
void sysdbg_target_reset_soc(void)
{
	dsbsy();
	sysdbg_wait_for_reset();
}
