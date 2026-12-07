/*
 * Copyright (c) 2023-2025, ARM Limited and Contributors. All rights reserved.
 * Copyright (c) 2023-2025, Qualcomm Technologies, Inc. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * NCC PSCI platform hooks.
 *
 * Implements the plat_qti_pwr_* interface consumed by
 * plat/qti/common/src/qti_pm.c. CPU power-on is delegated to CPUCP; idle and
 * suspend entry use NCC LPM permissions, matching the Nord PSCI implementation.
 *
 * Reference SCMI implementation:
 *   cpucp/hostlib/host_v2/init/common/scmi_power.c
 *
 * Integration with qti_pm.c:
 *   qti_pm.c owns the plat_psci_ops_t table and plat_setup_psci_ops().
 *   This file provides the platform-specific back-end that qti_pm.c calls
 *   through the plat_qti_pwr_* function pointers declared in qti_plat.h.
 */

#include <arch_helpers.h>
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <common/debug.h>
#include <lib/mmio.h>
#include <lib/psci/psci.h>

#include <platform_def.h>
#include <qti_cpu.h>
#include <qti_plat.h>

#include <drivers/arm/gicv3.h>
#include <drivers/qti/qtimer/qtimer_ncc.h>
#include <drivers/qti/rsc/rsc.h>
#include <hwm_lock.h>
#include <lib/spinlock.h>
#include <ncc_cpu_power.h>
#include <ncc_hwio.h>

/* Nord uses a 16-bit composite StateID; these LPMs retain CPU context. */
#define NCC_PSTATE_ID_MASK		0xFFFFU
#define NCC_PSTATE(state_id)	((state_id) & NCC_PSTATE_ID_MASK)

/* HLOS composite StateIDs: CPU[3:0], cluster[7:4], system[15:8]. */
#define NCC_STATEID_C3		(0x2U)
#define NCC_STATEID_C4		(0x3U)
#define NCC_STATEID_CL4		(NCC_STATEID_C4 | (0x4U << 4U))
#define NCC_STATEID_CL5		(NCC_STATEID_C4 | (0x5U << 4U))
#define NCC_SYSTEM_STATE_SS1	(0x1U)
#define NCC_STATEID_SS1		(NCC_STATEID_CL5 | (NCC_SYSTEM_STATE_SS1 << 8U))
#define NCC_STATEID_SYS_C3	(NCC_STATEID_CL5 | (0xC3U << 8U))
#define NCC_TIMER_UNSET		UINT64_MAX
#define NCC_IDLE_CL5_INDEX	3U
#define NCC_IDLE_SS1_INDEX	4U
#define NCC_IDLE_SYS_C3_INDEX	5U

enum ncc_lpm_state {
	NCC_LPM_STATE_INVALID,
	NCC_LPM_STATE_C3,
	NCC_LPM_STATE_C4,
	NCC_LPM_STATE_CL4,
	NCC_LPM_STATE_CL5,
};

/*
 * HLOS StateID fields use NCC mode IDs, while PSCI coordination expects the
 * platform's local-state values. SS1 is supported as a context-retaining
 * system state; SS2/SS3 and system C3 remain clamped to RUN until their
 * sequencer paths are integrated.
 */
uint8_t plat_qti_map_pstate_state(unsigned int level, uint8_t state_id)
{
	switch (level) {
	case QTI_PWR_LVL0:
		if (state_id == NCC_STATEID_C3) {
			return QTI_NORD_LOCAL_STATE_C3;
		}
		if (state_id == NCC_STATEID_C4) {
			return QTI_NORD_LOCAL_STATE_C4;
		}
		break;
	case QTI_PWR_LVL1:
		if (state_id == 0x4U) {
			return QTI_NORD_LOCAL_STATE_CL4;
		}
		if (state_id == 0x5U) {
			return QTI_NORD_LOCAL_STATE_CL5;
		}
		break;
	case QTI_PWR_LVL2:
		if (state_id == NCC_SYSTEM_STATE_SS1) {
			return QTI_NORD_LOCAL_STATE_SS1;
		}
		if (state_id == 0xC3U) {
			return QTI_LOCAL_STATE_RUN;
		}
		break;
	default:
		break;
	}

	return state_id;
}

/* --------------------------------------------------------------------------
 * Per-cluster NCC LPM vote tracking
 *
 * A cluster LPM permission is enabled only after every physical core is
 * either initially offline or has entered a cluster-collapse-eligible LPM
 * and PSCI has coordinated a CL4/CL5 request.
 * -------------------------------------------------------------------------- */

/*
 * Spin lock protecting the NCC LPM state and powered-down core counts
 * against concurrent access from multiple TF-A CPU contexts.
 * Static zero-initialisation is sufficient; spin_lock() / spin_unlock()
 * require no explicit init call.
 */
static spinlock_t ncc_pm_lock;

static unsigned int ncc_lpm_vote_count[PLAT_CLUSTER_COUNT];
static bool ncc_core_lpm_vote[PLATFORM_CORE_COUNT];
static bool ncc_cluster_cl5_active[PLAT_CLUSTER_COUNT];
static bool ncc_cluster_timer_active[PLAT_CLUSTER_COUNT];
static bool ncc_cluster_timer_ready;
static bool ncc_cluster_cl3_notified[PLAT_CLUSTER_COUNT];
static bool ncc_cluster_cl4_active[PLAT_CLUSTER_COUNT];
static uint64_t ncc_core_timer_deadline[PLATFORM_CORE_COUNT];
static uint64_t ncc_saved_icc_ap1r0[PLATFORM_CORE_COUNT];
static bool ncc_saved_icc_ap1r0_valid[PLATFORM_CORE_COUNT];
static u_register_t ncc_saved_scr_el3[PLATFORM_CORE_COUNT];
static bool ncc_saved_scr_el3_valid[PLATFORM_CORE_COUNT];

