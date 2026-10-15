/*
 * Copyright (c) 2018, ARM Limited and Contributors. All rights reserved.
 * Copyright (c) 2018, 2020, The Linux Foundation. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */
#include <assert.h>

#include <arch_helpers.h>
#include <bl31/bl31.h>
#include <common/debug.h>
#include <drivers/delay_timer.h>
#include <drivers/qti/sail_comm/sail_comm.h>
#include <drivers/qti/sec_core/sec_core.h>
#include <lib/mmio.h>
#include <lib/psci/psci.h>
#include <platform.h>
#include <platform_def.h>
#include <qti_cpu.h>
#include <qti_plat.h>

#define QTI_LOCAL_PSTATE_MASK		((1 << QTI_LOCAL_PSTATE_WIDTH) - 1)

#if defined(QTI_NORD_LPM)
/* HLOS still supplies the legacy AffLvl field alongside Nord's 16-bit ID. */
#define QTI_NORD_STATE_ID_MASK		0xFFFFU
#define QTI_NORD_LEGACY_PWR_LVL_SHIFT	24U
#define QTI_NORD_LEGACY_PWR_LVL_MASK	(0x3U << QTI_NORD_LEGACY_PWR_LVL_SHIFT)
#endif

#if defined(PLAT_QTI_PSCI_FIELD_WIDTHS)
static const uint8_t qti_pstate_field_widths[PLAT_MAX_PWR_LVL + 1U] =
	PLAT_QTI_PSCI_FIELD_WIDTHS;
#endif

static unsigned int qti_pstate_field_width(unsigned int level)
{
#if defined(PLAT_QTI_PSCI_FIELD_WIDTHS)
	return qti_pstate_field_widths[level];
#else
	(void)level;
	return QTI_LOCAL_PSTATE_WIDTH;
#endif
}

#if PSCI_OS_INIT_MODE
static unsigned int qti_pstate_id_width(void)
{
	unsigned int level;
	unsigned int width = 0U;

	for (level = 0U; level <= PLAT_MAX_PWR_LVL; level++) {
		width += qti_pstate_field_width(level);
	}

	return width;
}
#endif

#if PSCI_EXTENDED_STATE_ID && PSCI_OS_INIT_MODE
/* HLOS supplies the topology power level in bits [25:24] with StateID. */
#define QTI_TOPOLOGY_PWR_LVL_SHIFT	24U
#define QTI_TOPOLOGY_PWR_LVL_MASK	(0x3U << QTI_TOPOLOGY_PWR_LVL_SHIFT)
#endif


#pragma weak plat_qti_set_cpupwrctlr_val
#pragma weak plat_qti_map_pstate_state

/* Stub function by default */
void plat_qti_set_cpupwrctlr_val(void)
{

}

/* Platforms without hardware-specific StateID fields use identity mapping. */
uint8_t plat_qti_map_pstate_state(unsigned int level, uint8_t state_id)
{
	(void)level;
	return state_id;
}


/*******************************************************************************
 * QTI standard platform handler called to check the validity of the power
 * state parameter. The power state parameter has to be a composite power
 * state.
 ******************************************************************************/
