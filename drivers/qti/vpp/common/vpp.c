/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * VPP top-level: fuse readout, voltage-plan selection, and fused-corner
 * initialization for every rail/clock domain, merged into the public vpp_t
 * plan clients fetch through vpp_get_plan().
 * Only fused operating points are used; no intermediate corners or extra
 * virtual-corner voltage/quotient reductions are applied.
 */

#include <stdint.h>
#include <string.h>

#include <drivers/qti/vpp/vpp.h>

#include "vpp_internal.h"

#define VPP_OLV_FUSED(t)	((t)->olv_ref_mV + (int16_t)(t)->fused_olv())

static vpp_device_t vpp_device;

static const vpp_fuse_adj_t *vpp_get_fuse_adj_table(
	const vpp_fuse_adj_t *fuse_adj_table, vpp_vlvl_t vlvl)
{
	uint8_t idx = 0;
	const vpp_fuse_adj_t *fuse_adj = NULL;

	if (fuse_adj_table != NULL) {
		while (fuse_adj_table[idx].vlvl != VPP_VLVL_INVALID) {
			if (fuse_adj_table[idx].vlvl == vlvl) {
				fuse_adj = &fuse_adj_table[idx];
				break;
			}
			idx++;
		}
	}

	return fuse_adj;
}

static uint32_t vpp_get_kv(vpp_kv_t *kv_table, vpp_vlvl_t vlvl, uint32_t ro)
{
	uint8_t idx;
	uint32_t kv = 0;

	if (kv_table) {
		for (idx = 0; kv_table[idx].min_vlvl != VPP_VLVL_INVALID; idx++) {
			if (vlvl > kv_table[idx].min_vlvl &&
			    vlvl <= kv_table[idx].max_vlvl) {
				kv = kv_table[idx].kv[ro];
				break;
			}
		}

		/* The lowest fused corner uses the first KV interval. */
		if (!kv) {
			for (idx = 0; kv_table[idx].min_vlvl != VPP_VLVL_INVALID; idx++) {
				if (vlvl <= kv_table[idx].min_vlvl ||
				    kv_table[idx].max_vlvl >= vlvl) {
					kv = kv_table[idx].kv[ro];
					break;
				}
			}
		}
	}

	VPP_CORE_VERIFY(kv);
	return kv;
}

/* Recompute KV from two fused olv/quot points, overwriting the generated kv tables. */
static void vpp_calculate_kv(vpp_internal_t *vpp, uint8_t volt_count)
{
	vpp_voltage_settings_t *volt_setting;
	vpp_vlvl_t vlvl = VPP_VLVL_INVALID;
	uint16_t fused_olv = 0;
	uint16_t fused_quot = 0;
	uint32_t kv;
	uint8_t ro = 0;
	uint8_t idx, idx2, idx1;
	vpp_kv_t *kv_table = vpp->kv;

	if (kv_table == NULL) {
		return;
	}

	for (idx = volt_count; idx-- > 0; ) {
		volt_setting = &vpp->voltage_setting[idx];

		if (fused_olv) {
			/* calculate kv with 2nd fused point */
			if ((uint8_t)volt_setting->fused_ro() != ro) {
				kv = (uint32_t)(1000 * (int16_t)volt_setting->fused_quot_offset()) /
				     (fused_olv - VPP_OLV_FUSED(volt_setting));
			} else {
				kv = (uint32_t)(1000 *
				     (fused_quot - (int16_t)volt_setting->fused_quot())) /
				     (fused_olv - VPP_OLV_FUSED(volt_setting));
			}

			for (idx2 = 0; kv_table[idx2].min_vlvl != VPP_VLVL_INVALID; idx2++) {
				if (volt_setting->vlvl >= kv_table[idx2].min_vlvl &&
				    vlvl <= kv_table[idx2].max_vlvl &&
				    kv >= kv_table[idx2].kv_min[ro] &&
				    kv <= kv_table[idx2].kv_max[ro]) {
					for (idx1 = 0; idx1 < 16; idx1++) {
						kv_table[idx2].kv[idx1] = kv;
					}
				}
			}
		}

		fused_olv = VPP_OLV_FUSED(volt_setting);
		fused_quot = (int16_t)volt_setting->fused_quot();
		vlvl = volt_setting->vlvl;
		ro = (uint8_t)volt_setting->fused_ro();
	}
}

