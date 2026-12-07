/*
 * Copyright (c) 2026 Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <arch_helpers.h>
#include <common/debug.h>

#include <qti_plat.h>
#include <wildcat_plat.h>

#pragma weak plat_qti_pcie_link_config

void plat_qti_pcie_link_config(void)
{
}

void plat_cluster_init_wrapper(void)
{
	/* Wildcat does not use the Bruin cluster initialization sequence. */
}

void plat_qti_bl31_setup_pre(void)
{
}

void plat_qti_bl31_setup_post(void)
{
	plat_qti_pcie_link_config();
}

void __dead2 qti_panic(void)
{
	panic();
}


int sysdbg_reset_check(void)
{
	return 0;
}

void sysdbg_entry_handler(void)
{
}
