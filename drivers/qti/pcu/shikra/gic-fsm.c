/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <stdint.h>

#include <drivers/qti/pcu/pcu.h>
#include <lib/mmio.h>

#include "pcu_hwio.h"

/* Configure the GIC sleep handshake FSM used for the VddMin transition. */
void gic_fsm_init(void)
{
	/* Disable the FSM interface while updating its thresholds. */
	mmio_write_32(APSS_GICSLP_CTRL, 0x7cU);
	mmio_write_32(APSS_GICSLP_CNTR1, 0x60006U);
	mmio_write_32(APSS_GICSLP_CNTR2, 0x60fffU);
	mmio_write_32(APSS_GICSLP_CTRL, 0x78U);
}