int qti_validate_power_state(unsigned int power_state,
			     psci_power_state_t *req_state)
{
	unsigned int state_id;
	unsigned int pstate_to_match = power_state;
	int i;
	const unsigned int *idle_states = plat_qti_pm_idle_states();
#if PSCI_OS_INIT_MODE
	unsigned int last_at_mask;
#if defined(QTI_NORD_LPM)
	unsigned int last_at_pwrlvl;
#endif
#endif
#if defined(QTI_NORD_LPM)
	unsigned int legacy_pwrlvl;
#elif PSCI_EXTENDED_STATE_ID && PSCI_OS_INIT_MODE
	unsigned int topology_pwr_lvl, target_pwr_lvl;
#endif

	assert(req_state);

#if PSCI_OS_INIT_MODE
	last_at_mask = QTI_LOCAL_PSTATE_MASK << qti_pstate_id_width();
#endif

#if defined(QTI_NORD_LPM)
	legacy_pwrlvl = (power_state & QTI_NORD_LEGACY_PWR_LVL_MASK) >>
		QTI_NORD_LEGACY_PWR_LVL_SHIFT;
	if (legacy_pwrlvl > PLAT_MAX_PWR_LVL) {
		WARN("NCC PSCI: invalid legacy affinity level %u in "
		     "power-state=0x%x\n", legacy_pwrlvl, power_state);
		return PSCI_E_INVALID_PARAMS;
	}
	pstate_to_match &= ~QTI_NORD_LEGACY_PWR_LVL_MASK;
#elif PSCI_EXTENDED_STATE_ID && PSCI_OS_INIT_MODE
	topology_pwr_lvl = (power_state & QTI_TOPOLOGY_PWR_LVL_MASK) >>
			   QTI_TOPOLOGY_PWR_LVL_SHIFT;
	pstate_to_match &= ~QTI_TOPOLOGY_PWR_LVL_MASK;
#endif

	/*
	 *  Currently we are using a linear search for finding the matching
	 *  entry in the idle power state array. This can be made a binary
	 *  search if the number of entries justify the additional complexity.
	 */
	for (i = 0; !!idle_states[i]; i++) {
#if PSCI_OS_INIT_MODE
		if ((pstate_to_match & ~last_at_mask) ==
		    idle_states[i])
#else
		if (pstate_to_match == idle_states[i])
#endif
			break;
	}

	/* Return error if entry not found in the idle state array */
	if (!idle_states[i]) {
#if defined(QTI_NCC_CPU)
		WARN("NCC PSCI: state-id 0x%x (power-state=0x%x) is not "
		     "advertised by the NCC idle-state table (type=%u)\n",
		     psci_get_pstate_id(power_state), power_state,
		     psci_get_pstate_type(power_state));
#endif
		return PSCI_E_INVALID_PARAMS;
	}

	i = 0;
	state_id = psci_get_pstate_id(power_state);
#if defined(QTI_NORD_LPM)
	state_id &= QTI_NORD_STATE_ID_MASK;
#if PSCI_OS_INIT_MODE
	last_at_pwrlvl = (psci_get_pstate_id(power_state) >>
			   qti_pstate_id_width()) & QTI_LOCAL_PSTATE_MASK;
#endif
#elif PSCI_EXTENDED_STATE_ID && PSCI_OS_INIT_MODE
	state_id &= ~QTI_TOPOLOGY_PWR_LVL_MASK;
#endif

	/* Parse and translate each hierarchy field into a platform local state. */
	for (i = QTI_PWR_LVL0; i <= PLAT_MAX_PWR_LVL; i++) {
		unsigned int width = qti_pstate_field_width((unsigned int)i);
		unsigned int field_mask = (1U << width) - 1U;
		uint8_t local_state = (uint8_t)(state_id & field_mask);

		req_state->pwr_domain_state[i] =
			plat_qti_map_pstate_state((unsigned int)i, local_state);
		state_id >>= width;
	}
#if PSCI_OS_INIT_MODE
#if defined(QTI_NORD_LPM)
	req_state->last_at_pwrlvl = last_at_pwrlvl;
#else
	req_state->last_at_pwrlvl = state_id & QTI_LOCAL_PSTATE_MASK;
#endif
#endif

#if PSCI_EXTENDED_STATE_ID && PSCI_OS_INIT_MODE && !defined(QTI_NORD_LPM)
	/*
	 * Validate HLOS's optional topology level against the highest non-RUN
	 * state in the composite StateID. Zero retains compatibility with
	 * callers that omit the topology-level field.
	 */
	target_pwr_lvl = PSCI_INVALID_PWR_LVL;
	for (i = (int)PLAT_MAX_PWR_LVL; i >= (int)PSCI_CPU_PWR_LVL; i--) {
		if (req_state->pwr_domain_state[i] != PSCI_LOCAL_STATE_RUN) {
			target_pwr_lvl = (unsigned int)i;
			break;
		}
	}

	if ((topology_pwr_lvl > PLAT_MAX_PWR_LVL) ||
	    ((topology_pwr_lvl != 0U) &&
	     (topology_pwr_lvl != target_pwr_lvl))) {
		return PSCI_E_INVALID_PARAMS;
	}
#endif

	return PSCI_E_SUCCESS;
}

/*******************************************************************************
 * PLATFORM FUNCTIONS
 ******************************************************************************/

/**
 * CPU power on function - ideally we want a wrapper since this function is
 * target specific. But to unblock teams.
 */
static int qti_cpu_power_on(u_register_t mpidr)
{
	int core_pos = plat_core_pos_by_mpidr(mpidr);

	/* If not valid mpidr, return error */
	if (core_pos < 0 || core_pos >= PLATFORM_CORE_COUNT) {
		return PSCI_E_INVALID_PARAMS;
	}

	return plat_qti_pwr_domain_on(mpidr, core_pos);
}

