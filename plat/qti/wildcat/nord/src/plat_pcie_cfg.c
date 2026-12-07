/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <lib/mmio.h>

#include <platform_def.h>
#include <wildcat_plat.h>

void plat_qti_pcie_link_config(void)
{
	mmio_write_32(QTI_TCSR_PCIE_LINK_CONFIG_MODE_REG,
		      QTI_PCIE_LINK_CONFIG_MODE_X8_X4_X2_X2);
}
