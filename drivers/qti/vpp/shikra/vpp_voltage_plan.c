/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Shikra fuse readout, calibration tables, voltage-plan selection, APM
 * lookup, and fused-corner validation.
 *
 * Calibration data is transcribed from the generated Shikra voltage plan.
 * Only fused operating points are exposed; SVS_L1 and NOM_L1 are omitted.
 */

#include <stddef.h>
#include <stdint.h>

#include "vpp_fuse_hwio.h"
#include "vpp_internal.h"

#define VPP_MAX_SPEED_BIN	3U
#define VPP_MAX_CPR_LOCAL_RC	2U

/* Shikra feature configuration consumed by VPP and RIMPS. */
#define VPP_ACD_ON			1
#define VPP_AVG_ON			0
#define VPP_AUTO_APM			1

/* PMIC step size and APM crossover voltages in mV. */
#define VPP_PMIC_STEP_SIZE		4
#define VPP_APM_THRESHOLD_VOLTAGE	752
#define VPP_APM_INTERMEDIATE_VOLTAGE	880

#define VPP_CPR_LOCAL_RC	VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW3_MSB, CPR_LOCAL_RC)
#define VPP_SPEED_BIN		VPP_HWIO_INM(QFPROM_CORR_PTE_ROW3_LSB, SPEED_BIN)

/* Shikra uses fixed ring-oscillator selections for its fused corners. */
static int32_t vpp_ro_sel_13(void)
{
	return 13;
}

static int32_t vpp_ro_sel_7(void)
{
	return 7;
}

/* Target-voltage fuse callbacks return the offset in mV from the reference. */

static int32_t cpr10_targ_volt_lsvs(void)
{
	return VPP_OLV(VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW8_LSB, CPR10_TARG_VOLT_LSVS));
}

static int32_t cpr10_targ_volt_svs(void)
{
	return VPP_OLV(VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW8_MSB, CPR10_TARG_VOLT_SVS));
}

static int32_t cpr10_targ_volt_nom(void)
{
	return VPP_OLV(VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW9_LSB, CPR10_TARG_VOLT_NOM));
}

static int32_t cpr10_targ_volt_tur(void)
{
	return VPP_OLV(VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW9_MSB, CPR10_TARG_VOLT_TUR));
}

static int32_t cpr10_targ_volt_boost(void)
{
	return VPP_OLV(VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW9_MSB, CPR10_TARG_VOLT_BOOST));
}

static int32_t cpr12_targ_volt_lsvs(void)
{
	return VPP_OLV(VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW4_MSB, CPR12_TARG_VOLT_LSVS));
}

static int32_t cpr12_targ_volt_svs(void)
{
	return VPP_OLV(VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW5_LSB, CPR12_TARG_VOLT_SVS));
}

static int32_t cpr12_targ_volt_nom(void)
{
	return VPP_OLV(VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW5_MSB, CPR12_TARG_VOLT_NOM));
}

static int32_t cpr12_targ_volt_tur(void)
{
	return VPP_OLV(VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW5_MSB, CPR12_TARG_VOLT_TUR));
}

static int32_t cpr11_targ_volt_lsvs(void)
{
	return VPP_OLV(VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW5_MSB, CPR11_TARG_VOLT_LSVS));
}

static int32_t cpr11_targ_volt_svs(void)
{
	return VPP_OLV(VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW6_LSB, CPR11_TARG_VOLT_SVS));
}

static int32_t cpr11_targ_volt_nom(void)
{
	return VPP_OLV(VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW6_MSB, CPR11_TARG_VOLT_NOM));
}

static int32_t cpr11_targ_volt_tur(void)
{
	return VPP_OLV(VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW7_LSB, CPR11_TARG_VOLT_TUR));
}

static int32_t cpr11_targ_volt_boost(void)
{
	return VPP_OLV(VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW7_MSB, CPR11_TARG_VOLT_BOOST));
}

/* Target-quotient fuse callbacks return the final target quotient. */

static int32_t cpr10_quot_min_lsvs(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW7_MSB, CPR10_QUOT_MIN_LSVS);
}

static int32_t cpr10_quot_min_svs(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW8_LSB, CPR10_QUOT_MIN_SVS);
}

