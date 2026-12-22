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
#include <drivers/qti/sysdbg/sysdbg_mem_dump.h>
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

/*
 * Timestamp of the event log: the MPM global counter, read through its read
 * frame (the control frame reads as 0 in pass 1). Re-read HI to catch a carry
 * from LO.
 */
static uint64_t sysdbg_get_timestamp(void)
{
	uint32_t hi, lo;

	do {
		hi = mmio_read_32(HWIO_MPM_READ_CNTCV_HI_ADDR);
		lo = mmio_read_32(HWIO_MPM_READ_CNTCV_LO_ADDR);
	} while (hi != mmio_read_32(HWIO_MPM_READ_CNTCV_HI_ADDR));

	/* Same system counter, as seen by this core, if MPM is not readable */
	if ((hi == 0U) && (lo == 0U)) {
		return read_cntpct_el0();
	}

	return ((uint64_t)hi << 32) | lo;
}

static const sysdbg_pass_step_t sysdbg_pass_steps[] = {
	sysdbg_clock_init,
	sysdbg_memory_dump_init,
	sysdbg_icache_enable,
};

static const sysdbg_pass_data_t sysdbg_pass_data = {
	.steps = sysdbg_pass_steps,
	.num_steps = ARRAY_SIZE(sysdbg_pass_steps),
	.timestamp = sysdbg_get_timestamp,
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