/* Apply the fixed Shikra calibration with aging disabled. */
static void vpp_init_fused_corners(vpp_internal_t *vpp)
{
	uint8_t volt_count = 0;
	uint8_t idx;
	uint8_t fused_ro;
	uint16_t fused_olv;
	uint16_t fused_quot;
	uint32_t kv;
	const vpp_fuse_adj_t *fuse_adj;
	vpp_voltage_settings_t *volt_setting;

	while (vpp->voltage_setting[volt_count].vlvl != VPP_VLVL_INVALID) {
		volt_count++;
	}

	vpp_calculate_kv(vpp, volt_count);

	/* Every retained corner has its own fused voltage and quotient. */
	for (idx = volt_count; idx-- > 0; ) {
		volt_setting = &vpp->voltage_setting[idx];
		fuse_adj = vpp_get_fuse_adj_table(vpp->fuse_adj, volt_setting->vlvl);
		VPP_CORE_VERIFY(fuse_adj);

		fused_olv = VPP_OLV_FUSED(volt_setting);
		fused_quot = (int16_t)volt_setting->fused_quot();
		fused_ro = (uint8_t)volt_setting->fused_ro();

		/* Initialize voltages and quotient from the fused values and adjustments. */
		kv = vpp_get_kv(vpp->kv, volt_setting->vlvl, fused_ro);
		volt_setting->cprh.ceil_mV = fused_olv + fuse_adj->olv_fuse_adj;
		volt_setting->cprh.floor_mV = volt_setting->cprh.ceil_mV -
			fuse_adj->ceil_floor_range_mV;
		volt_setting->cprh.vc = volt_setting->vc;
		volt_setting->cprh.ro = fused_ro;
		volt_setting->cprh.target_quot = fused_quot +
			(int32_t)kv * fuse_adj->clv_fuse_adj / 1000;
	}

	vpp_validate_fused_corners(vpp, volt_count);
}

static void vpp_init_osm_cprh_plan(vpp_t *vpp, vpp_internal_t *voltage_plan)
{
	uint16_t cnt;
	vpp_voltage_settings_t *vc_setting;

	for (cnt = 0; voltage_plan->osm_setting[cnt].vlvl != VPP_VLVL_INVALID; cnt++) {
		vc_setting = &voltage_plan->voltage_setting[voltage_plan->osm_setting[cnt].vc];
		memcpy(&vpp->osm[cnt], &voltage_plan->osm_setting[cnt], sizeof(vpp_osm_t));
		memcpy(&vpp->cprh[cnt], &vc_setting->cprh, sizeof(vpp_cprh_t));
		vpp->cnt++;
	}
}

const vpp_device_t *vpp_get_device_info(void)
{
	return &vpp_device;
}

const vpp_t *vpp_get_plan(const char *rail, const char *clk)
{
	uint32_t idx;

	for (idx = 0; idx < VPP_CLK_TOTAL; idx++) {
		if (!strcmp(vpp_table[idx].rail_name, rail) &&
		    !strcmp(vpp_table[idx].clk_name, clk)) {
			return &vpp_table[idx];
		}
	}

	return NULL;
}

void vpp_init(void)
{
	vpp_internal_t voltage_plan;
	uint32_t idx;

	vpp_init_device_info(&vpp_device);

	for (idx = 0; idx < VPP_CLK_TOTAL; idx++) {
		/* Pick the voltage plan matching this device's fused speed bin/revision. */
		vpp_init_voltage_plan(idx, &voltage_plan, &vpp_device);
		/* Calibrate the fused corners before publishing their hardware data. */
		vpp_init_fused_corners(&voltage_plan);
		/* merge osm & cprh data for client's use */
		vpp_init_osm_cprh_plan(&vpp_table[idx], &voltage_plan);
	}
}