static int32_t cpr10_quot_min_nom(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW8_MSB, CPR10_QUOT_MIN_NOM);
}

static int32_t cpr10_quot_min_tur(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW8_MSB, CPR10_QUOT_MIN_TUR);
}

static int32_t cpr10_quot_min_boost(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW9_LSB, CPR10_QUOT_MIN_BOOST);
}

static int32_t cpr12_quot_min_lsvs(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW4_LSB, CPR12_QUOT_MIN_LSVS);
}

static int32_t cpr12_quot_min_svs(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW4_MSB, CPR12_QUOT_MIN_SVS);
}

static int32_t cpr12_quot_min_nom(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW4_MSB, CPR12_QUOT_MIN_NOM);
}

static int32_t cpr12_quot_min_tur(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW5_LSB, CPR12_QUOT_MIN_TUR);
}

static int32_t cpr11_quot_min_lsvs(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW6_LSB, CPR11_QUOT_MIN_LSVS);
}

static int32_t cpr11_quot_min_svs(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW6_LSB, CPR11_QUOT_MIN_SVS);
}

static int32_t cpr11_quot_min_nom(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW6_MSB, CPR11_QUOT_MIN_NOM);
}

static int32_t cpr11_quot_min_tur(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW6_MSB, CPR11_QUOT_MIN_TUR);
}

static int32_t cpr11_quot_min_boost(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW7_LSB, CPR11_QUOT_MIN_BOOST);
}

/* Each controller shares a quotient-offset fuse across its corners. */

static int32_t cpr10_quot_offset(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW7_MSB, CPR10_QUOT_OFFSET) *
	       VPP_CLV_QUOT_OFFSET_PACK_FACTOR;
}

static int32_t cpr12_quot_offset(void)
{
	return VPP_HWIO_INM(QFPROM_RAW_CALIB_ROW4_LSB, CPR12_QUOT_OFFSET) *
	       VPP_CLV_QUOT_OFFSET_PACK_FACTOR;
}

static int32_t cpr11_quot_offset(void)
{
	return VPP_HWIO_INM(QFPROM_CORR_CALIB_ROW5_MSB, CPR11_QUOT_OFFSET) *
	       VPP_CLV_QUOT_OFFSET_PACK_FACTOR;
}

/* Voltage Settings */

/*
 * Virtual-corner IDs are contiguous indices into these fused-point tables.
 * CPRH programming data is populated at runtime.
 */
static vpp_voltage_settings_t volt_setting_l3[] = {
	{ VPP_VLVL_LOWSVS, 0, 644, 644, 588,
	  cpr12_targ_volt_lsvs, cpr12_quot_min_lsvs,
	  NULL, vpp_ro_sel_13 },
	{ VPP_VLVL_SVS, 1, 728, 728, 588,
	  cpr12_targ_volt_svs, cpr12_quot_min_svs,
	  cpr12_quot_offset, vpp_ro_sel_13 },
	{ VPP_VLVL_NOM, 2, 872, 872, 704,
	  cpr12_targ_volt_nom, cpr12_quot_min_nom,
	  cpr12_quot_offset, vpp_ro_sel_13 },
	{ VPP_VLVL_TUR, 3, 988, 988, 724,
	  cpr12_targ_volt_tur, cpr12_quot_min_tur,
	  cpr12_quot_offset, vpp_ro_sel_7 },
	{ VPP_VLVL_INVALID }
};

static vpp_voltage_settings_t volt_setting_silver[] = {
	{ VPP_VLVL_LOWSVS, 0, 644, 644, 588,
	  cpr10_targ_volt_lsvs, cpr10_quot_min_lsvs,
	  NULL, vpp_ro_sel_13 },
	{ VPP_VLVL_SVS, 1, 728, 728, 588,
	  cpr10_targ_volt_svs, cpr10_quot_min_svs,
	  cpr10_quot_offset, vpp_ro_sel_13 },
	{ VPP_VLVL_NOM, 2, 872, 872, 704,
	  cpr10_targ_volt_nom, cpr10_quot_min_nom,
	  cpr10_quot_offset, vpp_ro_sel_13 },
	{ VPP_VLVL_TUR, 3, 988, 988, 724,
	  cpr10_targ_volt_tur, cpr10_quot_min_tur,
	  cpr10_quot_offset, vpp_ro_sel_7 },
	{ VPP_VLVL_BOOST, 4, 988, 988, 724,
	  cpr10_targ_volt_boost, cpr10_quot_min_boost,
	  cpr10_quot_offset, vpp_ro_sel_7 },
	{ VPP_VLVL_INVALID }
};