static bool is_cpu_off(const psci_power_state_t *target_state)
{
	if ((target_state->pwr_domain_state[QTI_PWR_LVL0] ==
	     QTI_LOCAL_STATE_OFF) ||
	    (target_state->pwr_domain_state[QTI_PWR_LVL0] ==
	     QTI_LOCAL_STATE_DEEPOFF)) {
		return true;
	} else {
		return false;
	}
}

static void qti_cpu_power_on_finish(const psci_power_state_t *target_state)
{
	const uint8_t *pwr_states =
	    (const uint8_t *)target_state->pwr_domain_state;

	plat_qti_pwr_domain_on_finish(plat_my_core_pos(), pwr_states);

	if (is_cpu_off(target_state)) {
		plat_qti_gic_cpuif_enable();
	}
}

static void qti_cpu_standby(plat_local_state_t cpu_state)
{
	u_register_t scr;

#if defined(QTI_NORD_LPM)
	if ((cpu_state == QTI_NORD_LOCAL_STATE_C3) ||
	    (cpu_state == QTI_NORD_LOCAL_STATE_C4)) {
		psci_power_state_t target_state = { { PSCI_LOCAL_STATE_RUN } };
		const uint8_t *pwr_states =
			(const uint8_t *)target_state.pwr_domain_state;

		/* Leave higher power domains running for CPU-only retention. */
		target_state.pwr_domain_state[PSCI_CPU_PWR_LVL] = cpu_state;
		if (read_isr_el1() != 0U) {
			return;
		}

		/* NCC permissions and wake routing must bracket the standby WFI. */
		plat_qti_pwr_domain_suspend(pwr_states);
		dsb();
		wfi();
		plat_qti_pwr_domain_suspend_finish(pwr_states);
		return;
	}
#endif

	assert(cpu_state == QTI_LOCAL_STATE_STB);

	/*
	 * Enter standby retention with a WFI, routing non-secure interrupts to
	 * EL3 to wake the CPU, then restore SCR_EL3 so they are handled in the
	 * non-secure world. Route both IRQ and FIQ: GICv3 delivers NS Group 1
	 * interrupts as FIQ, GICv2 as IRQ.
	 */
	scr = read_scr_el3();
	write_scr_el3(scr | SCR_IRQ_BIT | SCR_FIQ_BIT);
	isb();

	dsb();
	wfi();

	write_scr_el3(scr);
	isb();
}

static void qti_node_power_off(const psci_power_state_t *target_state)
{
	plat_qti_pwr_domain_off((const uint8_t *)target_state->pwr_domain_state);
	if (is_cpu_off(target_state)) {
		plat_qti_gic_cpuif_disable();
		plat_qti_set_cpupwrctlr_val();
	}
}

static void qti_node_suspend(const psci_power_state_t *target_state)
{
	plat_qti_pwr_domain_suspend((const uint8_t *)target_state->pwr_domain_state);
	if (is_cpu_off(target_state)) {
		plat_qti_gic_cpuif_disable();
		plat_qti_set_cpupwrctlr_val();
	}
}

static void qti_node_suspend_finish(const psci_power_state_t *target_state)
{
	const uint8_t *pwr_states =
	    (const uint8_t *)target_state->pwr_domain_state;
	plat_qti_pwr_domain_suspend_finish(pwr_states);
	if (is_cpu_off(target_state)) {
		plat_qti_gic_cpuif_enable();
	}
}

#define PS_HOLD_SETTLE_DELAY_MS		10U

static __dead2 void assert_ps_hold(void)
{
#ifdef QTI_PS_HOLD_REG
	mdelay(PS_HOLD_SETTLE_DELAY_MS);
	mmio_write_32(QTI_PS_HOLD_REG, 0);
	mdelay(1000);
#endif

	/* Should be dead before reaching this. */
	panic();
}

__dead2 void qti_system_off(void)
{
	qti_pmic_prepare_shutdown();
	qti_sail_comm_system_off();
	assert_ps_hold();
}

__dead2 void qti_system_reset(void)
{
	qti_pmic_prepare_reset();
	qti_sail_comm_system_reset();
	assert_ps_hold();
}

/*
 * qti_system_reset2
 *
 * Only vendor-specific reset types are supported, matching downstream TZ's
 * behavior: the architectural warm reset (is_vendor == 0) is rejected.
 * On a supported vendor type this does not return - PS_HOLD is deasserted
 * and the SoC resets.
 */
