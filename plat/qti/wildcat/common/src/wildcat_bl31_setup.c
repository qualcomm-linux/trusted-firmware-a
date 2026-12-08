/*
 * Copyright (c) 2026 Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <arch_helpers.h>
#include <common/debug.h>

#include <qti_plat.h>

#ifdef QTI_MBOX
#include <drivers/qti/mbox/qti_mbox.h>
#endif /* QTI_MBOX */

void plat_cluster_init_wrapper(void)
{
	/* Wildcat does not use the Bruin cluster initialization sequence. */
}

void plat_qti_bl31_setup_pre(void)
{
}

void plat_qti_bl31_setup_post(void)
{
#ifdef QTI_MBOX
	int ret = qti_mbox_init();

	if (ret != 0) {
		WARN("Mailbox init failed: %d\n", ret);
	}
#endif /* QTI_MBOX */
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