static vpp_voltage_settings_t volt_setting_gold[] = {
	{ VPP_VLVL_LOWSVS, 0, 644, 644, 588,
	  cpr11_targ_volt_lsvs, cpr11_quot_min_lsvs,
	  NULL, vpp_ro_sel_13 },
	{ VPP_VLVL_SVS, 1, 728, 728, 588,
	  cpr11_targ_volt_svs, cpr11_quot_min_svs,
	  cpr11_quot_offset, vpp_ro_sel_13 },
	{ VPP_VLVL_NOM, 2, 872, 872, 704,
	  cpr11_targ_volt_nom, cpr11_quot_min_nom,
	  cpr11_quot_offset, vpp_ro_sel_13 },
	{ VPP_VLVL_TUR, 3, 988, 988, 796,
	  cpr11_targ_volt_tur, cpr11_quot_min_tur,
	  cpr11_quot_offset, vpp_ro_sel_7 },
	{ VPP_VLVL_BOOST, 4, 988, 988, 796,
	  cpr11_targ_volt_boost, cpr11_quot_min_boost,
	  cpr11_quot_offset, vpp_ro_sel_7 },
	{ VPP_VLVL_INVALID }
};

static vpp_voltage_settings_t * const volt_setting_table[VPP_CLK_TOTAL] = {
	volt_setting_silver,
	volt_setting_l3,
	volt_setting_gold,
};

/*
 * OSM settings: bins 0 and 1 share the same plan for each CPR revision.
 * Fields: vlvl, lval, clk_src, max_core_count, vc, acd_acdcr, acd_acdsscr,
 * acd_avg_cfg_2.
 */

static const vpp_osm_t osm_l3_rev0[] = {
	{ VPP_VLVL_LOWSVS, 29, 1, 4, 0, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_SVS, 42, 1, 4, 1, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_NOM, 63, 1, 4, 2, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_TUR, 71, 1, 4, 3, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_INVALID }
};

static const vpp_osm_t osm_silver_rev1[] = {
	{ VPP_VLVL_LOWSVS, 40, 1, 4, 0, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_SVS, 53, 1, 4, 1, 0x802D5FFD, 0x961, 0x0 },
	{ VPP_VLVL_NOM, 78, 1, 4, 2, 0xA02B5FFD, 0x961, 0x0 },
	{ VPP_VLVL_TUR, 94, 1, 4, 3, 0x802B5FFD, 0x961, 0x0 },
	{ VPP_VLVL_INVALID }
};

static const vpp_osm_t osm_silver_sb2_rev0[] = {
	{ VPP_VLVL_LOWSVS, 40, 1, 4, 0, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_SVS, 53, 1, 4, 1, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_NOM, 78, 1, 4, 2, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_INVALID }
};

static const vpp_osm_t osm_l3_sb2_rev1[] = {
	{ VPP_VLVL_LOWSVS, 29, 1, 4, 0, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_SVS, 42, 1, 4, 1, 0xA02D5FFD, 0x961, 0x0 },
	{ VPP_VLVL_NOM, 63, 1, 4, 2, 0x802C5FFD, 0x961, 0x0 },
	{ VPP_VLVL_INVALID }
};

static const vpp_osm_t osm_gold_rev0[] = {
	{ VPP_VLVL_LOWSVS, 40, 1, 4, 0, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_SVS, 53, 1, 4, 1, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_NOM, 78, 1, 4, 2, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_TUR, 99, 1, 4, 3, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_INVALID }
};

static const vpp_osm_t osm_l3_sb2_rev0[] = {
	{ VPP_VLVL_LOWSVS, 29, 1, 4, 0, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_SVS, 42, 1, 4, 1, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_NOM, 63, 1, 4, 2, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_INVALID }
};