static const qti_qtimer_id_t ncc_cluster_qtimer[PLAT_CLUSTER_COUNT] = {
	QTI_TID_QTMR_FR3,
	QTI_TID_QTMR_FR4,
	QTI_TID_QTMR_FR5,
};

/* --------------------------------------------------------------------------
 * NCC LPM register helpers
 * -------------------------------------------------------------------------- */

/*
 * ncc_config_core_lpm - enable/disable C3/C4 LPM permission for a core.
 *
 * @cpu_id      physical core index (will be masked to per-cluster index)
 * @state_id    STATE_C3 or STATE_C4
 * @addr_offset cluster register base offset (cluster_id * NCC_CLUSTER_STRIDE)
 * @enable      1 = allow LPM entry, 0 = disallow
 */
static void ncc_config_core_lpm(uint8_t cpu_id, plat_local_state_t state_id,
				uint64_t addr_offset, uint8_t enable)
{
	uint64_t val;

	cpu_id = cpu_id % PLAT_CORE_COUNT_PER_CLUSTER;

	switch (state_id) {
	case STATE_C4:
		val = mmio_read_64((unsigned long)(
			NCC0_NCC_NCC_ARCH_0_NCC_PWR_CFG1 + addr_offset));
		if (enable)
			val |= (((0x1 << cpu_id) & OK2ENTERC4_MASK)
				<< OK2ENTERC4_SHIFT);
		else
			val &= ~(((0x1 << cpu_id) & OK2ENTERC4_MASK)
				 << OK2ENTERC4_SHIFT);
		mmio_write_64(NCC0_NCC_NCC_ARCH_0_NCC_PWR_CFG1 + addr_offset,
			      val);
		[[fallthrough]];
	case STATE_C3:
		val = mmio_read_64((unsigned long)(
			NCC0_NCC_NCC_ARCH_0_NCC_PWR_CFG1 + addr_offset));
		if (enable)
			val |= (((0x1 << cpu_id) & OK2ENTERC3_MASK)
				<< OK2ENTERC3_SHIFT);
		else
			val &= ~(((0x1 << cpu_id) & OK2ENTERC3_MASK)
				 << OK2ENTERC3_SHIFT);
		mmio_write_64(NCC0_NCC_NCC_ARCH_0_NCC_PWR_CFG1 + addr_offset,
			      val);
		break;
	default:
		break;
	}
}

/*
 * ncc_config_cluster_lpm - enable/disable CL4/CL5 LPM permission for a
 * cluster.
 *
 * @state_id    STATE_CL4 or STATE_CL5
 * @addr_offset cluster register base offset
 * @enable      1 = allow LPM entry, 0 = disallow
 *
 * CL4 also requires CL3 to be enabled; both bits are managed together.
 * CL5 falls through to CL4 so both levels are configured atomically.
 */
static void ncc_config_cluster_lpm(plat_local_state_t state_id,
				   uint64_t addr_offset, uint8_t enable)
{
	uint64_t val;

	switch (state_id) {
	case STATE_CL5:
		val = mmio_read_64((unsigned long)(
			NCC0_NCC_NCC_ARCH_0_NCC_BOOT_CFG1 + addr_offset));
		if (enable)
			val |= ((0x1 & OK2ENTERCL5_MASK) << OK2ENTERCL5_SHIFT);
		else
			val &= ~((0x1 & OK2ENTERCL5_MASK) << OK2ENTERCL5_SHIFT);
		mmio_write_64(NCC0_NCC_NCC_ARCH_0_NCC_BOOT_CFG1 + addr_offset,
			      val);
		[[fallthrough]];
	case STATE_CL4:
		val = mmio_read_64((unsigned long)(
			NCC0_NCC_NCC_ARCH_0_NCC_PWR_CFG1 + addr_offset));
		if (enable) {
			val |= ((0x1 & OK2ENTERCL4_MASK) << OK2ENTERCL4_SHIFT);
			/* CL3 must be enabled for CL4 to work */
			val |= ((0x1 & OK2ENTERCL3_MASK) << OK2ENTERCL3_SHIFT);
		} else {
			val &= ~((0x1 & OK2ENTERCL4_MASK) << OK2ENTERCL4_SHIFT);
			val &= ~((0x1 & OK2ENTERCL3_MASK) << OK2ENTERCL3_SHIFT);
		}
		mmio_write_64(NCC0_NCC_NCC_ARCH_0_NCC_PWR_CFG1 + addr_offset,
			      val);
		break;
	default:
		break;
	}
}

