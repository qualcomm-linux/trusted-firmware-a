/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Internal VPP types and interfaces shared by the fused-corner processing
 * and Shikra voltage-plan implementation.
 */

#ifndef VPP_INTERNAL_H
#define VPP_INTERNAL_H

#include <stdint.h>

#include <common/debug.h>
#include <drivers/qti/vpp/vpp.h>

#define VPP_CORE_VERIFY(x)					\
	do {							\
		if ((x) == 0) {				\
			ERROR("vpp: invariant failed: %s\n", #x); \
			panic();				\
		}						\
	} while (0)

typedef enum {
	VPP_CLK_SILVER,
	VPP_CLK_L3,
	VPP_CLK_GOLD,
	VPP_CLK_TOTAL
} vpp_clk_enum;

/* Callback reading a fused value out of eFuse shadow registers. */
typedef int32_t (*fuse_cb_t)(void);

/*
 * KV (quotient-per-mV) plan. kv_min/kv_max bound the valid runtime-computed
 * kv value for the ring-oscillator select in effect (shikra uses the
 * non-OPTIMIZED_VP, per-RO-select layout from the vendor reference).
 */
typedef struct {
	vpp_vlvl_t min_vlvl;
	vpp_vlvl_t max_vlvl;
	uint32_t kv[16];
	uint32_t kv_min[16];
	uint32_t kv_max[16];
} vpp_kv_t;

/* Per-corner fuse adjustments with aging disabled. */
typedef struct {
	vpp_vlvl_t vlvl;
	int16_t olv_fuse_adj;
	int16_t clv_fuse_adj;
	uint16_t ceil_floor_range_mV;
} vpp_fuse_adj_t;

/* Each voltage setting is a fused OLV and target-quotient point. */
typedef struct {
	vpp_vlvl_t vlvl;
	uint8_t vc;
	uint16_t olv_ref_mV;
	uint16_t initial_ceil_mV;
	uint16_t initial_floor_mV;
	fuse_cb_t fused_olv;
	fuse_cb_t fused_quot;
	fuse_cb_t fused_quot_offset;
	fuse_cb_t fused_ro;
	/* Populated at runtime by vpp_init_fused_corners(). */
	vpp_cprh_t cprh;
} vpp_voltage_settings_t;

/* Internal per-rail/clock-domain context, built fresh for each vpp_t entry. */
typedef struct {
	vpp_voltage_settings_t *voltage_setting;
	const vpp_osm_t *osm_setting;
	const vpp_fuse_adj_t *fuse_adj;
	vpp_kv_t *kv;
} vpp_internal_t;

extern vpp_t vpp_table[VPP_CLK_TOTAL];

void vpp_init_device_info(vpp_device_t *vpp_device_info);

/* Select the clock domain's tables for the device's fused speed bin/revision. */
void vpp_init_voltage_plan(vpp_clk_enum clk, vpp_internal_t *voltage_plan,
			   const vpp_device_t *vpp_device_info);

/* Shikra voltage limits and monotonicity checks for the fused corners. */
void vpp_validate_fused_corners(vpp_internal_t *vpp, uint8_t volt_setting_count);

#endif /* VPP_INTERNAL_H */