static const vpp_osm_t osm_silver_sb2_rev1[] = {
	{ VPP_VLVL_LOWSVS, 40, 1, 4, 0, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_SVS, 53, 1, 4, 1, 0x802D5FFD, 0x961, 0x0 },
	{ VPP_VLVL_NOM, 78, 1, 4, 2, 0xA02B5FFD, 0x961, 0x0 },
	{ VPP_VLVL_INVALID }
};

static const vpp_osm_t osm_l3_rev1[] = {
	{ VPP_VLVL_LOWSVS, 29, 1, 4, 0, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_SVS, 42, 1, 4, 1, 0xA02D5FFD, 0x961, 0x0 },
	{ VPP_VLVL_NOM, 63, 1, 4, 2, 0x802C5FFD, 0x961, 0x0 },
	{ VPP_VLVL_TUR, 71, 1, 4, 3, 0xA02B5FFD, 0x961, 0x0 },
	{ VPP_VLVL_INVALID }
};

static const vpp_osm_t osm_gold_sb2_rev1[] = {
	{ VPP_VLVL_LOWSVS, 40, 1, 4, 0, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_SVS, 53, 1, 4, 1, 0x802D5FFD, 0x961, 0x0 },
	{ VPP_VLVL_NOM, 78, 1, 4, 2, 0xA02B5FFD, 0x961, 0x0 },
	{ VPP_VLVL_INVALID }
};

static const vpp_osm_t osm_gold_sb2_rev0[] = {
	{ VPP_VLVL_LOWSVS, 40, 1, 4, 0, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_SVS, 53, 1, 4, 1, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_NOM, 78, 1, 4, 2, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_INVALID }
};

static const vpp_osm_t osm_gold_rev1[] = {
	{ VPP_VLVL_LOWSVS, 40, 1, 4, 0, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_SVS, 53, 1, 4, 1, 0x802D5FFD, 0x961, 0x0 },
	{ VPP_VLVL_NOM, 78, 1, 4, 2, 0xA02B5FFD, 0x961, 0x0 },
	{ VPP_VLVL_TUR, 99, 1, 4, 3, 0x802B5FFD, 0x961, 0x0 },
	{ VPP_VLVL_INVALID }
};

static const vpp_osm_t osm_silver_rev0[] = {
	{ VPP_VLVL_LOWSVS, 40, 1, 4, 0, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_SVS, 53, 1, 4, 1, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_NOM, 78, 1, 4, 2, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_TUR, 94, 1, 4, 3, 0x882F5FFD, 0x9F1, 0x0 },
	{ VPP_VLVL_INVALID }
};

static const vpp_osm_t * const
osm_table[VPP_CLK_TOTAL][VPP_MAX_SPEED_BIN][VPP_MAX_CPR_LOCAL_RC] = {
	{
		{osm_silver_rev0, osm_silver_rev1},
		{osm_silver_rev0, osm_silver_rev1},
		{osm_silver_sb2_rev0, osm_silver_sb2_rev1},
	},
	{
		{osm_l3_rev0, osm_l3_rev1},
		{osm_l3_rev0, osm_l3_rev1},
		{osm_l3_sb2_rev0, osm_l3_sb2_rev1},
	},
	{
		{osm_gold_rev0, osm_gold_rev1},
		{osm_gold_rev0, osm_gold_rev1},
		{osm_gold_sb2_rev0, osm_gold_sb2_rev1},
	},
};

/* KV Data */

static vpp_kv_t kv_gold[] = {
	{ VPP_VLVL_LOWSVS, VPP_VLVL_SVS,
	  { [13] = 2380 }, { [13] = 1380 }, { [13] = 3380 } },
	{ VPP_VLVL_SVS, VPP_VLVL_NOM,
	  { [13] = 2340 }, { [13] = 1340 }, { [13] = 3340 } },
	{ VPP_VLVL_NOM, VPP_VLVL_TUR,
	  { [7] = 1890 }, { [7] = 890 }, { [7] = 2890 } },
	{ VPP_VLVL_TUR, VPP_VLVL_BOOST,
	  { [7] = 1780 }, { [7] = 780 }, { [7] = 2780 } },
	{ VPP_VLVL_INVALID }
};

