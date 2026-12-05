/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Shikra CPRH closed-loop voltage control for the APC rail. Thread numbers
 * follow hardware order: Silver, L3, Gold. APM uses automatic mode.
 */

#include <stddef.h>
#include <stdint.h>

#include <common/debug.h>
#include <drivers/qti/cprh/cprh.h>
#include <drivers/qti/saw/saw.h>
#include <drivers/qti/vpp/vpp.h>
#include <lib/mmio.h>
#include <lib/utils_def.h>

#include "cprh_hwio.h"

#define CPRH_CORE_VERIFY(x)					\
	do {							\
		if ((x) == 0) {				\
			ERROR("cprh: invariant failed: %s\n", #x); \
			panic();				\
		}						\
	} while (0)

#define CPRH_BASE			0x0fba0000UL
#define CPRH_REFCLK_RATE_KHZ		19200U
#define CPRH_BASE_VOLTAGE_MV		400U
#define CPRH_VOLTAGE_MULTIPLIER		4U
#define CPRH_TARGET_MULTIPLIER		4U
#define CPRH_SENSOR_COUNT		10U
#define CPRH_L3_SENSOR_MASK		0x0fU
#define CPRH_GOLD_SENSOR_MASK		0x380U

static const char * const cprh_clock_names[] = { "Silver", "L3", "Gold" };

struct cprh_corner {
	uint8_t vc;
	uint8_t ro;
	uint16_t ceil_voltage;
	uint16_t floor_voltage;
	uint16_t target_delta;
};

static void cprh_configure_controller(void)
{
	uintptr_t base = CPRH_BASE;
	uint8_t idx;

	/* Registers required for minimal CPR operation. */
	/* Update individual fields without disturbing adjacent register bits. */
	mmio_clrbits_32(HWIO_CPR_FSM_CTL_ADDR(base), HWIO_CPR_FSM_CTL_LOOP_EN_BMSK);
	mmio_clrbits_32(HWIO_CPR_FSM_CTL_ADDR(base), HWIO_CPR_FSM_CTL_COUNT_MODE_BMSK);
	mmio_clrsetbits_32(HWIO_CPR_FSM_CTL_ADDR(base), HWIO_CPR_FSM_CTL_COUNT_REPEAT_BMSK,
			   (20U << HWIO_CPR_FSM_CTL_COUNT_REPEAT_SHFT) &
			   HWIO_CPR_FSM_CTL_COUNT_REPEAT_BMSK);
	mmio_clrsetbits_32(HWIO_CPR_FSM_CTL_ADDR(base), HWIO_CPR_FSM_CTL_IDLE_CLOCKS_BMSK,
			   (10U << HWIO_CPR_FSM_CTL_IDLE_CLOCKS_SHFT) &
			   HWIO_CPR_FSM_CTL_IDLE_CLOCKS_BMSK);
	mmio_clrbits_32(HWIO_CPRH_CTL_ADDR(base), HWIO_CPRH_CTL_INITIAL_MODE_BMSK);
	mmio_clrsetbits_32(HWIO_CPRH_CTL_ADDR(base), HWIO_CPRH_CTL_BASE_VOLTAGE_BMSK,
			   ((CPRH_BASE_VOLTAGE_MV / CPRH_VOLTAGE_MULTIPLIER) <<
			    HWIO_CPRH_CTL_BASE_VOLTAGE_SHFT) & HWIO_CPRH_CTL_BASE_VOLTAGE_BMSK);
	mmio_clrsetbits_32(HWIO_CPRH_CTL_ADDR(base), HWIO_CPRH_CTL_VOLTAGE_MULTIPLIER_BMSK,
			   (CPRH_VOLTAGE_MULTIPLIER <<
			    HWIO_CPRH_CTL_VOLTAGE_MULTIPLIER_SHFT) &
			   HWIO_CPRH_CTL_VOLTAGE_MULTIPLIER_BMSK);
	mmio_write_32(HWIO_CPR_TIMER_AUTO_CONT_ADDR(base), 0x17700U);
	mmio_clrsetbits_32(HWIO_CPR_STEP_QUOT_INIT_ADDR(base),
			   HWIO_CPR_STEP_QUOT_INIT_STEP_QUOT_INIT_MAX_BMSK,
			   (7U << HWIO_CPR_STEP_QUOT_INIT_STEP_QUOT_INIT_MAX_SHFT) &
			   HWIO_CPR_STEP_QUOT_INIT_STEP_QUOT_INIT_MAX_BMSK);
	mmio_clrsetbits_32(HWIO_CPR_STEP_QUOT_INIT_ADDR(base),
			   HWIO_CPR_STEP_QUOT_INIT_STEP_QUOT_INIT_MIN_BMSK,
			   (7U << HWIO_CPR_STEP_QUOT_INIT_STEP_QUOT_INIT_MIN_SHFT) &
			   HWIO_CPR_STEP_QUOT_INIT_STEP_QUOT_INIT_MIN_BMSK);
	mmio_setbits_32(HWIO_CPR_TIMER_CLAMP_ADDR(base),
			HWIO_CPR_TIMER_CLAMP_THREAD_AGGREGATION_EN_BMSK);
	mmio_clrsetbits_32(HWIO_CPR_SAW_ERROR_STEP_LIMIT_ADDR(base),
			   HWIO_CPR_SAW_ERROR_STEP_LIMIT_DN_ERROR_STEP_LIMIT_BMSK,
			   (1U << HWIO_CPR_SAW_ERROR_STEP_LIMIT_DN_ERROR_STEP_LIMIT_SHFT) &
			   HWIO_CPR_SAW_ERROR_STEP_LIMIT_DN_ERROR_STEP_LIMIT_BMSK);
	mmio_clrsetbits_32(HWIO_CPR_SAW_ERROR_STEP_LIMIT_ADDR(base),
			   HWIO_CPR_SAW_ERROR_STEP_LIMIT_UP_ERROR_STEP_LIMIT_BMSK,
			   (1U << HWIO_CPR_SAW_ERROR_STEP_LIMIT_UP_ERROR_STEP_LIMIT_SHFT) &
			   HWIO_CPR_SAW_ERROR_STEP_LIMIT_UP_ERROR_STEP_LIMIT_BMSK);
	mmio_setbits_32(HWIO_CPR_MISC_REGISTER_ADDR(base),
			HWIO_CPR_MISC_REGISTER_RESET_STEP_QUOT_LOOP_EN_BMSK);
	mmio_write_32(HWIO_CPR_SENSOR_MASK_WRITEn_ADDR(base, 0), CPRH_GOLD_SENSOR_MASK);
	mmio_write_32(HWIO_CPR_SENSOR_BYPASS_WRITEn_ADDR(base, 0), 0U);

	/* Registers required for per core/temperature adjustment. */
	mmio_clrsetbits_32(HWIO_CPR_MISC_REGISTER_ADDR(base),
			   HWIO_CPR_MISC_REGISTER_TEMP_SENSOR_ID_START_BMSK,
			   (1U << HWIO_CPR_MISC_REGISTER_TEMP_SENSOR_ID_START_SHFT) &
			   HWIO_CPR_MISC_REGISTER_TEMP_SENSOR_ID_START_BMSK);
	mmio_clrsetbits_32(HWIO_CPR_MISC_REGISTER_ADDR(base),
			   HWIO_CPR_MISC_REGISTER_TEMP_SENSOR_ID_END_BMSK,
			   (6U << HWIO_CPR_MISC_REGISTER_TEMP_SENSOR_ID_END_SHFT) &
			   HWIO_CPR_MISC_REGISTER_TEMP_SENSOR_ID_END_BMSK);
	mmio_clrbits_32(HWIO_CPR_MISC_REGISTER_ADDR(base),
			HWIO_CPR_MISC_REGISTER_THREAD_HAS_ALWAYS_VOTE_BMSK);
	mmio_clrbits_32(HWIO_CPR_MARGIN_ADJ_CTL_ADDR(base),
			HWIO_CPR_MARGIN_ADJ_CTL_CORE_ADJ_EN_BMSK);
	mmio_setbits_32(HWIO_CPR_MARGIN_ADJ_CTL_ADDR(base),
			HWIO_CPR_MARGIN_ADJ_CTL_TEMP_ADJ_EN_BMSK);
	mmio_setbits_32(HWIO_CPR_MARGIN_ADJ_CTL_ADDR(base),
			HWIO_CPR_MARGIN_ADJ_CTL_KV_MARGIN_ADJ_EN_BMSK);
	mmio_clrbits_32(HWIO_CPR_MARGIN_ADJ_CTL_ADDR(base),
			HWIO_CPR_MARGIN_ADJ_CTL_INITIAL_TEMP_BAND_BMSK);
	mmio_clrsetbits_32(HWIO_CPR_MARGIN_ADJ_CTL_ADDR(base),
			   HWIO_CPR_MARGIN_ADJ_CTL_LOWER_VOLTAGE_WAIT_SELECT_BMSK,
			   (1U << HWIO_CPR_MARGIN_ADJ_CTL_LOWER_VOLTAGE_WAIT_SELECT_SHFT) &
			   HWIO_CPR_MARGIN_ADJ_CTL_LOWER_VOLTAGE_WAIT_SELECT_BMSK);
	mmio_clrsetbits_32(HWIO_CPR_MARGIN_ADJ_CTL_ADDR(base),
			   HWIO_CPR_MARGIN_ADJ_CTL_PMIC_STEP_SIZE_BMSK,
			   (4U << HWIO_CPR_MARGIN_ADJ_CTL_PMIC_STEP_SIZE_SHFT) &
			   HWIO_CPR_MARGIN_ADJ_CTL_PMIC_STEP_SIZE_BMSK);
	mmio_setbits_32(HWIO_CPR_MARGIN_ADJ_CTL_ADDR(base),
			HWIO_CPR_MARGIN_ADJ_CTL_CLOSED_LOOP_EN_BMSK);
	mmio_clrsetbits_32(HWIO_CPR_MARGIN_ADJ_CTL_ADDR(base),
			   HWIO_CPR_MARGIN_ADJ_CTL_MAX_NUM_CORES_BMSK,
			   (4U << HWIO_CPR_MARGIN_ADJ_CTL_MAX_NUM_CORES_SHFT) &
			   HWIO_CPR_MARGIN_ADJ_CTL_MAX_NUM_CORES_BMSK);
	mmio_clrsetbits_32(HWIO_CPR_MARGIN_TEMP_CORE_TIMERS_ADDR(base),
			   HWIO_CPR_MARGIN_TEMP_CORE_TIMERS_TIMER_SETTLE_VOLTAGE_COUNT_BMSK,
			   (23U <<
			    HWIO_CPR_MARGIN_TEMP_CORE_TIMERS_TIMER_SETTLE_VOLTAGE_COUNT_SHFT) &
			   HWIO_CPR_MARGIN_TEMP_CORE_TIMERS_TIMER_SETTLE_VOLTAGE_COUNT_BMSK);
	mmio_clrsetbits_32(HWIO_CPR_MARGIN_TEMP_CORE_TIMERS_ADDR(base),
			   HWIO_CPR_MARGIN_TEMP_CORE_TIMERS_TIMER_LOWER_VOLTAGE_COUNT_BMSK,
			   (0x4b00U <<
			    HWIO_CPR_MARGIN_TEMP_CORE_TIMERS_TIMER_LOWER_VOLTAGE_COUNT_SHFT) &
			   HWIO_CPR_MARGIN_TEMP_CORE_TIMERS_TIMER_LOWER_VOLTAGE_COUNT_BMSK);

	/* Assign sensor to a thread. */
	for (idx = 0; idx < CPRH_SENSOR_COUNT; idx++) {
		mmio_write_32(HWIO_CPR_SENSOR_THREAD_n_ADDR(base, idx),
			      (CPRH_L3_SENSOR_MASK >> idx) & 0x1U);
	}

	/* Write 0x2 only where the thread2 mask bits are set. */
	for (idx = 0; idx < CPRH_SENSOR_COUNT; idx++) {
		if (((CPRH_GOLD_SENSOR_MASK >> idx) & 0x1U) != 0U) {
			mmio_write_32(HWIO_CPR_SENSOR_THREAD_n_ADDR(base, idx), 0x2U);
		}
	}

	mmio_clrsetbits_32(HWIO_CPR_MARGIN_ADJ_CTL_ADDR(base),
			   HWIO_CPR_MARGIN_ADJ_CTL_KV_MARGIN_ADJ_SINGLE_STEP_QUOT_BMSK,
			   (5U << HWIO_CPR_MARGIN_ADJ_CTL_KV_MARGIN_ADJ_SINGLE_STEP_QUOT_SHFT) &
			   HWIO_CPR_MARGIN_ADJ_CTL_KV_MARGIN_ADJ_SINGLE_STEP_QUOT_BMSK);
	mmio_clrsetbits_32(HWIO_CPR_BIST_CHAIN_CHECK0_ADDR(base),
			   HWIO_CPR_BIST_CHAIN_CHECK0_SCLK_CNT_EXPECTED_BMSK,
			   (0x42U << HWIO_CPR_BIST_CHAIN_CHECK0_SCLK_CNT_EXPECTED_SHFT) &
			   HWIO_CPR_BIST_CHAIN_CHECK0_SCLK_CNT_EXPECTED_BMSK);
	mmio_write_32(HWIO_CPRH_MISC_REGISTER2_ADDR(base), 0xfff52af0U);
	mmio_setbits_32(HWIO_CPRH_DCVS_SETTLE_TIMER_CONFIG_ADDR(base),
			HWIO_CPRH_DCVS_SETTLE_TIMER_CONFIG_AVG_ABORT_AUTOCONTTIMER_BMSK);
	mmio_write_32(HWIO_CPRH_ACD_DCVS_DISABLE_CONFIG_ADDR(base), 0x1e000U);
}

static void cprh_configure_thread(uint8_t thread)
{
	uintptr_t base = CPRH_BASE;

	mmio_clrsetbits_32(HWIO_CPR_THRESHOLD_t_ADDR(base, thread),
			   HWIO_CPR_THRESHOLD_t_DN_THRESHOLD_BMSK,
			   (2U << HWIO_CPR_THRESHOLD_t_DN_THRESHOLD_SHFT) &
			   HWIO_CPR_THRESHOLD_t_DN_THRESHOLD_BMSK);
	mmio_clrsetbits_32(HWIO_CPR_THRESHOLD_t_ADDR(base, thread),
			   HWIO_CPR_THRESHOLD_t_UP_THRESHOLD_BMSK,
			   (2U << HWIO_CPR_THRESHOLD_t_UP_THRESHOLD_SHFT) &
			   HWIO_CPR_THRESHOLD_t_UP_THRESHOLD_BMSK);
	mmio_clrbits_32(HWIO_CPR_THRESHOLD_t_ADDR(base, thread),
			HWIO_CPR_THRESHOLD_t_CONSECUTIVE_DN_BMSK);
	mmio_clrbits_32(HWIO_CPR_THRESHOLD_t_ADDR(base, thread),
			HWIO_CPR_THRESHOLD_t_CONSECUTIVE_UP_BMSK);
}

static void cprh_configure_corner(uint8_t thread, const struct cprh_corner *corner)
{
	uintptr_t addr = HWIO_CPRH_VIRTUAL_CORNER_t_v_ADDR(CPRH_BASE, thread, corner->vc);

	mmio_clrsetbits_32(addr,
			   HWIO_CPRH_VIRTUAL_CORNER_t_v_INITIAL_VOLTAGE_BMSK,
			   ((uint32_t)corner->ceil_voltage <<
			    HWIO_CPRH_VIRTUAL_CORNER_t_v_INITIAL_VOLTAGE_SHFT) &
			   HWIO_CPRH_VIRTUAL_CORNER_t_v_INITIAL_VOLTAGE_BMSK);
	mmio_clrsetbits_32(addr,
			   HWIO_CPRH_VIRTUAL_CORNER_t_v_FLOOR_VOLTAGE_BMSK,
			   ((uint32_t)corner->floor_voltage <<
			    HWIO_CPRH_VIRTUAL_CORNER_t_v_FLOOR_VOLTAGE_SHFT) &
			   HWIO_CPRH_VIRTUAL_CORNER_t_v_FLOOR_VOLTAGE_BMSK);
	mmio_clrsetbits_32(addr,
			   HWIO_CPRH_VIRTUAL_CORNER_t_v_RO_SELECT_BMSK,
			   ((uint32_t)corner->ro << HWIO_CPRH_VIRTUAL_CORNER_t_v_RO_SELECT_SHFT) &
			   HWIO_CPRH_VIRTUAL_CORNER_t_v_RO_SELECT_BMSK);
	mmio_clrbits_32(addr,
			HWIO_CPRH_VIRTUAL_CORNER_t_v_CPR_CL_DISABLE_BMSK);
	mmio_setbits_32(addr,
			HWIO_CPRH_VIRTUAL_CORNER_t_v_CORE_TEMP_MARGIN_DISABLE_BMSK);
	mmio_clrbits_32(addr,
			HWIO_CPRH_VIRTUAL_CORNER_t_v_LAST_GOOD_KNOWN_VOLTAGE_EN_BMSK);
	mmio_clrsetbits_32(addr,
			   HWIO_CPRH_VIRTUAL_CORNER_t_v_TARGET_DELTA_BMSK,
			   ((uint32_t)corner->target_delta <<
			    HWIO_CPRH_VIRTUAL_CORNER_t_v_TARGET_DELTA_SHFT) &
			   HWIO_CPRH_VIRTUAL_CORNER_t_v_TARGET_DELTA_BMSK);
}

static uint32_t cprh_get_target(uint8_t thread, uint8_t ro)
{
	return mmio_read_32(HWIO_CPR_TARGET0_t_m_ADDR(CPRH_BASE, thread, 0) +
			     (uint32_t)ro * 4U);
}

static uint32_t cprh_get_base_voltage(void)
{
	return (mmio_read_32(HWIO_CPRH_CTL_ADDR(CPRH_BASE)) &
		HWIO_CPRH_CTL_BASE_VOLTAGE_BMSK) >> HWIO_CPRH_CTL_BASE_VOLTAGE_SHFT;
}

static void cprh_init_base_targets(uint8_t thread, const vpp_t *vpp)
{
	uint32_t base_target;
	uint32_t idx;

	for (idx = 0; idx < vpp->cnt; idx++) {
		/* Base target is the lowest target quotient required by a frequency. */
		base_target = cprh_get_target(thread, vpp->cprh[idx].ro);

		if (base_target == 0U || base_target > vpp->cprh[idx].target_quot) {
			mmio_write_32(HWIO_CPR_TARGET0_t_m_ADDR(CPRH_BASE, thread, 0) +
				      (uint32_t)vpp->cprh[idx].ro * 4U, vpp->cprh[idx].target_quot);
		}

		/* Multiple gcnt can be programmed. */
		mmio_write_32(HWIO_CPR_GCNT0_ADDR(CPRH_BASE, vpp->cprh[idx].ro),
			      (CPRH_REFCLK_RATE_KHZ / 1000U) & HWIO_CPR_GCNT0_GCNT0_BMSK);

		/* Ensure floor voltage is larger than the base voltage. */
		CPRH_CORE_VERIFY((cprh_get_base_voltage() *
				  CPRH_VOLTAGE_MULTIPLIER) < vpp->cprh[idx].floor_mV);
	}
}

static void cprh_init_corners(uint8_t thread, const vpp_t *vpp)
{
	struct cprh_corner vc;
	uint32_t base_target;
	uint32_t target_delta;
	uint32_t idx;

	for (idx = 0; idx < vpp->cnt; idx++) {
		/* Update target delta. */
		base_target = cprh_get_target(thread, vpp->cprh[idx].ro);

		target_delta = div_round_up(vpp->cprh[idx].target_quot - base_target,
					   CPRH_TARGET_MULTIPLIER);

		/* Validate target delta fits in 9 bits. */
		CPRH_CORE_VERIFY(target_delta < (1U << 9));

		vc.vc = vpp->cprh[idx].vc;
		vc.ceil_voltage = vpp->cprh[idx].ceil_mV;
		vc.floor_voltage = vpp->cprh[idx].floor_mV;
		vc.target_delta = (uint16_t)target_delta;
		vc.ro = vpp->cprh[idx].ro;

		/* Update floor/ceil voltage based on the base voltage and voltage multiplier. */
		vc.ceil_voltage = vc.ceil_voltage / CPRH_VOLTAGE_MULTIPLIER -
				   cprh_get_base_voltage();
		vc.floor_voltage = vc.floor_voltage / CPRH_VOLTAGE_MULTIPLIER -
				    cprh_get_base_voltage();

		/* Validate voltage being programmed fits in 8 bits. */
		CPRH_CORE_VERIFY(vc.ceil_voltage < (1U << 8));
		CPRH_CORE_VERIFY(vc.floor_voltage < (1U << 8));

		cprh_configure_corner(thread, &vc);
	}
}

static void cprh_init_apm_corner(uint8_t thread)
{
	struct cprh_corner vc = {0};
	uint16_t threshold_mV;

	vpp_get_apm_vc("APC", cprh_clock_names[thread], &vc.vc,
		       &threshold_mV, &vc.ceil_voltage);

	vc.ceil_voltage = vc.ceil_voltage / CPRH_VOLTAGE_MULTIPLIER -
			   (uint16_t)cprh_get_base_voltage();
	vc.floor_voltage = vc.ceil_voltage;
	cprh_configure_corner(thread, &vc);

	mmio_clrsetbits_32(HWIO_CPRH_MISC_REGISTER2_ADDR(CPRH_BASE),
			   HWIO_CPRH_MISC_REGISTER2_APM_THRESHOLD_BMSK,
			   ((uint32_t)threshold_mV << HWIO_CPRH_MISC_REGISTER2_APM_THRESHOLD_SHFT) &
			   HWIO_CPRH_MISC_REGISTER2_APM_THRESHOLD_BMSK);
	mmio_setbits_32(HWIO_CPRH_MISC_REGISTER2_ADDR(CPRH_BASE),
			HWIO_CPRH_MISC_REGISTER2_APM_INTERFACE_EN_BMSK);
}

void cprh_init(void)
{
	uint8_t thread;

	cprh_configure_controller();

	for (thread = 0U; thread < ARRAY_SIZE(cprh_clock_names); thread++) {
		const vpp_t *vpp;

		cprh_configure_thread(thread);
		vpp = vpp_get_plan("APC", cprh_clock_names[thread]);
		CPRH_CORE_VERIFY(vpp != NULL);
		cprh_init_base_targets(thread, vpp);
		cprh_init_corners(thread, vpp);
		cprh_init_apm_corner(thread);
	}

	/* Hand voltage control to hardware only after all targets are programmed. */
	saw_avs_enable(1U);
	mmio_setbits_32(HWIO_CPRH_CTL_ADDR(CPRH_BASE),
			HWIO_CPRH_CTL_DCVSH_ENABLED_BMSK);
	mmio_setbits_32(HWIO_CPR_FSM_CTL_ADDR(CPRH_BASE),
			HWIO_CPR_FSM_CTL_LOOP_EN_BMSK);
}
