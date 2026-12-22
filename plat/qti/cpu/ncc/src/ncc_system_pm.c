/*
 * Copyright (c) 2026 Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <arch_helpers.h>
#include <common/debug.h>
#include <drivers/delay_timer.h>
#include <drivers/qti/pdc/pdc_seq.h>
#include <lib/mmio.h>

#include <ncc_hwio.h>
#include <ncc_system_pm.h>
#include <ncc_timer.h>
#include <qti_platform_pm.h>

/* Bound a failed LLCC transition instead of holding the PM lock forever. */
#define NCC_LLCC_TIMEOUT_US	1000U

static struct pdc_seq *ncc_apss_pdc;
static bool ncc_system_active;
static bool ncc_llcc_restore;
static bool ncc_pdc_timer_active;

uint8_t ncc_system_lpm_state(uint8_t state_id)
{
	uint8_t pdc_mode = (state_id >> 4U) & 7U;

	if (state_id == 1U) {
		return QTI_NORD_LOCAL_STATE_SS1;
	}
	if (((state_id & 0xfU) == 3U) && (pdc_mode >= 1U) && (pdc_mode <= 4U)) {
		return QTI_NORD_LOCAL_STATE_SS3_BASE + (pdc_mode - 1U) +
		       (((state_id >> 7U) & 1U) * NCC_SS3_LLCC_OFF);
	}
	return QTI_LOCAL_STATE_RUN;
}

uint8_t ncc_system_lpm_coordinate(const uint8_t *states, unsigned int count)
{
	unsigned int caps = NCC_SS3_CAP_MASK;
	uint8_t target = QTI_LOCAL_STATE_DEEPOFF;
	bool ss1 = false;
	bool ss3 = false;
	unsigned int i;

	for (i = 0U; i < count; i++) {
		if (states[i] == QTI_NORD_LOCAL_STATE_SS1) {
			ss1 = true;
		} else if ((states[i] >= QTI_NORD_LOCAL_STATE_SS3_BASE) &&
			   (states[i] <= QTI_NORD_LOCAL_STATE_SS3_LAST)) {
			caps &= states[i] - QTI_NORD_LOCAL_STATE_SS3_BASE;
			ss3 = true;
		} else if ((states[i] < QTI_LOCAL_STATE_OFF) ||
			   (states[i] > QTI_LOCAL_STATE_DEEPOFF)) {
			return QTI_LOCAL_STATE_RUN;
		}
		if (states[i] < target) {
			target = states[i];
		}
	}
	if (ss1) {
		return QTI_NORD_LOCAL_STATE_SS1;
	}
	if (ss3) {
		/* CX collapse, AOSS sleep and LLCC off each need unanimous votes. */
		return QTI_NORD_LOCAL_STATE_SS3_BASE + caps;
	}
	return target;
}

static void ncc_set_system_permissions(uint32_t permissions)
{
	mmio_clrsetbits_32(NCC_CLUSTER_LPM_CTRL_BASE +
			  NCC_CLUSTER_LPM_CTRL_SS_LPM_MODE,
			  NCC_SS_LPM_MODE_MASK, permissions);
}

static uintptr_t ncc_llcc_cpu_base(void)
{
	return NCC_LLCC_TRP_BASE + NCC_LLCC_CPU_SCID * NCC_LLCC_SCID_STRIDE;
}

static bool ncc_llcc_set_active(bool active)
{
	uintptr_t base = ncc_llcc_cpu_base();
	uint32_t opcode = active ? NCC_LLCC_ACTIVATE : NCC_LLCC_DEACTIVATE;
	uint32_t busy = active ? NCC_LLCC_STATUS_DEACTIVE : NCC_LLCC_STATUS_ACTIVE;
	uint64_t timeout = timeout_init_us(NCC_LLCC_TIMEOUT_US);

	mmio_write_32(base + NCC_LLCC_ACT_CTRL, opcode | NCC_LLCC_ACT_TRIGGER);
	mmio_write_32(base + NCC_LLCC_ACT_CTRL, opcode);
	while ((mmio_read_32(base + NCC_LLCC_STATUS) & busy) != 0U) {
		if (timeout_elapsed(timeout)) {
			ERROR("NCC: LLCC %s timed out\n", active ? "activate" : "deactivate");
			return false;
		}
	}

	return true;
}