static vpp_kv_t kv_l3[] = {
	{ VPP_VLVL_LOWSVS, VPP_VLVL_SVS,
	  { [13] = 2390 }, { [13] = 1390 }, { [13] = 3390 } },
	{ VPP_VLVL_SVS, VPP_VLVL_NOM,
	  { [13] = 2350 }, { [13] = 1350 }, { [13] = 3350 } },
	{ VPP_VLVL_NOM, VPP_VLVL_TUR,
	  { [7] = 1900 }, { [7] = 900 }, { [7] = 2900 } },
	{ VPP_VLVL_INVALID }
};

static vpp_kv_t kv_silver[] = {
	{ VPP_VLVL_LOWSVS, VPP_VLVL_SVS,
	  { [13] = 2380 }, { [13] = 1380 }, { [13] = 3380 } },
	{ VPP_VLVL_SVS, VPP_VLVL_NOM,
	  { [13] = 2340 }, { [13] = 1340 }, { [13] = 3340 } },
	{ VPP_VLVL_NOM, VPP_VLVL_TUR,
	  { [7] = 1890 }, { [7] = 890 }, { [7] = 2890 } },
	{ VPP_VLVL_TUR, VPP_VLVL_BOOST,
	  { [7] = 1780 }, { [7] = 780 }, { [7] = 2780 } },
	{ VPP_VLVL_INVALID }
};

static vpp_kv_t * const kv_table[VPP_CLK_TOTAL] = {
	kv_silver,
	kv_l3,
	kv_gold,
};

/* Common fuse adjustments for every supported CPR revision. */

static const vpp_fuse_adj_t fuse_adj_silver[] = {
	{ VPP_VLVL_LOWSVS, 0, -20, 24 },
	{ VPP_VLVL_SVS, 0, -20, 24 },
	{ VPP_VLVL_NOM, -4, -36, 32 },
	{ VPP_VLVL_TUR, -20, -52, 32 },
	{ VPP_VLVL_BOOST, 0, 0, 32 },
	{ VPP_VLVL_INVALID }
};

static const vpp_fuse_adj_t fuse_adj_l3[] = {
	{ VPP_VLVL_LOWSVS, -16, -40, 24 },
	{ VPP_VLVL_SVS, -16, -40, 24 },
	{ VPP_VLVL_NOM, -24, -56, 32 },
	{ VPP_VLVL_TUR, -80, -112, 32 },
	{ VPP_VLVL_INVALID }
};

static const vpp_fuse_adj_t fuse_adj_gold[] = {
	{ VPP_VLVL_LOWSVS, 0, -20, 0 },
	{ VPP_VLVL_SVS, 0, -20, 0 },
	{ VPP_VLVL_NOM, -4, -36, 0 },
	{ VPP_VLVL_TUR, -8, -40, 0 },
	{ VPP_VLVL_BOOST, 0, 0, 0 },
	{ VPP_VLVL_INVALID }
};

static const vpp_fuse_adj_t * const fuse_adj_table[VPP_CLK_TOTAL] = {
	fuse_adj_silver,
	fuse_adj_l3,
	fuse_adj_gold,
};

void vpp_init_device_info(vpp_device_t *vpp_device_info)
{
	vpp_device_info->prop.acd_enable = VPP_ACD_ON;
	vpp_device_info->prop.avg_enable = VPP_AVG_ON;
	vpp_device_info->speed_bin = VPP_SPEED_BIN;
	vpp_device_info->cpr_local_rev = VPP_CPR_LOCAL_RC;
}

/* Public vpp context shared with clients. */
/* Static storage initializes cnt to zero; vpp_init() fills it from the plan. */
vpp_t vpp_table[VPP_CLK_TOTAL] = {
	[VPP_CLK_SILVER] = {
		.rail_name = "APC",
		.clk_name = "Silver",
	},
	[VPP_CLK_L3] = {
		.rail_name = "APC",
		.clk_name = "L3",
	},
	[VPP_CLK_GOLD] = {
		.rail_name = "APC",
		.clk_name = "Gold",
	},
};

