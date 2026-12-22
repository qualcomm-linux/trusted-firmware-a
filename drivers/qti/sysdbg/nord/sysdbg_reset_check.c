/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <stdint.h>

#include <drivers/qti/sysdbg/sysdbg.h>
#include <lib/mmio.h>

#include <sysdbg_hwio.h>

/*
 * Returns non-zero when this reset is the SDI debug (pass 1) reset rather
 * than a normal one. Called from plat_reset_handler, on the platform stack.
 */
unsigned int sysdbg_reset_check(void)
{
	uint32_t val;

	/* Any reset debug enable set (PMIC resin to secure watchdog)? */
	val = mmio_read_32(HWIO_AOSS_CC_RESET_DEBUG_ENABLE_ADDR);
	val = (val >> HWIO_AOSS_CC_RESET_DEBUG_ENABLE_PMIC_RESIN_RESET_DEBUG_EN_SHFT) &
	      ((1U << (HWIO_AOSS_CC_RESET_DEBUG_ENABLE_SECURE_WDOG_RESET_DEBUG_EN_SHFT -
		       HWIO_AOSS_CC_RESET_DEBUG_ENABLE_PMIC_RESIN_RESET_DEBUG_EN_SHFT + 1U)) - 1U);
	if (val == 0U) {
		return 0U;
	}

	/* Any debug reset cause set, other than CTI halt and SRST? */
	val = mmio_read_32(HWIO_AOSS_CC_RESET_STATUS_ADDR);
	val = (val >> HWIO_AOSS_CC_RESET_STATUS_SECURE_WDOG_EXPIRE_RESET_STATUS_SHFT) &
	      ((1U << (HWIO_AOSS_CC_RESET_STATUS_PMIC_ABNORMAL_RESIN_RESET_STATUS_SHFT -
		       HWIO_AOSS_CC_RESET_STATUS_SECURE_WDOG_EXPIRE_RESET_STATUS_SHFT + 1U)) - 1U);
	val &= ~HWIO_AOSS_CC_RESET_STATUS_PROC_HALT_CTI_STATUS_BMSK;
	val &= ~HWIO_AOSS_CC_RESET_STATUS_SRST_RESET_STATUS_BMSK;
	if (val == 0U) {
		return 0U;
	}

	/* Reset FSM in the debug pass 1 state? */
	val = mmio_read_32(HWIO_AOSS_CC_RESET_FSM_STATUS_ADDR) &
	      HWIO_AOSS_CC_RESET_FSM_STATUS_FSM_STATE_BMSK;

	return (val == AOSS_CC_RESET_FSM_STATE_DEBUG_PASS1) ? 1U : 0U;
}