bool ncc_system_lpm_init(void)
{
	ncc_set_system_permissions(0U);
	ncc_apss_pdc = pdc_seq_get(PDC_SEQ_APPS);
	if (ncc_apss_pdc == NULL) {
		WARN("NCC: APSS PDC unavailable; disabling SS3\n");
		return false;
	}

	mmio_clrbits_32(NCC_GICSLP_CTRL, NCC_GICSLP_DISABLE_EXT_INTF);
	mmio_setbits_32(NCC_GICSLP_SEQ_CFG0, NCC_GICSLP_SEQ_EN);
	return true;
}

void ncc_system_lpm_exit(void)
{
	if (!ncc_system_active && !ncc_pdc_timer_active && !ncc_llcc_restore) {
		return;
	}

	/* Prevent another entry before restoring the shared system state. */
	ncc_set_system_permissions(0U);
	dsbsy();
	if (ncc_llcc_restore) {
		if (!ncc_llcc_set_active(true)) {
			/* Returning to a CPU with an unrestored cache is not recoverable. */
			panic();
		}
		ncc_llcc_restore = false;
	}
	if (ncc_pdc_timer_active) {
		(void)pdc_seq_clear_wakeup_time(ncc_apss_pdc);
		ncc_pdc_timer_active = false;
	}
	ncc_system_active = false;
}

bool ncc_system_lpm_enter(uint8_t state, uint64_t wakeup)
{
	uint8_t caps;
	uint16_t pdc_mode;

	if (ncc_system_active) {
		return false;
	}
	isb();
	if ((wakeup != NCC_TIMER_UNSET) && (wakeup <= read_cntpct_el0())) {
		return false;
	}
	if (state == QTI_NORD_LOCAL_STATE_SS1) {
		ncc_set_system_permissions(NCC_SS_LPM_MODE_SS1_EN);
		ncc_system_active = true;
		return true;
	}
	if ((state < QTI_NORD_LOCAL_STATE_SS3_BASE) ||
	    (state > QTI_NORD_LOCAL_STATE_SS3_LAST) || (ncc_apss_pdc == NULL)) {
		return false;
	}

	caps = state - QTI_NORD_LOCAL_STATE_SS3_BASE;
	pdc_mode = 1U + (caps & (NCC_SS3_CX_OFF | NCC_SS3_AOSS_SLEEP));
	if (pdc_seq_set_lpm(ncc_apss_pdc, pdc_mode) != PDC_SEQ_SUCCESS) {
		return false;
	}
	if (wakeup == NCC_TIMER_UNSET) {
		if (pdc_seq_clear_wakeup_time(ncc_apss_pdc) != PDC_SEQ_SUCCESS) {
			return false;
		}
	} else {
		if (pdc_seq_set_wakeup_time(ncc_apss_pdc, wakeup) != PDC_SEQ_SUCCESS) {
			return false;
		}
		ncc_pdc_timer_active = true;
	}

	if ((caps & NCC_SS3_LLCC_OFF) != 0U) {
		ncc_llcc_restore = (mmio_read_32(ncc_llcc_cpu_base() + NCC_LLCC_STATUS) &
				    NCC_LLCC_STATUS_ACTIVE) != 0U;
		if (ncc_llcc_restore && !ncc_llcc_set_active(false)) {
			ncc_system_lpm_exit();
			return false;
		}
	}

	/* Arm SS3 only after its PDC, timer and cache prerequisites are ready. */
	dsbsy();
	isb();
	if ((wakeup != NCC_TIMER_UNSET) && (wakeup <= read_cntpct_el0())) {
		ncc_system_lpm_exit();
		return false;
	}
	ncc_set_system_permissions(NCC_SS_LPM_MODE_MASK);
	ncc_system_active = true;
	return true;
}