void vpp_init_voltage_plan(vpp_clk_enum clk, vpp_internal_t *voltage_plan,
			   const vpp_device_t *vpp_device_info)
{
	uint8_t rc = vpp_device_info->cpr_local_rev;
	uint8_t speed_bin = vpp_device_info->speed_bin;

	VPP_CORE_VERIFY(clk < VPP_CLK_TOTAL);
	VPP_CORE_VERIFY(speed_bin < VPP_MAX_SPEED_BIN);
	VPP_CORE_VERIFY(rc < VPP_MAX_CPR_LOCAL_RC);

	voltage_plan->voltage_setting = volt_setting_table[clk];
	voltage_plan->osm_setting = osm_table[clk][speed_bin][rc];
	voltage_plan->kv = kv_table[clk];
	voltage_plan->fuse_adj = fuse_adj_table[clk];
}

void vpp_get_apm_vc(const char *rail, const char *clk, uint8_t *apm_vc,
		    uint16_t *apm_threshold_mV, uint16_t *apm_intermediate_mV,
		    uint8_t *is_required)
{
	const vpp_t *vpp;

	vpp = vpp_get_plan(rail, clk);
	VPP_CORE_VERIFY(vpp);

	/* reserve highest vc + 1 for the APM intermediate crossover voltage */
	*apm_vc = vpp->cprh[vpp->cnt - 1].vc + 1;
	*apm_threshold_mV = VPP_APM_THRESHOLD_VOLTAGE;
	*apm_intermediate_mV = VPP_APM_INTERMEDIATE_VOLTAGE;
	*is_required = VPP_AUTO_APM ? APM_AUTO_MODE : APM_SW_MODE;
}

static uint32_t vpp_round_up(uint32_t value, uint32_t multiplier)
{
	if (value % multiplier == 0) {
		return value;
	}

	return value + multiplier - (value % multiplier);
}

void vpp_validate_fused_corners(vpp_internal_t *vpp, uint8_t volt_setting_count)
{
	vpp_voltage_settings_t *setting;
	vpp_voltage_settings_t *prev_setting;
	uint8_t idx;

	/*
	 * SLT-margin handling is omitted; the reference falls back to is_slt_plat=0
	 * when the DAL PlatformInfo SLT key is absent.
	 */
	for (idx = 0; idx < volt_setting_count; idx++) {
		setting = &vpp->voltage_setting[idx];

		/* cap floor/ceil if out of range */
		if (setting->cprh.ceil_mV > setting->initial_ceil_mV) {
			setting->cprh.ceil_mV = setting->initial_ceil_mV;
		} else if (setting->cprh.ceil_mV < setting->initial_floor_mV) {
			setting->cprh.ceil_mV = setting->initial_floor_mV;
		}

		if (setting->cprh.floor_mV < setting->initial_floor_mV) {
			setting->cprh.floor_mV = setting->initial_floor_mV;
		} else if (setting->cprh.floor_mV > setting->cprh.ceil_mV) {
			setting->cprh.floor_mV = setting->cprh.ceil_mV;
		}

		/* round up to a multiple of the PMIC step size */
		setting->cprh.ceil_mV = vpp_round_up(setting->cprh.ceil_mV,
						     VPP_PMIC_STEP_SIZE);
		setting->cprh.floor_mV = vpp_round_up(setting->cprh.floor_mV,
						      VPP_PMIC_STEP_SIZE);

		if (idx > 0) {
			prev_setting = &vpp->voltage_setting[idx - 1];

			/* monotonic check on open-loop/ceiling voltage */
			if (prev_setting->cprh.ceil_mV > setting->cprh.ceil_mV) {
				setting->cprh.ceil_mV = prev_setting->cprh.ceil_mV;
			}

			/* monotonic check on floor voltage */
			if (prev_setting->cprh.floor_mV > setting->cprh.floor_mV) {
				setting->cprh.floor_mV = prev_setting->cprh.floor_mV;
			}

			/* monotonic check on target quotient */
			if (prev_setting->cprh.ro == setting->cprh.ro &&
			    prev_setting->cprh.target_quot > setting->cprh.target_quot) {
				setting->cprh.target_quot = prev_setting->cprh.target_quot;
			}
		}
	}
}
