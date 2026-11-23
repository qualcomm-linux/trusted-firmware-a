/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <drivers/qti/saw/saw.h>
#include <lib/mmio.h>

#include "saw_hwio.h"

void saw_init(void)
{
	/* Silver SPM configuration used by the CPU power-collapse sequence. */
	mmio_write_32(SILVER_SAW4_SRM_CTL, 0x3U);
	mmio_clrsetbits_32(SILVER_SAW4_CFG, SILVER_SAW4_CFG_CLK_DIV_BMSK,
			   0x14U << SILVER_SAW4_CFG_CLK_DIV_SHFT);
	mmio_write_32(SILVER_SAW4_SRM_PMIC_DATA_n(0U), 0x03030080U);
	mmio_write_32(SILVER_SAW4_SRM_PMIC_DATA_n(1U), 0x00030000U);

	/* APC0 AVS settings; CPRH enables hardware control after programming its targets. */
	saw_avs_ramp_en(1U);
	saw_avs_set_clock_divider(0U);
	saw_avs_set_voltage_step_size(1U, 1U);
	saw_avs_set_voltage_width(1U);
}
