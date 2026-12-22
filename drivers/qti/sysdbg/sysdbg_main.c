/*
 * Copyright (c) 2026, Qualcomm Innovation Center, Inc. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <stdbool.h>
#include <stddef.h>
#include <lib/mmio.h>
#include <lib/utils_def.h>
#include <common/debug.h>
#include <arch_helpers.h>
#include <plat/common/platform.h>
#include <drivers/qti/sysdbg/sysdbg_main.h>
#include <drivers/qti/sysdbg/sysdbg_reset.h>
#include <drivers/qti/sysdbg/sysdbg_target.h>
#include <drivers/qti/sysdbg/sysdbg_crumbs.h>
#include <drivers/qti/sysdbg/sysdbg_log.h>

#include <platform_def.h>

/*
 * Default cold boot hooks of the chipset contract, for a chipset whose SDI has
 * no cold boot part. A chipset overrides them as needed.
 */
#pragma weak sysdbg_cold_boot_init
#pragma weak sysdbg_target_info_update
#pragma weak sysdbg_target_enable

bool sysdbg_cold_boot_init(void)
{
	return true;
}

bool sysdbg_target_info_update(void)
{
	return true;
}

bool sysdbg_target_enable(void)
{
	return true;
}

int system_debug_main(void)
{
	bool status = true;

	NOTICE("SDI: Cold boot initialization started\n");

	status &= sysdbg_cold_boot_init();
	if (!status) {
		ERROR("SDI: Cold boot init failed\n");
		return SYSDBG_ERROR;
	}

	sysdbg_log_init();

	INFO("SDI: Collecting target information\n");
	status &= sysdbg_target_info_update();

	INFO("SDI: Enabling debug features\n");
	status &= sysdbg_target_enable();

	if (!status) {
		ERROR("SDI: Cold boot initialization incomplete\n");
		return SYSDBG_ERROR;
	}

	NOTICE("SDI: Cold boot initialization complete\n");
	return SYSDBG_SUCCESS;
}

/*===========================================================================
 * Crash Path Functions (SDI PASS1)
 * Ported from TZ.XF.5.36-00138-SHIKRA-1:
 * trustzone_images/core/systemdebug/sysdbg/qsee/src/sysdbg_main.c
 *===========================================================================
 */

/* External functions */
extern void sysdbg_reset_soc(void);

/* Pass 1 progress of each core, for inspection in the ramdump */
static volatile bool sysdbg_pass1_started[PLATFORM_CORE_COUNT];
static volatile bool sysdbg_pass1_done[PLATFORM_CORE_COUNT];

static inline uint64_t sysdbg_current_sp(void)
{
	uint64_t sp;

	__asm__ volatile ("mov %0, sp" : "=r" (sp));
	return sp;
}

/*
 * Run the chipset's pass 1 steps in order, logging the entry and exit of
 * each. A failing step ends the pass.
 */
static void sysdbg_execute_pass(const sysdbg_pass_data_t *pass,
				unsigned int cpu)
{
	bool status = true;
	unsigned int i;

	if (pass == NULL) {
		return;
	}

	SYSDBG_LOG_EVENT(PASS_ENTER, (uint64_t)(uintptr_t)sysdbg_execute_pass,
			 sysdbg_current_sp(), cpu);

	for (i = 0U; (i < pass->num_steps) && status; i++) {
		uintptr_t step = (uintptr_t)pass->steps[i];

		SYSDBG_LOG_EVENT(ENTER_FCN, step, cpu,
				 (pass->timestamp != NULL) ? pass->timestamp() : 0U);
		status = pass->steps[i]();
		SYSDBG_LOG_EVENT(EXIT_FCN, step, cpu,
				 (pass->timestamp != NULL) ? pass->timestamp() : 0U);
	}

	if (!status) {
		ERROR("SDI: pass 1 step %u failed\n", i - 1U);
	}

	SYSDBG_LOG_EVENT(PASS_EXIT, (uint64_t)(uintptr_t)sysdbg_execute_pass,
			 sysdbg_current_sp(), cpu);
}

/*
 * get_current_cpu_seq - Get current CPU sequential number
 *
 * Ported from TZ: qsee/src/sysdbg_system.c
 *
 * In TZ: uses tzbsp_cur_cpu_num()
 * In TFA: uses plat_my_core_pos()
 */
uint32_t get_current_cpu_seq(subsys_type subsystem)
{
	(void)subsystem;
	return (uint32_t)plat_my_core_pos();
}

/*
 * sysdbg_err_fatal_handler - Fatal error handler
 *
 * Ported from TZ: qsee/src/sysdbg_err.c
 *
 * TODO Phase 2: Implement full error handling
 */
void sysdbg_err_fatal_handler(void)
{
	/* Phase 1 stub: infinite WFI loop */
	while (1) {
		wfi();
	}
}

/*
 * system_debug_exit - Exit crash path and trigger reset
 *
 * Core 0 waits for all cores to complete, then triggers reset.
 * Other cores wait in WFI.
 */
void system_debug_exit(uint32_t cpu)
{
	static volatile bool set_complete_flag;

	if (cpu == 0U) {
		set_complete_flag = true;

		/* Core 0: Trigger SoC reset (never returns) */
		sysdbg_reset_soc();
	}

	/* Other cores: Wait for reset */
	while (!set_complete_flag) {
		wfi();
	}

	/* Should never reach here */
	while (1) {
		wfi();
	}
}

/*
 * system_debug_reset_entry - Main crash path entry point
 *
 * Called from the chipset's crash path entry code. Core 0 runs the chipset's
 * pass 1 steps, then exits and triggers the reset to the next pass.
 */
void system_debug_reset_entry(void)
{
	unsigned int cpu = plat_my_core_pos();

	sysdbg_pass1_started[cpu] = true;

	if (cpu == 0U) {
		sysdbg_execute_pass(sysdbg_pass_config(), cpu);
	}

	sysdbg_pass1_done[cpu] = true;
	dsbsy();

	system_debug_exit(cpu);
}
