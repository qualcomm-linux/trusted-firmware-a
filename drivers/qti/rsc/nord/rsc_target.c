/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Nord APSS RSC static low-power sequence and target data.
 */

#include <stddef.h>
#include <stdint.h>

#include <drivers/qti/rsc/rsc.h>
#include <lib/utils_def.h>

#include "../rsc_internal.h"
#include "rsc_regs.h"

/* APSS subsystem sleep sequence with the downstream PDC handshake. */
static const uint16_t nord_apss_ss_pdc_hs[] = {
	0x20c0, 0x5003, 0x7003, 0x4003, 0x0006,
	0x0006, 0x0005, 0x0005, 0x0004, 0x0003,
	0x0002, 0x0005, 0x5000, 0x5008, 0x7008,
	0x500c, 0x700c, 0x5011, 0x7011, 0x5012,
	0x7012, 0x5017, 0x7017, 0x20c1, 0x5001,
	0x7001, 0x4001, 0x7000, 0x0004, 0x20c2,
	0x5002, 0x7002, 0x4002, 0x5009, 0x7009,
	0x500d, 0x700d, 0x5013, 0x7013, 0x5014,
	0x7014, 0x5018, 0x7018, 0x601a, 0x20c3,
	0x5004, 0x7004, 0x4004, 0x1000, 0x1000,
};

static const struct rsc_branch nord_apss_branches[] = {
	{ 0U, 0x01aU },
	{ 1U, 0x036U },
	{ 2U, 0x042U },
	{ 3U, 0x060U },
};

static const struct rsc_mode nord_apss_modes[] = {
	{
		.id = RSC_APSS_MODE_SS_PDC_HS,
		.start_addr = 0U,
		.commands = nord_apss_ss_pdc_hs,
		.command_count = ARRAY_SIZE(nord_apss_ss_pdc_hs),
		.branches = nord_apss_branches,
		.branch_count = ARRAY_SIZE(nord_apss_branches),
	},
};

static struct rsc_instance nord_apss_rsc = {
	.name = "apss",
	.base = NORD_APSS_RSC_BASE,
	.modes = nord_apss_modes,
	.mode_count = ARRAY_SIZE(nord_apss_modes),
	.hidden_tcs_owner = 2U,
};

struct rsc_instance *rsc_target_get_instances(size_t *count)
{
	*count = 1U;
	return &nord_apss_rsc;
}