static int qti_system_reset2(int is_vendor, int reset_type, u_register_t cookie)
{
	int ret;

	if (!is_vendor) {
		return PSCI_E_NOT_SUPPORTED;
	}

	ret = qti_pmic_prepare_reset2((uint32_t)reset_type, (uint64_t)cookie);
	if (ret != PSCI_E_SUCCESS) {
		return ret;
	}

	/*
	 * Both vendor reset sub-types need a companion SAIL die heads-up
	 * before PS_HOLD is deasserted, same as the architectural
	 * SYSTEM_RESET: hard reset mirrors qti_system_reset()'s notification,
	 * while warm reset uses its own distinct SAIL message.
	 */
	if (((uint32_t)reset_type & QTI_RESET2_TYPE_MASK) == QTI_PON_CFG_HARD_RESET) {
		qti_sail_comm_system_reset();
	} else if (((uint32_t)reset_type & QTI_RESET2_TYPE_MASK) == QTI_PON_CFG_WARM_RESET) {
		qti_sail_comm_system_warm_reset();
	}

	assert_ps_hold();
}

void qti_get_sys_suspend_power_state(psci_power_state_t *req_state)
{
	int i;
	unsigned int state_id, power_state;
	const unsigned int *idle_states = plat_qti_pm_idle_states();

	for (i = 0; i <= PLAT_MAX_PWR_LVL; i++) {
		req_state->pwr_domain_state[i] = PSCI_LOCAL_STATE_RUN;
	}

	/*
	 * Find deepest state.
	 * The idle-states array is 0-terminated, so the deepest state is the
	 * last non-zero element, i.e. the one immediately before the terminator.
	 */
	i = 0;
	while (idle_states[i] != 0U) {
		i++;
	}

	/* Need at least one valid state before the terminator. */
	assert(i > 0);
	power_state = idle_states[i - 1];
	state_id = psci_get_pstate_id(power_state);

	/* Parse and translate all hierarchy fields, including the 8-bit level 2. */
	for (i = QTI_PWR_LVL0; i <= PLAT_MAX_PWR_LVL; i++) {
		unsigned int width = qti_pstate_field_width((unsigned int)i);
		unsigned int field_mask = (1U << width) - 1U;
		uint8_t local_state = (uint8_t)(state_id & field_mask);

		req_state->pwr_domain_state[i] =
			plat_qti_map_pstate_state((unsigned int)i, local_state);
		state_id >>= width;
	}

#if PSCI_OS_INIT_MODE
	req_state->last_at_pwrlvl = PLAT_MAX_PWR_LVL;
#endif
}

/*
 * psci_system_suspend() denies a request whose state does not power down the
 * system level, so SYSTEM_SUSPEND is only worth advertising when the deepest
 * idle state of the backend reaches it.
 */
static bool qti_sys_suspend_supported(void)
{
	psci_power_state_t state;

	qti_get_sys_suspend_power_state(&state);

	return state.pwr_domain_state[PLAT_MAX_PWR_LVL] != PSCI_LOCAL_STATE_RUN;
}

/*
 * Structure containing platform specific PSCI operations. Common
 * PSCI layer will use this.
 */
static plat_psci_ops_t plat_qti_psci_pm_ops = {
	.pwr_domain_on = qti_cpu_power_on,
	.pwr_domain_on_finish = qti_cpu_power_on_finish,
	.cpu_standby = qti_cpu_standby,
	.pwr_domain_off = qti_node_power_off,
	.pwr_domain_suspend = qti_node_suspend,
	.pwr_domain_suspend_finish = qti_node_suspend_finish,
	.system_off = qti_system_off,
	.system_reset = qti_system_reset,
	.system_reset2 = qti_system_reset2,
	.get_node_hw_state = NULL,
	.translate_power_state_by_mpidr = NULL,
	.validate_power_state = qti_validate_power_state,
};

/**
 * The QTI Standard platform definition of platform porting API
 * `plat_setup_psci_ops`.
 */
int plat_setup_psci_ops(uintptr_t sec_entrypoint,
			const plat_psci_ops_t **psci_ops)
{
	int err;

	qti_sec_core_remap((uintptr_t)bl31_warm_entrypoint);

	err = plat_qti_pwr_psci_init((uintptr_t)bl31_warm_entrypoint);
	if (err != PSCI_E_SUCCESS) {
		return err;
	}

	if (qti_sys_suspend_supported()) {
		plat_qti_psci_pm_ops.get_sys_suspend_power_state =
			qti_get_sys_suspend_power_state;
	}

	*psci_ops = &plat_qti_psci_pm_ops;

	return err;
}