static uint64_t ncc_read_enabled_timer_deadline(void)
{
	uint64_t ctl;
	uint64_t cval;
	uint64_t deadline = NCC_TIMER_UNSET;

#define NCC_READ_TIMER_SYSREG(_reg, _value) \
	__asm__ volatile("mrs %0, " #_reg : "=r"(_value))

	NCC_READ_TIMER_SYSREG(cntp_ctl_el0, ctl);
	if ((ctl & 1U) != 0U) {
		NCC_READ_TIMER_SYSREG(cntp_cval_el0, cval);
		deadline = cval;
	}

	NCC_READ_TIMER_SYSREG(cntv_ctl_el0, ctl);
	if ((ctl & 1U) != 0U) {
		NCC_READ_TIMER_SYSREG(cntv_cval_el0, cval);
		if (cval < deadline) {
			deadline = cval;
		}
	}

	NCC_READ_TIMER_SYSREG(cnthp_ctl_el2, ctl);
	if ((ctl & 1U) != 0U) {
		NCC_READ_TIMER_SYSREG(cnthp_cval_el2, cval);
		if (cval < deadline) {
			deadline = cval;
		}
	}

	NCC_READ_TIMER_SYSREG(cnthv_ctl_el2, ctl);
	if ((ctl & 1U) != 0U) {
		NCC_READ_TIMER_SYSREG(cnthv_cval_el2, cval);
		if (cval < deadline) {
			deadline = cval;
		}
	}

#undef NCC_READ_TIMER_SYSREG
	return deadline;
}

/*
 * Migrate the earliest enabled architectural timer in a cluster to its
 * always-on NCC frame. The timer owner is the core routed to receive the
 * frame interrupt after CL5 wake.
 */
static bool ncc_start_cluster_timer(unsigned int cluster_id)
{
	unsigned int first_core = cluster_id * PLAT_CORE_COUNT_PER_CLUSTER;
	unsigned int core_pos;
	unsigned int target_core = PLATFORM_CORE_COUNT;
	uint64_t timer_deadline = NCC_TIMER_UNSET;
	uint64_t counter_freq;
	uint64_t now;
	uint64_t ticks;
	uint64_t timeout_us;
	u_register_t target_mpidr;
	int ret;

	assert(cluster_id < PLAT_CLUSTER_COUNT);
	if (!ncc_cluster_timer_ready || ncc_cluster_timer_active[cluster_id]) {
		return false;
	}

	for (core_pos = first_core;
	     core_pos < first_core + PLAT_CORE_COUNT_PER_CLUSTER; ++core_pos) {
		if (ncc_core_timer_deadline[core_pos] < timer_deadline) {
			timer_deadline = ncc_core_timer_deadline[core_pos];
			target_core = core_pos;
		}
	}

	/* No enabled CPU timer needs to wake this collapsed cluster. */
	if (target_core == PLATFORM_CORE_COUNT) {
		return true;
	}

	counter_freq = read_cntfrq_el0();
	if (counter_freq == 0U) {
		return false;
	}

	now = read_cntpct_el0();
	ticks = timer_deadline > now ? timer_deadline - now : 0U;
	timeout_us = (ticks / counter_freq) * 1000000ULL;
	timeout_us += (((ticks % counter_freq) * 1000000ULL) +
		       counter_freq - 1U) / counter_freq;
	if (timeout_us == 0U) {
		timeout_us = 1U;
	}

	/* Nord encodes cluster in MPIDR.AFF2 and core in MPIDR.AFF1. */
	target_mpidr = ((u_register_t)cluster_id << MPIDR_AFF2_SHIFT) |
		       ((u_register_t)(target_core %
			       PLAT_CORE_COUNT_PER_CLUSTER) << MPIDR_AFF1_SHIFT);
	ret = qti_qtimer_ncc_cl_sleep_timer_start(ncc_cluster_qtimer[cluster_id],
						   timeout_us,
						   target_mpidr);
	if (ret != 0) {
		ERROR("NCC: cluster %u timer migration failed (%d)\n",
		      cluster_id, ret);
		return false;
	}

	ncc_cluster_timer_active[cluster_id] = true;
	return true;
}

static void ncc_set_cluster_clock_override(unsigned int cluster_id,
					   bool enable)
{
	uintptr_t reg = NCC_NCC_UDBG_BASE +
			(uint64_t)cluster_id * NCC_CLUSTER_STRIDE +
			NCC_NCC_UDBG_HID34_EL3;
	uint64_t val = mmio_read_64(reg);

	if (enable) {
		val |= NCC_HID34_CAGPSML3CGOVRRIDE;
	} else {
		val &= ~NCC_HID34_CAGPSML3CGOVRRIDE;
	}
	mmio_write_64(reg, val);
}

/* Restore the Nord MPAM defaults lost by CL5 cluster power collapse. */
static void ncc_restore_mpam(unsigned int cluster_id)
{
	uintptr_t s_llc0 = NCC_MPAM_S_LLC0_BASE +
			   (uint64_t)cluster_id * NCC_CLUSTER_STRIDE;
	uintptr_t s_llc3 = NCC_MPAM_S_LLC3_BASE +
			   (uint64_t)cluster_id * NCC_CLUSTER_STRIDE;
	uintptr_t ns_llc0 = NCC_MPAM_NS_LLC0_BASE +
			    (uint64_t)cluster_id * NCC_CLUSTER_STRIDE;
	uintptr_t ns_llc3 = NCC_MPAM_NS_LLC3_BASE +
			    (uint64_t)cluster_id * NCC_CLUSTER_STRIDE;
	uint32_t val;

	mmio_write_32(s_llc0 + NCC_MPAM_PART_SEL, 0U);
	mmio_write_32(ns_llc0 + NCC_MPAM_PART_SEL, 0U);

	val = mmio_read_32(s_llc3 + NCC_MPAM_SLC_SCID);
	mmio_write_32(s_llc3 + NCC_MPAM_SLC_SCID,
		      (val & ~NCC_MPAM_SLC_SCID_MASK) | 1U);
	val = mmio_read_32(ns_llc3 + NCC_MPAM_SLC_SCID);
	mmio_write_32(ns_llc3 + NCC_MPAM_SLC_SCID,
		      (val & ~NCC_MPAM_SLC_SCID_MASK) | 1U);

	val = mmio_read_32(s_llc0 + NCC_MPAM_PRI);
	mmio_write_32(s_llc0 + NCC_MPAM_PRI, val & ~NCC_MPAM_PRI_DSPRI_MASK);
	val = mmio_read_32(ns_llc0 + NCC_MPAM_PRI);
	mmio_write_32(ns_llc0 + NCC_MPAM_PRI, val & ~NCC_MPAM_PRI_DSPRI_MASK);
}

/* Match downstream qsee_cpu_lpm_sysini()'s cluster-level SCMI payload. */
static bool ncc_cluster_cl3_enter(unsigned int cluster_id)
{
	u_register_t cluster_mpidr =
		(u_register_t)cluster_id << MPIDR_AFF2_SHIFT;
	uint32_t ret;

	if (ncc_cluster_cl3_notified[cluster_id]) {
		return true;
	}

	ncc_set_cluster_clock_override(cluster_id, true);
	ret = cpucp_apss_power_state_notify(cluster_mpidr, POWER_STATE_ON,
					    POWER_STATE_CL3);
	if (ret != 0U) {
		ncc_set_cluster_clock_override(cluster_id, false);
		ERROR("NCC: cluster %u CL3-entry notification failed (%u)\n",
		      cluster_id, ret);
		return false;
	}

	ncc_cluster_cl3_notified[cluster_id] = true;
	return true;
}

static void ncc_cluster_cl3_exit(unsigned int cluster_id)
{
	u_register_t cluster_mpidr =
		(u_register_t)cluster_id << MPIDR_AFF2_SHIFT;
	uint32_t ret;

	if (!ncc_cluster_cl3_notified[cluster_id]) {
		return;
	}

	ret = cpucp_apss_power_state_notify(cluster_mpidr, POWER_STATE_CL3,
					    POWER_STATE_ON);
	if (ret != 0U) {
		WARN("NCC: cluster %u CL3-exit notification failed (%u)\n",
		     cluster_id, ret);
	}

	ncc_cluster_cl3_notified[cluster_id] = false;
}

static void ncc_cluster_cl4_exit(unsigned int cluster_id)
{
	uint64_t addr_offset = (uint64_t)cluster_id * NCC_CLUSTER_STRIDE;

	ncc_config_cluster_lpm(STATE_CL4, addr_offset, 0U);
	ncc_restore_mpam(cluster_id);
	ncc_set_cluster_clock_override(cluster_id, false);
	ncc_cluster_cl4_active[cluster_id] = false;
	ncc_cluster_cl3_exit(cluster_id);
}

static void ncc_cluster_cl5_exit(unsigned int cluster_id)
{
	uint64_t addr_offset = (uint64_t)cluster_id * NCC_CLUSTER_STRIDE;
	uint64_t val;
	int ret;

	/* Prevent a second entry before restoring state clobbered by CL5. */
	ncc_config_cluster_lpm(STATE_CL5, addr_offset, 0U);

	val = mmio_read_64(NCC0_NCC_NCC_ARCH_0_NCC_BOOT_CFG1 + addr_offset);
	mmio_write_64(NCC0_NCC_NCC_ARCH_0_NCC_BOOT_CFG1 + addr_offset,
		      val | NCC_BOOT_CFG1_SKIPARCHRESTORE);

	val = mmio_read_64(NCC0_NCC_NCC_ARCH_0_NCC_PWR_CFG1 + addr_offset);
	val |= NCC_PWR_CFG1_OK2SWOFFCAGSRAM |
	       NCC_PWR_CFG1_OK2SWOFFCAGLOGIC |
	       NCC_PWR_CFG1_OK2SWOFFCPUSRAM |
	       NCC_PWR_CFG1_OK2SWOFFCPULOGIC;
	mmio_write_64(NCC0_NCC_NCC_ARCH_0_NCC_PWR_CFG1 + addr_offset, val);

	if (ncc_cluster_timer_active[cluster_id]) {
		ret = qti_qtimer_ncc_cl_sleep_timer_cancel(
			ncc_cluster_qtimer[cluster_id]);
		if (ret != 0) {
			WARN("NCC: cluster %u timer cancel failed (%d)\n",
			     cluster_id, ret);
		} else {
			ncc_cluster_timer_active[cluster_id] = false;
		}
	}

	ncc_restore_mpam(cluster_id);
	ncc_set_cluster_clock_override(cluster_id, false);
	ncc_cluster_cl5_active[cluster_id] = false;
	ncc_cluster_cl3_exit(cluster_id);
}

static bool ncc_cluster_cl5_enter(unsigned int cluster_id)
{
	int ret;

	if (!ncc_start_cluster_timer(cluster_id)) {
		return false;
	}

	if (!ncc_cluster_cl3_enter(cluster_id)) {
		if (ncc_cluster_timer_active[cluster_id]) {
			ret = qti_qtimer_ncc_cl_sleep_timer_cancel(
				ncc_cluster_qtimer[cluster_id]);
			if (ret == 0) {
				ncc_cluster_timer_active[cluster_id] = false;
			} else {
				WARN("NCC: cluster %u timer cancel failed (%d)\n",
				     cluster_id, ret);
			}
		}
		return false;
	}

	ncc_cluster_cl5_active[cluster_id] = true;
	return true;
}

static void ncc_cluster_lpm_init(void)
{
	unsigned int cluster_id;

	for (cluster_id = 0U; cluster_id < PLAT_CLUSTER_COUNT; ++cluster_id) {
		mmio_write_32(NCC_CLUSTER_LPM_CTRL_BASE +
			      NCC_CLUSTER_LPM_CTRL_CL5_TRIG_CTRL +
			      (4U * cluster_id), 1U);
		mmio_write_32(NCC_CLUSTER_LPM_CTRL_BASE +
			      NCC_CLUSTER_LPM_CTRL_DBG_PWRUP_WAKE_CFG +
			      (4U * cluster_id), 0U);
	}
}

static bool ncc_rsc_init(void)
{
	rsc_handle apss_rsc = NULL;
	rsc_result_t ret;

	rsc_driver_init();
	if (rsc_get_handles("apss", 1U, &apss_rsc) != 1U) {
		WARN("NCC: APSS RSC instance unavailable; disabling SS1\n");
		return false;
	}

	ret = rsc_instance_init(apss_rsc);
	if (ret != RSC_SUCCESS) {
		WARN("NCC: APSS RSC sequence setup failed (%u); disabling SS1\n",
		     (unsigned int)ret);
		return false;
	}

	return true;
}

static void ncc_set_ss1_lpm(bool enable)
{
	uintptr_t ss_lpm_mode = NCC_CLUSTER_LPM_CTRL_BASE +
				NCC_CLUSTER_LPM_CTRL_SS_LPM_MODE;

	if (enable) {
		mmio_setbits_32(ss_lpm_mode, NCC_SS_LPM_MODE_SS1_EN);
	} else {
		mmio_clrbits_32(ss_lpm_mode, NCC_SS_LPM_MODE_SS1_EN);
	}
}

/* Caller must hold ncc_pm_lock. */
static void ncc_set_core_lpm_vote(unsigned int core_pos,
				  unsigned int cluster_id, bool lpm_vote)
{
	assert(core_pos < PLATFORM_CORE_COUNT);
	assert(cluster_id < PLAT_CLUSTER_COUNT);

	if (ncc_core_lpm_vote[core_pos] == lpm_vote) {
		return;
	}

	if (lpm_vote) {
		if (ncc_lpm_vote_count[cluster_id] <
		    PLAT_CORE_COUNT_PER_CLUSTER) {
			++ncc_lpm_vote_count[cluster_id];
		}
	} else if (ncc_lpm_vote_count[cluster_id] > 0U) {
		--ncc_lpm_vote_count[cluster_id];
	}

	ncc_core_lpm_vote[core_pos] = lpm_vote;
}

/* Translate coordinated PSCI local states to the NCC LPM mode to program. */
static enum ncc_lpm_state ncc_suspend_lpm_idx(const uint8_t *pwr_states)
{
	/* Cluster states overlap CPU state values, so test cluster first. */
	if ((pwr_states[QTI_PWR_LVL1] == QTI_NORD_LOCAL_STATE_CL5) ||
	    (pwr_states[QTI_PWR_LVL1] == STATE_CL5)) {
		return NCC_LPM_STATE_CL5;
	}

	if ((pwr_states[QTI_PWR_LVL1] == QTI_NORD_LOCAL_STATE_CL4) ||
	    (pwr_states[QTI_PWR_LVL1] == STATE_CL4)) {
		return NCC_LPM_STATE_CL4;
	}

	if ((pwr_states[QTI_PWR_LVL0] == QTI_NORD_LOCAL_STATE_C4) ||
	    (pwr_states[QTI_PWR_LVL0] == STATE_C4)) {
		return NCC_LPM_STATE_C4;
	}

	if ((pwr_states[QTI_PWR_LVL0] == QTI_NORD_LOCAL_STATE_C3) ||
	    (pwr_states[QTI_PWR_LVL0] == STATE_C3)) {
		return NCC_LPM_STATE_C3;
	}

	return NCC_LPM_STATE_INVALID;
}

/*
 * Configure this CPU's NCC LPM permission from the coordinated PSCI state.
 * C3 is not a vote for cluster collapse. C4 and CL4/CL5 are context-retaining
 * LPMs; cluster permission is enabled only for an explicit PSCI cluster
 * request after every core in the cluster has voted.
 * Caller must hold ncc_pm_lock.
 */
static bool ncc_configure_lpm(const uint8_t *pwr_states, unsigned int core_pos,
			      unsigned int cluster_id, bool enable)
{
	uint64_t addr_offset = (uint64_t)cluster_id * NCC_CLUSTER_STRIDE;
	enum ncc_lpm_state lpm_state = ncc_suspend_lpm_idx(pwr_states);
	uint8_t cpu_id = (uint8_t)(core_pos % PLAT_CORE_COUNT_PER_CLUSTER);

	if (lpm_state == NCC_LPM_STATE_C3) {
		ncc_config_core_lpm(cpu_id, STATE_C3, addr_offset,
				    enable ? 1U : 0U);
		return true;
	}

	if ((lpm_state != NCC_LPM_STATE_C4) &&
	    (lpm_state != NCC_LPM_STATE_CL4) &&
	    (lpm_state != NCC_LPM_STATE_CL5)) {
		return false;
	}

	if (enable) {
		ncc_config_core_lpm(cpu_id, STATE_C4, addr_offset, 1U);
		ncc_set_core_lpm_vote(core_pos, cluster_id, true);

		if ((lpm_state == NCC_LPM_STATE_CL5) &&
		    (ncc_lpm_vote_count[cluster_id] ==
		     PLAT_CORE_COUNT_PER_CLUSTER)) {
			if (ncc_cluster_cl5_enter(cluster_id)) {
				ncc_config_cluster_lpm(STATE_CL5, addr_offset, 1U);
			} else {
				WARN("NCC: cluster %u CL5 setup failed; keeping cluster on\n",
				     cluster_id);
			}
		} else if ((lpm_state == NCC_LPM_STATE_CL4) &&
			   (ncc_lpm_vote_count[cluster_id] ==
			    PLAT_CORE_COUNT_PER_CLUSTER)) {
			if (ncc_cluster_cl3_enter(cluster_id)) {
				ncc_config_cluster_lpm(STATE_CL4, addr_offset, 1U);
				ncc_cluster_cl4_active[cluster_id] = true;
			} else {
				WARN("NCC: cluster %u CL4 setup failed; keeping cluster on\n",
				     cluster_id);
			}
		}
	} else {
		/*
		 * The first CPU to wake may have entered with a shallower local
		 * cluster state than the last CPU that completed coordination.
		 * Clear any cluster permission when this is the first wake.
		 */
		if (ncc_lpm_vote_count[cluster_id] ==
		    PLAT_CORE_COUNT_PER_CLUSTER) {
			if (ncc_cluster_cl5_active[cluster_id]) {
				ncc_cluster_cl5_exit(cluster_id);
			} else if (ncc_cluster_cl4_active[cluster_id]) {
				ncc_cluster_cl4_exit(cluster_id);
			} else {
				ncc_config_cluster_lpm(STATE_CL5, addr_offset, 0U);
			}
		}

		ncc_config_core_lpm(cpu_id, STATE_C4, addr_offset, 0U);
		ncc_set_core_lpm_vote(core_pos, cluster_id, false);
	}

	return true;
}

/* Nord NCCHAM-1350: preserve EL3 active priorities across NCC LPM entry. */
static void ncc_save_gic_active_priorities(unsigned int core_pos)
{
	assert(core_pos < PLATFORM_CORE_COUNT);
	__asm__ volatile("mrs %0, ICC_AP1R0_EL1"
			 : "=r"(ncc_saved_icc_ap1r0[core_pos]));
	ncc_saved_icc_ap1r0_valid[core_pos] = true;
	dsbsy();
}

static void ncc_restore_gic_active_priorities(unsigned int core_pos)
{
	assert(core_pos < PLATFORM_CORE_COUNT);

	if (!ncc_saved_icc_ap1r0_valid[core_pos]) {
		return;
	}

	dsbsy();
	__asm__ volatile("msr ICC_AP1R0_EL1, %0\n\tisb"
			 : : "r"(ncc_saved_icc_ap1r0[core_pos]) : "memory");
	ncc_saved_icc_ap1r0_valid[core_pos] = false;
}

/* Route wake interrupts to EL3 while a context-retaining LPM executes WFI. */
static void ncc_route_wake_interrupts_to_el3(unsigned int core_pos)
{
	assert(core_pos < PLATFORM_CORE_COUNT);
	ncc_saved_scr_el3[core_pos] = read_scr_el3();
	ncc_saved_scr_el3_valid[core_pos] = true;
	write_scr_el3(ncc_saved_scr_el3[core_pos] | SCR_IRQ_BIT | SCR_FIQ_BIT);
	isb();
}

static void ncc_restore_scr_el3(unsigned int core_pos)
{
	assert(core_pos < PLATFORM_CORE_COUNT);

	if (!ncc_saved_scr_el3_valid[core_pos]) {
		return;
	}

	write_scr_el3(ncc_saved_scr_el3[core_pos]);
	isb();
	ncc_saved_scr_el3_valid[core_pos] = false;
}

/* --------------------------------------------------------------------------
 * plat_qti_pwr_* hooks – called by qti_pm.c PSCI ops
 * -------------------------------------------------------------------------- */

/*
 * plat_qti_pwr_domain_on
 *
 * Power on the CPU identified by @mpidr via the SCMI Power Domain Management
 * Protocol.  cpucp_cluster_core_power_on() sends a synchronous
 * SCMI POWER_STATE_SET(domain_id, POWER_STATE_ON) command to the CPUCP
 * firmware, where domain_id = cluster_id << 8 | core_id.
 *
 * Returns PSCI_E_SUCCESS on success, PSCI_E_INTERN_FAIL on SCMI error.
 */
int plat_qti_pwr_domain_on(u_register_t mpidr, int core_pos)
{
	uint32_t ret;

	(void)core_pos;

	VERBOSE("NCC: SCMI power-on mpidr=0x%lx\n", mpidr);

	ret = cpucp_cluster_core_power_on((uint64_t)mpidr);
	if (ret != 0U) {
		ERROR("NCC: SCMI power-on failed mpidr=0x%lx ret=%u\n",
		      mpidr, ret);
		return PSCI_E_INTERN_FAIL;
	}

	return PSCI_E_SUCCESS;
}

/*
 * plat_qti_pwr_domain_off
 *
 * Configure NCC for CPU_OFF and notify CPUCP via SCMI POWER_STATE_SET(OFF).
 * Hardware enters the selected state after WFI.
 *
 * Note: GIC CPU-interface disable and CPUPWRCTLR programming are handled
 * by qti_pm.c (qti_node_power_off) before this call.
 */
void plat_qti_pwr_domain_off(const uint8_t *pwr_states)
{
	u_register_t mpidr = read_mpidr_el1();
	int core_pos = plat_core_pos_by_mpidr(mpidr);
	unsigned int cluster_id = plat_qti_my_cluster_pos();
	uint32_t ret;

	assert(core_pos >= 0 && (unsigned int)core_pos < PLATFORM_CORE_COUNT);
	spin_lock(&ncc_pm_lock);
	ncc_core_timer_deadline[core_pos] = ncc_read_enabled_timer_deadline();
	if (!ncc_configure_lpm(pwr_states, (unsigned int)core_pos,
			       cluster_id, true)) {
		spin_unlock(&ncc_pm_lock);
		ERROR("NCC: unsupported CPU_OFF local state %u\n",
		      pwr_states[QTI_PWR_LVL0]);
		assert(false);
		return;
	}
	spin_unlock(&ncc_pm_lock);

	ncc_save_gic_active_priorities((unsigned int)core_pos);
	gicv3_rdistif_off(plat_my_core_pos());

	VERBOSE("NCC: SCMI power-off mpidr=0x%lx\n", mpidr);
	ret = cpucp_cluster_core_power_off((uint64_t)mpidr);
	if (ret != 0U) {
		ERROR("NCC: SCMI power-off failed mpidr=0x%lx ret=%u\n",
		      mpidr, ret);
		assert(false);
	}
}

/*
 * plat_qti_pwr_domain_on_finish
 *
 * Called on the waking core after CPU_ON. Clear stale LPM permissions and
 * update the cluster's powered-down-core count before restoring the GIC.
 *
 * Note: plat_qti_gic_cpuif_enable() is called by qti_pm.c after this
 * function returns.
 */
void plat_qti_pwr_domain_on_finish(int core_pos, const uint8_t *pwr_states)
{
	unsigned int cluster_id = plat_qti_my_cluster_pos();
	uint64_t addr_offset = (uint64_t)cluster_id * NCC_CLUSTER_STRIDE;
	uint8_t cpu_id = (uint8_t)(core_pos % PLAT_CORE_COUNT_PER_CLUSTER);
	(void)pwr_states;

	assert(core_pos >= 0 && (unsigned int)core_pos < PLATFORM_CORE_COUNT);
	spin_lock(&ncc_pm_lock);
	/* A CPU_ON wakes the cluster from any previously permitted deep mode. */
	if (ncc_cluster_cl5_active[cluster_id]) {
		ncc_cluster_cl5_exit(cluster_id);
	} else if (ncc_cluster_cl4_active[cluster_id]) {
		ncc_cluster_cl4_exit(cluster_id);
	} else {
		ncc_config_cluster_lpm(STATE_CL5, addr_offset, 0U);
	}
	ncc_config_core_lpm(cpu_id, STATE_C4, addr_offset, 0U);
	ncc_set_core_lpm_vote((unsigned int)core_pos, cluster_id, false);
	ncc_core_timer_deadline[core_pos] = NCC_TIMER_UNSET;
	spin_unlock(&ncc_pm_lock);

	/*
	 * Re-initialise the GIC redistributor for this core (GICv3).
	 * plat_qti_gic_cpuif_enable() is called by qti_pm.c after this
	 * function returns.
	 */
	plat_qti_gic_pcpu_init();
	ncc_restore_gic_active_priorities((unsigned int)core_pos);
}

/*
 * plat_qti_pwr_domain_suspend
 *
 * Prepare the calling CPU for its coordinated NCC suspend state. C3 remains
 * local retention; C4 and cluster CL4/CL5 use NCC permissions before WFI.
 *
 * Nord routes IRQ/FIQ to EL3 while the core waits, leaving its CPU interface
 * enabled. qti_pm.c programs CPUPWRCTLR only for local states classified as
 * OFF; these retention substates leave it untouched.
 */
void plat_qti_pwr_domain_suspend(const uint8_t *pwr_states)
{
	int core_pos = plat_core_pos_by_mpidr(read_mpidr_el1());
	unsigned int cluster_id = plat_qti_my_cluster_pos();
	plat_local_state_t cpu_state =
		(plat_local_state_t)pwr_states[QTI_PWR_LVL0];

	assert(core_pos >= 0 && (unsigned int)core_pos < PLATFORM_CORE_COUNT);
	VERBOSE("NCC: suspend cpu=%u cluster=%u cpu_state=%u\n",
		(unsigned int)core_pos, cluster_id, cpu_state);

	spin_lock(&ncc_pm_lock);
	ncc_core_timer_deadline[core_pos] = ncc_read_enabled_timer_deadline();
	if (!ncc_configure_lpm(pwr_states, (unsigned int)core_pos,
			       cluster_id, true)) {
		spin_unlock(&ncc_pm_lock);
		ERROR("NCC: unsupported suspend local state %u\n", cpu_state);
		assert(false);
		return;
	}
	if (pwr_states[QTI_PWR_LVL2] == QTI_NORD_LOCAL_STATE_SS1) {
		ncc_set_ss1_lpm(true);
	}
	spin_unlock(&ncc_pm_lock);

	ncc_save_gic_active_priorities((unsigned int)core_pos);
	ncc_route_wake_interrupts_to_el3((unsigned int)core_pos);
	/* Complete the GICR_WAKER ProcessorSleep/ChildrenAsleep handshake. */
	gicv3_rdistif_set_processor_sleep(plat_my_core_pos(), true);
}

/*
 * plat_qti_pwr_domain_suspend_finish
 *
 * Complete the GIC redistributor ProcessorSleep handshake and remove the NCC
 * permissions installed for this coordinated state before returning to the
 * non-secure caller.
 *
 * The redistributor remains powered, and the original SCR_EL3 routing is
 * restored here. The CPU interface remains enabled for retention; qti_pm.c
 * handles it for OFF.
 */
void plat_qti_pwr_domain_suspend_finish(const uint8_t *pwr_states)
{
	int core_pos = plat_core_pos_by_mpidr(read_mpidr_el1());
	unsigned int cluster_id = plat_qti_my_cluster_pos();
	plat_local_state_t cpu_state =
		(plat_local_state_t)pwr_states[QTI_PWR_LVL0];

	assert(core_pos >= 0 && (unsigned int)core_pos < PLATFORM_CORE_COUNT);
	gicv3_rdistif_set_processor_sleep(plat_my_core_pos(), false);

	spin_lock(&ncc_pm_lock);
	if (!ncc_configure_lpm(pwr_states, (unsigned int)core_pos,
			       cluster_id, false)) {
		ERROR("NCC: unsupported suspend-finish local state %u\n",
		      cpu_state);
	}
	if (pwr_states[QTI_PWR_LVL2] == QTI_NORD_LOCAL_STATE_SS1) {
		ncc_set_ss1_lpm(false);
	}
	ncc_core_timer_deadline[core_pos] = NCC_TIMER_UNSET;
	spin_unlock(&ncc_pm_lock);

	ncc_restore_gic_active_priorities((unsigned int)core_pos);
	ncc_restore_scr_el3((unsigned int)core_pos);
}

/* --------------------------------------------------------------------------
 * Idle state table – consumed by qti_pm.c qti_validate_power_state()
 *
 * CPU-only C3/C4 use the QTI cpu_standby callback, which brackets WFI with
 * the NCC suspend hooks. CL4/CL5 and SS1 use the coordinated PSCI suspend
 * path. Both paths configure NCC permissions before WFI.
 *
 * HLOS StateID field widths:
 *   bits [3:0]  = level-0 (core) state
 *   bits [7:4]  = level-1 (cluster) state
 *   bits [15:8] = level-2 (system) state
 * -------------------------------------------------------------------------- */

static unsigned int ncc_idle_states[] = {
	/* C3 – core clock-gated, context retained */
	NCC_PSTATE(NCC_STATEID_C3),
	/* C4 – context-retaining core LPM */
	NCC_PSTATE(NCC_STATEID_C4),
	/* CL4 – context-retaining cluster LPM (core C4 + cluster CL4) */
	NCC_PSTATE(NCC_STATEID_CL4),
	/* CL5 – context-retaining cluster LPM (core C4 + cluster CL5) */
	NCC_PSTATE(NCC_STATEID_CL5),
	/* SS1; SS2/SS3 are not yet advertised. */
	NCC_PSTATE(NCC_STATEID_SS1),
	/* System C3 remains conservatively clamped to RUN. */
	NCC_PSTATE(NCC_STATEID_SYS_C3),
	/*
	 * CL3 setup/teardown notifications use the existing CPUCP SCMI
	 * power-state path while configuring CL4/CL5. Do not advertise SS2/SS3:
	 * they need the Nord RSC/PDC sequence integration.
	 */
	0U /* terminator */
};

const unsigned int *plat_qti_pm_idle_states(void)
{
	return ncc_idle_states;
}

/*
 * plat_get_target_pwr_state
 *
 * PSCI platform hook called by psci_do_state_coordination() to determine
 * the target power state for a power domain at level @lvl.
 *
 * Returns the minimum (shallowest) power state across all @ncpu entries in
 * @states.  This ensures the cluster/system only enters a deeper state when
 * every CPU in the domain has voted for it.
 */
plat_local_state_t plat_get_target_pwr_state(unsigned int lvl,
					     const plat_local_state_t *states,
					     unsigned int ncpu)
{
	plat_local_state_t target = PLAT_MAX_OFF_STATE;
	unsigned int i;

	(void)lvl;

	for (i = 0U; i < ncpu; i++) {
		if (states[i] < target)
			target = states[i];
	}

	return target;
}

/* --------------------------------------------------------------------------
 * PSCI initialisation
 * -------------------------------------------------------------------------- */

/*
 * plat_qti_pwr_psci_init
 *
 * Called from qti_pm.c plat_setup_psci_ops().  Initialises:
 *  - The NCC spin lock (zero-initialised by static storage; no explicit init).
 *  - The CPUCP HostLib, which sets up the SCMI transport channel to the
 *    CPUCP firmware (equivalent to scmi_power_init() in the reference).
 *  - Per-cluster LPM vote counts, preloaded for CPUs initially offline.
 *
 * LPM vote pre-loading:
 *   Each cluster starts with votes for all cores; initially offline cores
 *   remain pre-counted. Core 0 is already running during PSCI setup, so its
 *   cluster count is decremented.
 *
 * @warm_entrypoint  BL31 warm-boot entry point address (unused here; the
 *                   CPUCP learns the entry point via the SCMI channel).
 *
 * Returns PSCI_E_SUCCESS on success.
 */
int plat_qti_pwr_psci_init(uintptr_t warm_entrypoint)
{
	uint32_t i;
	int ret;

	(void)warm_entrypoint;

	/*
	 * ncc_pm_lock is a static spinlock_t; C zero-initialisation sets
	 * lock = 0 (unlocked).  No explicit spin_lock_init() call is needed.
	 */

	/*
	 * Initialise the CPUCP channel used by the CPU_ON path.
	 */
	cpuss_pwron_lib_init();

	/* Enable the Nord cluster sequencer path and NCC secure timer frames. */
	ncc_cluster_lpm_init();
	if (!ncc_rsc_init()) {
		/* Preserve the following system-C3 entry in the terminated table. */
		ncc_idle_states[NCC_IDLE_SS1_INDEX] =
			ncc_idle_states[NCC_IDLE_SYS_C3_INDEX];
		ncc_idle_states[NCC_IDLE_SYS_C3_INDEX] = 0U;
	}
	ncc_set_ss1_lpm(false);
	ret = qti_qtimer_ncc_cl_sleep_timer_init();
	if (ret == 0) {
		ncc_cluster_timer_ready = true;
	} else {
		/* CL5 cannot be advertised if its always-on wake timer is unavailable. */
		WARN("NCC: cluster QTimer unavailable (%d); disabling CL5\n", ret);
		ncc_idle_states[NCC_IDLE_CL5_INDEX] = 0U;
	}

	/* Cores that start OFF are pre-counted for cluster-collapse gating. */
	for (i = 0U; i < PLATFORM_CORE_COUNT; i++) {
		ncc_core_lpm_vote[i] = true;
		ncc_core_timer_deadline[i] = NCC_TIMER_UNSET;
	}

	for (i = 0U; i < PLAT_CLUSTER_COUNT; i++) {
		ncc_lpm_vote_count[i] = PLAT_CORE_COUNT_PER_CLUSTER;
		ncc_cluster_cl3_notified[i] = false;
		ncc_cluster_cl4_active[i] = false;
		ncc_cluster_cl5_active[i] = false;
		ncc_cluster_timer_active[i] = false;
	}

	/* Core 0 is running the platform setup path. */
	ncc_core_lpm_vote[0] = false;
	--ncc_lpm_vote_count[0];

	INFO("NCC: PSCI init complete – NCC LPM ready\n");

	return PSCI_E_SUCCESS;
}
