/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * RIMPS cold-boot initialization for Shikra: loads the CPUCP firmware,
 * derives each clock domain's OSM LUT/ACD/BCL configuration from VPP,
 * configures automatic APM, and enables L3, Silver and Gold.
 *
 * AVG is disabled. Configuration fields that reset to zero, including
 * MEMACC and L3 voting, retain their reset values.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <common/debug.h>
#include <drivers/delay_timer.h>
#include <lib/mmio.h>
#include <lib/utils_def.h>

#include <drivers/qti/rimps/rimps.h>
#include <drivers/qti/vpp/vpp.h>

#include "rimps_hwio.h"

#define RIMPS_CORE_VERIFY(x)					\
	do {								\
		if ((x) == 0) {						\
			ERROR("rimps: invariant failed: %s\n", #x); \
			panic();					\
		}							\
	} while (0)

#define RIMPS_MAX_VC			0x3fU
#define RIMPS_MAX_VOLTAGE			0xffffU
#define RIMPS_LUT_MAX_ROWS			12U

#define RIMPS_ACD_MAX_DVM_VALS			7U
#define RIMPS_ACD_MAX_AVG_VALS			7U
#define RIMPS_ACD_MAX_ACDSSCR_VALS		7U
#define RIMPS_BCL_ALARM_MAX_LVLS		4U

#define RIMPS_RAIL_APC0			0U
#define RIMPS_MAX_RAIL			1U
#define RIMPS_SILVER_AVS_DELAY_PERF_DOWN	59U

enum rimps_domain_id {
	RIMPS_DOMAIN_L3 = 0,
	RIMPS_DOMAIN_SILVER,
	RIMPS_DOMAIN_GOLD,
	RIMPS_DOMAIN_COUNT
};

/*
 * EPSS shared-data region consumed by the CPUCP firmware; verbatim layout of
 * the vendor epssSharedDataType (RESERVEDn kept as real members, not
 * compiler padding, so the layout matches regardless of toolchain). Fields
 * never written by either the vendor's live code paths or this port
 * (PARK_OLV, VC_880MV, GPLUS_VMAX_*) are kept for layout only.
 */
struct rimps_shared_data {
	uint32_t version_id;
	uint8_t apm_crossover_corner[RIMPS_DOMAIN_COUNT];
	uint8_t reserved1;
	uint8_t acd_dvm_vc[RIMPS_DOMAIN_COUNT][RIMPS_ACD_MAX_DVM_VALS];
	uint32_t acd_dvm_val[RIMPS_DOMAIN_COUNT][RIMPS_ACD_MAX_DVM_VALS];
	uint8_t acd_avg_vc[RIMPS_DOMAIN_COUNT][RIMPS_ACD_MAX_AVG_VALS];
	uint32_t acd_avg_cfg[RIMPS_DOMAIN_COUNT][RIMPS_ACD_MAX_AVG_VALS];
	uint8_t acd_acdsscr_vc[RIMPS_DOMAIN_COUNT][RIMPS_ACD_MAX_ACDSSCR_VALS];
	uint32_t acd_acdsscr_val[RIMPS_DOMAIN_COUNT][RIMPS_ACD_MAX_ACDSSCR_VALS];
	uint8_t bcl_lval[RIMPS_DOMAIN_COUNT][RIMPS_BCL_ALARM_MAX_LVLS];
	uint8_t park_pll_lval[RIMPS_DOMAIN_COUNT];
	uint8_t park_vc[RIMPS_DOMAIN_COUNT];
	uint16_t park_olv[RIMPS_DOMAIN_COUNT];
	uint8_t vc_880mv[RIMPS_DOMAIN_COUNT];
	uint32_t reserved2;
	uint8_t mem_acc_nom_vc[RIMPS_DOMAIN_COUNT];
	uint8_t mem_acc_tur_vc[RIMPS_DOMAIN_COUNT];
	uint32_t reserved3;
	uint8_t mx_nom_data;
	uint8_t mx_tur_data;
	uint32_t dcvs_down_saw_avs_dly[RIMPS_MAX_RAIL];
	uint16_t gplus_vmax_75c;
	uint16_t gplus_vmax_80c;
	uint16_t gplus_vmax_85c;
	uint16_t gplus_vmax_90c;
	uint16_t gplus_vmax_95c;
	uint16_t gplus_vmax_100c;
	uint32_t ns_logbuf_access_en;
	uint32_t speed_bin;
	uint32_t sku_id;
	uint32_t iddq;
	uint32_t qultivate_fuse;
	uint32_t reserved4;
	uint32_t mpmm_gear; /* Retain the firmware image's default gear. */
};

static volatile struct rimps_shared_data *const shared_data =
	(volatile struct rimps_shared_data *)RIMPS_EPSS_SHARED_DATA_BASE;

struct rimps_domain {
	const char *clk_name;
	uint8_t domain_id;
	uint8_t clkdom_num_cpus;
	uintptr_t osm_top_base;
	uintptr_t acd_base;
	uintptr_t clk_ctl_base;

	/* Runtime state, populated by rimps_parse_vpp(). */
	const vpp_t *vpp;
	uint16_t vmin_0c_violation;
	uint8_t first_nom_vc;
	uint8_t first_turbo_vc;
	uint32_t dvm_vals[RIMPS_ACD_MAX_DVM_VALS];
	uint8_t dvm_last_vcs[RIMPS_ACD_MAX_DVM_VALS];
	uint32_t acdsscr_vals[RIMPS_ACD_MAX_ACDSSCR_VALS];
	uint8_t acdsscr_last_vcs[RIMPS_ACD_MAX_ACDSSCR_VALS];
	uint8_t bcl_alarm_lvals[RIMPS_BCL_ALARM_MAX_LVLS];
};

/*
 * L3 must be configured before Silver/Gold: L3 and Silver share a rail, and
 * enabling Silver first snaps the rail down to Silver's VC0.
 *
 * All three domains are enabled with an initial performance request.
 */
static struct rimps_domain rimps_dcvs_domains[RIMPS_DOMAIN_COUNT] = {
	[RIMPS_DOMAIN_L3] = {
		.clk_name = "L3",
		.domain_id = RIMPS_DOMAIN_L3,
		.clkdom_num_cpus = 1U,
		.osm_top_base = L3_OSM_TOP_BASE,
		.acd_base = L3_ACD_BASE,
		.clk_ctl_base = L3_APSS_KRYO_CLK_CTL_BASE,
	},
	[RIMPS_DOMAIN_SILVER] = {
		.clk_name = "Silver",
		.domain_id = RIMPS_DOMAIN_SILVER,
		.clkdom_num_cpus = 3U,
		.osm_top_base = SILVER_OSM_TOP_BASE,
		.acd_base = SILVER_ACD_BASE,
		.clk_ctl_base = SILVER_APSS_KRYO_CLK_CTL_BASE,
	},
	[RIMPS_DOMAIN_GOLD] = {
		.clk_name = "Gold",
		.domain_id = RIMPS_DOMAIN_GOLD,
		.clkdom_num_cpus = 1U,
		.osm_top_base = GOLD_OSM_TOP_BASE,
		.acd_base = GOLD_ACD_BASE,
		.clk_ctl_base = GOLD_APSS_KRYO_CLK_CTL_BASE,
	},
};

/*
 * rimps_acd_latch - mirror of the vendor Clock_ACDTransfer(): ACD
 * registers at byte-offset/4 < 32 have a shadow copy that must be latched
 * into the live ACD block via a SELECT + UPDATE_EN handshake, polled on
 * ACD_WRITE_STATUS.ACK; registers at idx >= 32 have no such latch and the
 * call is a no-op.
 */
static void rimps_acd_latch(uintptr_t acd_base, uint32_t offset)
{
	uint32_t idx = offset / 4U;
	uint32_t mask;

	if (idx >= 32U) {
		return;
	}

	mask = 1U << idx;
	/* Clear the previous transfer before selecting and latching this one. */
	mmio_write_32(ACD_WRITE_CTL(acd_base), 0U);
	mmio_clrsetbits_32(ACD_WRITE_CTL(acd_base), ACD_WRITE_CTL_SELECT_BMSK,
			   idx << ACD_WRITE_CTL_SELECT_SHFT);
	mmio_setbits_32(ACD_WRITE_CTL(acd_base), ACD_WRITE_CTL_UPDATE_EN_BMSK);
	while ((mmio_read_32(ACD_WRITE_STATUS(acd_base)) & mask) == 0U) {
	}
}

/* io(0) extracts just the byte-offset literal out of a (base)-only register macro. */
#define ACD_FIELD(acd_base, io, field, val)				\
	do {									\
		mmio_clrsetbits_32(io(acd_base), io##_##field##_BMSK,		\
				    (uint32_t)(val) << io##_##field##_SHFT);	\
		rimps_acd_latch((acd_base), io(0));			\
	} while (0)

#define RIMPS_ACD_RAW(acd_base, io, val)					\
	do {									\
		mmio_write_32(io(acd_base), (uint32_t)(val));			\
		rimps_acd_latch((acd_base), io(0));			\
	} while (0)

static void rimps_config_common(const struct rimps_domain *dom)
{
	const vpp_device_t *vpp_config = vpp_get_device_info();
	uintptr_t top = dom->osm_top_base;
	uintptr_t acd = dom->acd_base;
	/* L3 has one ACD counter, but no CPU boost or MAX_CORE_CNT vote. */
	bool boost_enable = dom->domain_id != RIMPS_DOMAIN_L3;
	uint32_t i;

	if (boost_enable) {
		mmio_clrsetbits_32(MAX_CORE_CNT(top), MAX_CORE_CNT_VALUE_BMSK,
				    (uint32_t)dom->clkdom_num_cpus << MAX_CORE_CNT_VALUE_SHFT);
	}
	mmio_clrsetbits_32(LLM_DCVS_VOL_VOTE(top), LLM_DCVS_VOL_VOTE_VMIN_BMSK,
			    (uint32_t)dom->vmin_0c_violation << LLM_DCVS_VOL_VOTE_VMIN_SHFT);
	if (boost_enable) {
		mmio_clrsetbits_32(CC_DCVS(top), CC_DCVS_EN_BMSK,
				    1U << CC_DCVS_EN_SHFT);
	}
	mmio_clrsetbits_32(CORE_DCVS_CTRL(top), CORE_DCVS_CTRL_L3_VOTING_PWR_STATE_BMSK,
			    1U << CORE_DCVS_CTRL_L3_VOTING_PWR_STATE_SHFT);
	mmio_clrsetbits_32(CORE_DCVS_CTRL(top), CORE_DCVS_CTRL_CYCLE_CNTR_EN_BMSK,
			    1U << CORE_DCVS_CTRL_CYCLE_CNTR_EN_SHFT);
	mmio_clrsetbits_32(PLL_FSM_CTRL(top), PLL_FSM_CTRL_LVAL_CHNG_WAIT_BMSK,
			    5U << PLL_FSM_CTRL_LVAL_CHNG_WAIT_SHFT);
	mmio_clrsetbits_32(PLL_FSM_CTRL(top), PLL_FSM_CTRL_THROTTLE_GAIN_BMSK,
			    0x10U << PLL_FSM_CTRL_THROTTLE_GAIN_SHFT);
	if (boost_enable) {
		mmio_clrsetbits_32(PLL_FSM_CTRL(top), PLL_FSM_CTRL_BOOST_FSM_EN_BMSK,
				    1U << PLL_FSM_CTRL_BOOST_FSM_EN_SHFT);
	}
	mmio_clrsetbits_32(PLL_FSM_CTRL(top), PLL_FSM_CTRL_PLL_LOCK_SEL_BMSK,
			    1U << PLL_FSM_CTRL_PLL_LOCK_SEL_SHFT);
	mmio_clrsetbits_32(LLM_DCVS_VC_VOTE(top), LLM_DCVS_VC_VOTE_THROTTLE_EN_BMSK,
			    1U << LLM_DCVS_VC_VOTE_THROTTLE_EN_SHFT);
	mmio_clrsetbits_32(PLL_MIN_FREQ(top), PLL_MIN_FREQ_LVAL_BMSK,
			    0x20U << PLL_MIN_FREQ_LVAL_SHFT);

	if (vpp_config->prop.acd_enable != 0U) {
		for (i = 0U; i < dom->clkdom_num_cpus; i++) {
			uintptr_t ov = CORE_CYCLE_CNTR_ACD_SW_OVERRIDE(top, i);

			mmio_clrsetbits_32(ov, CYCLE_CNTR_ACD_SW_OVERRIDE_SW_ACD_CLK_GATING_OVERRIDE_SEL_BMSK,
					    1U << CYCLE_CNTR_ACD_SW_OVERRIDE_SW_ACD_CLK_GATING_OVERRIDE_SEL_SHFT);
			mmio_clrsetbits_32(ov, CYCLE_CNTR_ACD_SW_OVERRIDE_SW_ACD_CLK_DIV2_OVERRIDE_SEL_BMSK,
					    1U << CYCLE_CNTR_ACD_SW_OVERRIDE_SW_ACD_CLK_DIV2_OVERRIDE_SEL_SHFT);
		}

		ACD_FIELD(acd, ACDCR, AUTOCALDLY, 0x2U);
		ACD_FIELD(acd, ACDCR, HWAUTOCALEN, 0x1U);
		ACD_FIELD(acd, ACDCR, AUTOCALMGN, 0x4U);
		ACD_FIELD(acd, ACDCR, DVMEN, 0x1U);
		ACD_FIELD(acd, ACDCR, ACUCNTRST, 0x1U);
		ACD_FIELD(acd, ACDCR, ACUTMRCNT, 0xffU);
		ACD_FIELD(acd, ACDCR, ACUMODE, 0x3U);
		ACD_FIELD(acd, ACDCR, ACDEN, 0x1U);
		ACD_FIELD(acd, ACDTD, XTRTDECFG, 0xb6U);
		ACD_FIELD(acd, ACDTD, XTRTDEEN, 0x1U);
		ACD_FIELD(acd, ACDTD, MODE, 0x1U);
		ACD_FIELD(acd, ACDSSCR, ACUTMRTRIPCNT, 0x9U);
		ACD_FIELD(acd, ACDSSCR, LARGE_MGN_INITIAL, 0x6U);
		ACD_FIELD(acd, ACDSSCR, MODE, 0x1U);
		ACD_FIELD(acd, ACD_EXTINT_CFG, DIV2_BADCAL_VOLT_NONDCVS, 0x1U);
		ACD_FIELD(acd, ACD_EXTINT_CFG, DIV2_BADCAL_VOLT_DCVS, 0x1U);
		ACD_FIELD(acd, ACD_EXTINT_CFG, DCVS_EVENT_EN, 0x1U);
		ACD_FIELD(acd, ACD_DCVS_SW, CPR_CLAIB_TIMER, 0xffffU);
		ACD_FIELD(acd, ACD_DCVS_SW, CPR_CLAIB_FEATURE_ENABLE, 0x1U);
		ACD_FIELD(acd, ACD_GFMUX_CFG, SELECT, 0x1U);
		ACD_FIELD(acd, ACD_AUTOXFER_CTL, AUTO_CONFIGURE, 0x1U);

		if (dom->domain_id == RIMPS_DOMAIN_L3) {
			ACD_FIELD(acd, ACD_AUTOXFER_CTL, AUTO_XFER_SPM_CNT, 0x15U);
		} else {
			ACD_FIELD(acd, ACD_AUTOXFER_CTL, AUTO_XFER_SPM_CNT, 0xaU);
		}

		ACD_FIELD(acd, ACDCONFIG, ACD_ACTIVE_FEATURE_ENABLE, 0x1U);
		ACD_FIELD(acd, ACDCONFIG, ACD_ACTIVE_DISABLE, 0x1U);
		ACD_FIELD(acd, ACDCONFIG, TICK_COUNTER_ENABLE, 0x1U);

		/* Pulse the DCVS handshake; the clear below completes the transition. */
		ACD_FIELD(acd, ACD_DCVS_SW, SW_DCVS_IN_PROGRESS, 1U);
		ACD_FIELD(acd, ACD_DCVS_SW, SW_DCVS_IN_PROGRESS, 0U);

		/* Wait >= 210 CPU clocks (10us @ 19.2MHz). */
		udelay(15U);

		RIMPS_ACD_RAW(acd, ACD_EXTINT_CFG, 0x24f9ae6U);
		mmio_write_32(ACD_AUTOXFER_CFG(acd), 0x940eU);
		mmio_clrsetbits_32(ACD_THRTL_CTL(dom->clk_ctl_base),
				    ACD_THRTL_CTL_LLM_ACD_THROTTLE_EN_BMSK,
				    1U << ACD_THRTL_CTL_LLM_ACD_THROTTLE_EN_SHFT);
	}

	mmio_clrsetbits_32(RIMPS_INTR_EN(top), RIMPS_INTR_EN_RV_TO_APSS_IRQ_EN_BMSK,
			    1U << RIMPS_INTR_EN_RV_TO_APSS_IRQ_EN_SHFT);
	mmio_clrsetbits_32(RIMPS_INTR_EN(top), RIMPS_INTR_EN_GT_IRQ_EN_BMSK,
			    1U << RIMPS_INTR_EN_GT_IRQ_EN_SHFT);

	mmio_clrsetbits_32(FVA_INT_EN(top), FVA_INT_EN_INT_EN_BMSK,
			    1U << FVA_INT_EN_INT_EN_SHFT);

	mmio_write_32(RIMPSFAST_CPU_LPM_IRQ_EN, 0x47U);
	mmio_write_32(RIMPSFAST_CL_LPM_IRQ_EN, 0x1U);
}

/* Shikra uses automatic APM for both CPU rails. */
static void rimps_init_apm(void)
{
	uint32_t i;

	mmio_clrsetbits_32(APSS_APM_CTL_OVERRIDE,
			    APSS_APM_CTL_OVERRIDE_APM_CTL_SER_FREEZE_DIS_BMSK,
			    0x3U << APSS_APM_CTL_OVERRIDE_APM_CTL_SER_FREEZE_DIS_SHFT);

	mmio_clrsetbits_32(APSS_APM_DLY_CNTR_0, APSS_APM_DLY_CNTR_POST_HALT_DLY_BMSK,
			    0xbU << APSS_APM_DLY_CNTR_POST_HALT_DLY_SHFT);
	mmio_clrsetbits_32(APSS_APM_DLY_CNTR_0, APSS_APM_DLY_CNTR_HALT_CLK_DLY_BMSK,
			    0xcU << APSS_APM_DLY_CNTR_HALT_CLK_DLY_SHFT);
	mmio_clrsetbits_32(APSS_APM_DLY_CNTR_0, APSS_APM_DLY_CNTR_RESUME_CLK_DLY_BMSK,
			    0xdU << APSS_APM_DLY_CNTR_RESUME_CLK_DLY_SHFT);
	mmio_clrsetbits_32(APSS_APM_DLY_CNTR_0, APSS_APM_DLY_CNTR_SEL_SWITCH_DLY_BMSK,
			    0xeU << APSS_APM_DLY_CNTR_SEL_SWITCH_DLY_SHFT);

	mmio_clrsetbits_32(APSS_APM_DLY_CNTR_1, APSS_APM_DLY_CNTR_POST_HALT_DLY_BMSK,
			    0xbU << APSS_APM_DLY_CNTR_POST_HALT_DLY_SHFT);
	mmio_clrsetbits_32(APSS_APM_DLY_CNTR_1, APSS_APM_DLY_CNTR_HALT_CLK_DLY_BMSK,
			    0xcU << APSS_APM_DLY_CNTR_HALT_CLK_DLY_SHFT);
	mmio_clrsetbits_32(APSS_APM_DLY_CNTR_1, APSS_APM_DLY_CNTR_RESUME_CLK_DLY_BMSK,
			    0xdU << APSS_APM_DLY_CNTR_RESUME_CLK_DLY_SHFT);
	mmio_clrsetbits_32(APSS_APM_DLY_CNTR_1, APSS_APM_DLY_CNTR_SEL_SWITCH_DLY_BMSK,
			    0xeU << APSS_APM_DLY_CNTR_SEL_SWITCH_DLY_SHFT);

	mmio_clrsetbits_32(APSS_MAS_DLY0_0, APSS_MAS_DLY0_0_RET_BMSK,
			    0xfU << APSS_MAS_DLY0_0_RET_SHFT);
	mmio_clrsetbits_32(APSS_MAS_DLY0_0, APSS_MAS_DLY0_0_SEL_BMSK,
			    0xfU << APSS_MAS_DLY0_0_SEL_SHFT);
	mmio_clrsetbits_32(APSS_MAS_DLY0_0, APSS_MAS_DLY0_0_CLAMP_BMSK,
			    0xfU << APSS_MAS_DLY0_0_CLAMP_SHFT);

	mmio_clrsetbits_32(APSS_MAS_DLY1_0, APSS_MAS_DLY1_0_ENF1_BMSK,
			    0xfU << APSS_MAS_DLY1_0_ENF1_SHFT);
	mmio_clrsetbits_32(APSS_MAS_DLY1_0, APSS_MAS_DLY1_0_ENF0_BMSK,
			    0xfU << APSS_MAS_DLY1_0_ENF0_SHFT);
	mmio_clrsetbits_32(APSS_MAS_DLY1_0, APSS_MAS_DLY1_0_ENR_BMSK,
			    0xfU << APSS_MAS_DLY1_0_ENR_SHFT);

	mmio_clrsetbits_32(APSS_APM_CTL_0, APSS_APM_CTL_0_APM_CTL_APC0_AUTO_MODE_EN_BMSK,
			    1U << APSS_APM_CTL_0_APM_CTL_APC0_AUTO_MODE_EN_SHFT);
	mmio_clrsetbits_32(APSS_APM_CTL_0, APSS_APM_CTL_0_APM_CTL_MODE_SW_HW_SEL_BMSK,
			    1U << APSS_APM_CTL_0_APM_CTL_MODE_SW_HW_SEL_SHFT);

	mmio_clrsetbits_32(APSS_APM_CTL_1, APSS_APM_CTL_1_APM_CTL_APC1_AUTO_MODE_EN_BMSK,
			    1U << APSS_APM_CTL_1_APM_CTL_APC1_AUTO_MODE_EN_SHFT);
	mmio_clrsetbits_32(APSS_APM_CTL_1, APSS_APM_CTL_1_APM_CTL_MODE_SW_HW_SEL_BMSK,
			    1U << APSS_APM_CTL_1_APM_CTL_MODE_SW_HW_SEL_SHFT);

	for (i = 0U; i < 10U; i++) {
		mmio_write_32(APSS_MAS_OVERRIDE(i), 0x1000000U);
	}
}

static void rimps_config_lut_row(const struct rimps_domain *dom, uint32_t row,
				      const vpp_osm_t *osm, const vpp_cprh_t *cprh)
{
	mmio_clrsetbits_32(DCVS_LUT_FREQUENCY(dom->osm_top_base, row),
			    DCVS_LUT_FREQUENCY_CLKSRC_BMSK,
			    (uint32_t)osm->clk_src << DCVS_LUT_FREQUENCY_CLKSRC_SHFT);
	mmio_clrsetbits_32(DCVS_LUT_FREQUENCY(dom->osm_top_base, row),
			    DCVS_LUT_FREQUENCY_CC_BMSK,
			    (uint32_t)osm->max_core_count << DCVS_LUT_FREQUENCY_CC_SHFT);
	mmio_clrsetbits_32(DCVS_LUT_FREQUENCY(dom->osm_top_base, row),
			    DCVS_LUT_FREQUENCY_LVAL_BMSK,
			    (uint32_t)osm->lval << DCVS_LUT_FREQUENCY_LVAL_SHFT);

	mmio_clrsetbits_32(DCVS_LUT_VOLTAGE(dom->osm_top_base, row),
			    DCVS_LUT_VOLTAGE_VC_BMSK,
			    (uint32_t)osm->vc << DCVS_LUT_VOLTAGE_VC_SHFT);
	mmio_clrsetbits_32(DCVS_LUT_VOLTAGE(dom->osm_top_base, row),
			    DCVS_LUT_VOLTAGE_OLV_BMSK,
			    (uint32_t)cprh->ceil_mV << DCVS_LUT_VOLTAGE_OLV_SHFT);
}

static void rimps_config_lut(const struct rimps_domain *dom)
{
	uint32_t osm_row;

	for (osm_row = 0U; osm_row < RIMPS_LUT_MAX_ROWS; osm_row++) {
		uint32_t vpp_row = MIN(dom->vpp->cnt - 1U, osm_row);

		rimps_config_lut_row(dom, osm_row, &dom->vpp->osm[vpp_row],
					  &dom->vpp->cprh[vpp_row]);
	}
}

/* Derive the per-domain OSM/ACD/BCL state from the VPP voltage plan. */
static void rimps_parse_vpp(struct rimps_domain *dom)
{
	const vpp_osm_t *osm;
	const vpp_osm_t *osm_prev;
	const vpp_cprh_t *cprh;
	uint32_t row;
	uint32_t dvm_idx, acdsscr_idx, bcl_idx;
	uint32_t bcl_min_lval;

	dom->vpp = vpp_get_plan("APC", dom->clk_name);
	RIMPS_CORE_VERIFY(dom->vpp != NULL);

	dom->vmin_0c_violation = RIMPS_MAX_VOLTAGE;
	dom->first_nom_vc = (uint8_t)RIMPS_MAX_VC;
	dom->first_turbo_vc = (uint8_t)RIMPS_MAX_VC;

	dvm_idx = 0U;
	acdsscr_idx = 0U;
	bcl_idx = 0U;
	bcl_min_lval = 0U;
	osm_prev = NULL;

	for (row = 0U; row < dom->vpp->cnt; row++) {
		osm = &dom->vpp->osm[row];
		cprh = &dom->vpp->cprh[row];

		/*
		 * Shikra's Huyara PLL needs >= 724mV at NOM or above when cold;
		 * capture the L-val of the first row that crosses into NOM so
		 * the BCL alarm levels below can be floor-clamped to it.
		 */
		if (dom->vmin_0c_violation == RIMPS_MAX_VOLTAGE &&
		    osm->vlvl >= VPP_VLVL_NOM) {
			dom->vmin_0c_violation =
				(cprh->ceil_mV > 724U) ? cprh->ceil_mV : 724U;
			bcl_min_lval = osm->lval;
		}

		/* NOM is the first fused corner above the SVS_L1 MEMACC threshold. */
		if (dom->first_nom_vc == (uint8_t)RIMPS_MAX_VC &&
		    osm->vlvl >= VPP_VLVL_NOM) {
			dom->first_nom_vc = osm->vc;
		}

		if (dom->first_turbo_vc == (uint8_t)RIMPS_MAX_VC &&
		    osm->vlvl >= VPP_VLVL_TUR) {
			dom->first_turbo_vc = osm->vc;
		}

		if ((osm_prev != NULL) && (osm->acd_acdcr != osm_prev->acd_acdcr)) {
			dom->dvm_last_vcs[dvm_idx] = osm_prev->vc;
			dvm_idx++;
		}
		dom->dvm_vals[dvm_idx] = osm->acd_acdcr;

		if ((osm_prev != NULL) && (osm->acd_acdsscr != osm_prev->acd_acdsscr)) {
			dom->acdsscr_last_vcs[acdsscr_idx] = osm_prev->vc;
			acdsscr_idx++;
		}
		dom->acdsscr_vals[acdsscr_idx] = osm->acd_acdsscr;

		osm_prev = osm;
	}

	osm = &dom->vpp->osm[dom->vpp->cnt - 1U];

	for (; dvm_idx < RIMPS_ACD_MAX_DVM_VALS; dvm_idx++) {
		dom->dvm_vals[dvm_idx] = osm->acd_acdcr;
		dom->dvm_last_vcs[dvm_idx] = osm->vc;
	}

	for (; acdsscr_idx < RIMPS_ACD_MAX_ACDSSCR_VALS; acdsscr_idx++) {
		dom->acdsscr_vals[acdsscr_idx] = osm->acd_acdsscr;
		dom->acdsscr_last_vcs[acdsscr_idx] = osm->vc;
	}

	/*
	 * BCL alarm levels: 0 = 100%, 1 = 80%, 2 = 60%, 3 = 40% of the top
	 * L-val, floor-clamped to bcl_min_lval (the L-val at the first
	 * NOM-or-above row) per 0C guidance.
	 */
	for (; bcl_idx < RIMPS_BCL_ALARM_MAX_LVLS; bcl_idx++) {
		uint32_t lval = osm->lval - ((osm->lval * 20U * bcl_idx) / 100U);

		if (bcl_min_lval != 0U && lval < bcl_min_lval) {
			lval = bcl_min_lval;
		}
		dom->bcl_alarm_lvals[bcl_idx] = (uint8_t)lval;
	}
}

static void rimps_update_shared_data(const struct rimps_domain *dom)
{
	const vpp_device_t *vpp_config = vpp_get_device_info();
	uint32_t idx;
	uint8_t d = dom->domain_id;

	/* Automatic APM does not use a software crossover corner. */
	shared_data->apm_crossover_corner[d] = 0xffU;
	/* These fields are nonzero in the loaded firmware image. */
	if (d == RIMPS_DOMAIN_L3) {
		shared_data->mx_tur_data = 0U;
		shared_data->mx_nom_data = 0U;
	}

	shared_data->mem_acc_nom_vc[d] = dom->first_nom_vc;
	shared_data->mem_acc_tur_vc[d] = dom->first_turbo_vc;

	for (idx = 0U; idx < RIMPS_ACD_MAX_DVM_VALS; idx++) {
		shared_data->acd_dvm_vc[d][idx] = dom->dvm_last_vcs[idx];
	}
	for (idx = 0U; idx < RIMPS_ACD_MAX_ACDSSCR_VALS; idx++) {
		shared_data->acd_acdsscr_vc[d][idx] = dom->acdsscr_last_vcs[idx];
	}
	for (idx = 0U; idx < RIMPS_ACD_MAX_DVM_VALS; idx++) {
		shared_data->acd_dvm_val[d][idx] = dom->dvm_vals[idx];
	}
	/* CPUCP consumes this table; override the image's nonzero AVG defaults. */
	for (idx = 0U; idx < RIMPS_ACD_MAX_AVG_VALS; idx++) {
		shared_data->acd_avg_cfg[d][idx] = 0U;
	}
	for (idx = 0U; idx < RIMPS_ACD_MAX_ACDSSCR_VALS; idx++) {
		shared_data->acd_acdsscr_val[d][idx] = dom->acdsscr_vals[idx];
	}
	for (idx = 0U; idx < RIMPS_BCL_ALARM_MAX_LVLS; idx++) {
		shared_data->bcl_lval[d][idx] = dom->bcl_alarm_lvals[idx];
	}

	shared_data->park_pll_lval[d] = (uint8_t)dom->vpp->osm[0].lval;
	shared_data->park_vc[d] = dom->vpp->osm[0].vc;

	shared_data->dcvs_down_saw_avs_dly[RIMPS_RAIL_APC0] =
		RIMPS_SILVER_AVS_DELAY_PERF_DOWN;

	/* The image enables non-secure log access; deny it in TF-A. */
	shared_data->ns_logbuf_access_en = 0U;

	shared_data->speed_bin = vpp_config->speed_bin;
}

/*
 * rimps_get_max_vc - highest LUT row index before DCVS_LUT_r_FREQUENCY's
 * L-val stops changing (i.e. the highest meaningfully-distinct row).
 */
static uint8_t rimps_get_max_vc(const struct rimps_domain *dom)
{
	uint8_t next_index = 1U;
	uint32_t cur_lval, next_lval;

	cur_lval = (mmio_read_32(DCVS_LUT_FREQUENCY(dom->osm_top_base, 0U)) &
		    DCVS_LUT_FREQUENCY_LVAL_BMSK) >> DCVS_LUT_FREQUENCY_LVAL_SHFT;
	next_lval = (mmio_read_32(DCVS_LUT_FREQUENCY(dom->osm_top_base, next_index)) &
		    DCVS_LUT_FREQUENCY_LVAL_BMSK) >> DCVS_LUT_FREQUENCY_LVAL_SHFT;

	while (cur_lval != next_lval && next_index < RIMPS_LUT_MAX_ROWS - 1U) {
		cur_lval = next_lval;
		next_index++;
		next_lval = (mmio_read_32(DCVS_LUT_FREQUENCY(dom->osm_top_base, next_index)) &
			    DCVS_LUT_FREQUENCY_LVAL_BMSK) >> DCVS_LUT_FREQUENCY_LVAL_SHFT;
	}

	return (uint8_t)(next_index - 1U);
}

static void rimps_enable(const struct rimps_domain *dom)
{
	rimps_config_common(dom);
	mmio_clrsetbits_32(PLL_FSM_CTRL(dom->osm_top_base), PLL_FSM_CTRL_FSM_EN_BMSK,
			    1U << PLL_FSM_CTRL_FSM_EN_SHFT);
	mmio_clrsetbits_32(RIMPS_ENABLE(dom->osm_top_base), RIMPS_ENABLE_RIMPS_EN_BMSK,
			    1U << RIMPS_ENABLE_RIMPS_EN_SHFT);
}

static void rimps_init(void)
{
	uint32_t i;

	mmio_clrsetbits_32(RIMPSTOP_SECURE_ACCESS_OVERRIDE,
			    RIMPSTOP_SECURE_ACCESS_OVERRIDE_CLKDOM_TIMER_NON_SECURE_ACCESS_EN_BMSK,
			    1U << RIMPSTOP_SECURE_ACCESS_OVERRIDE_CLKDOM_TIMER_NON_SECURE_ACCESS_EN_SHFT);
	mmio_clrsetbits_32(RIMPSTOP_GLOBAL_ENABLE, RIMPSTOP_GLOBAL_ENABLE_GLOBAL_ENABLE_BMSK,
			    1U << RIMPSTOP_GLOBAL_ENABLE_GLOBAL_ENABLE_SHFT);

	rimps_fw_load();

	for (i = 0U; i < RIMPS_DOMAIN_COUNT; i++) {
		struct rimps_domain *dom = &rimps_dcvs_domains[i];

		rimps_parse_vpp(dom);
		rimps_config_lut(dom);
		rimps_update_shared_data(dom);
	}

	rimps_init_apm();

	mmio_clrsetbits_32(RIMPSFAST_RIMPS_MUC_CLK_CTRL,
			    RIMPSFAST_RIMPS_MUC_CLK_CTRL_CORE_CLK_EN_BMSK,
			    1U << RIMPSFAST_RIMPS_MUC_CLK_CTRL_CORE_CLK_EN_SHFT);
	mmio_write_32(RIMPSFAST_CPU_LPM_ARB_CTL, 0x5U);

	for (i = 0U; i < RIMPS_DOMAIN_COUNT; i++) {
		struct rimps_domain *dom = &rimps_dcvs_domains[i];

		if (dom->domain_id == RIMPS_DOMAIN_L3) {
			mmio_clrsetbits_32(PLL_USER_CTL(dom->clk_ctl_base),
					    PLL_USER_CTL_POSTDIV_CTL_BMSK,
					    1U << PLL_USER_CTL_POSTDIV_CTL_SHFT);
		}

		mmio_clrsetbits_32(CORE_PERF_STATE_DESIRED(dom->osm_top_base, 0U),
				    CORE_PERF_STATE_DESIRED_SW_INDEX_BMSK,
				    (uint32_t)rimps_get_max_vc(dom) <<
				    CORE_PERF_STATE_DESIRED_SW_INDEX_SHFT);
		rimps_enable(dom);
	}
}

/*
 * rimps_dcvs_init - port of Clock_InitCPU(): configures the misc APSS
 * clock muxes/dividers RIMPS depends on, enables the CPUCP subsystem clock,
 * then runs the full OSM/DCVS bring-up above.
 */
void rimps_dcvs_init(void)
{
	mmio_clrsetbits_32(APSS_AHB_CLK_CFG, APSS_AHB_CLK_CFG_CDIV_COUNT_BMSK,
			    5U << APSS_AHB_CLK_CFG_CDIV_COUNT_SHFT);
	mmio_clrsetbits_32(APSS_AHB_CLK_CFG, APSS_AHB_CLK_CFG_GFMUX_SRC_SEL_BMSK,
			    1U << APSS_AHB_CLK_CFG_GFMUX_SRC_SEL_SHFT);

	mmio_clrsetbits_32(APSS_LMH_GFMUX_CFG, APSS_LMH_GFMUX_CFG_SRC_SEL_BMSK,
			    1U << APSS_LMH_GFMUX_CFG_SRC_SEL_SHFT);
	mmio_clrsetbits_32(APSS_LMH_CDIV_COUNT, APSS_LMH_CDIV_COUNT_BMSK,
			    2U << APSS_LMH_CDIV_COUNT_SHFT);

	mmio_clrsetbits_32(APSS_OSM_GFMUX_CFG, APSS_OSM_GFMUX_CFG_SRC_SEL_BMSK,
			    1U << APSS_OSM_GFMUX_CFG_SRC_SEL_SHFT);
	mmio_clrsetbits_32(APSS_OSM_CDIV_COUNT, APSS_OSM_CDIV_COUNT_BMSK,
			    1U << APSS_OSM_CDIV_COUNT_SHFT);

	mmio_clrsetbits_32(APSS_PERIPHCLK_GFMUX_CFG, APSS_PERIPHCLK_GFMUX_CFG_SRC_SEL_BMSK,
			    1U << APSS_PERIPHCLK_GFMUX_CFG_SRC_SEL_SHFT);
	mmio_clrsetbits_32(APSS_PERIPH_CDIV_COUNT, APSS_PERIPH_CDIV_COUNT_BMSK,
			    1U << APSS_PERIPH_CDIV_COUNT_SHFT);

	mmio_clrsetbits_32(APSS_IPM_GFMUX_CFG, APSS_IPM_GFMUX_CFG_SRC_SEL_BMSK,
			    1U << APSS_IPM_GFMUX_CFG_SRC_SEL_SHFT);
	mmio_clrsetbits_32(APSS_IPM_CDIV_COUNT, APSS_IPM_CDIV_COUNT_BMSK,
			    3U << APSS_IPM_CDIV_COUNT_SHFT);

	mmio_clrsetbits_32(RIMPSFAST_RIMPS_MUC_CLK_CTRL,
			    RIMPSFAST_RIMPS_MUC_CLK_CTRL_CORE_SS_CLK_EN_BMSK,
			    1U << RIMPSFAST_RIMPS_MUC_CLK_CTRL_CORE_SS_CLK_EN_SHFT);
	while ((mmio_read_32(RIMPSFAST_RIMPS_MUC_CLK_CTRL) &
		RIMPSFAST_RIMPS_MUC_CLK_CTRL_CORE_SS_CLK_EN_BMSK) == 0U) {
	}

	rimps_init();
}
