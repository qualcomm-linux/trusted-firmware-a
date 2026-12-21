/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef QTI_SYSDBG_MACROS_S
#define QTI_SYSDBG_MACROS_S

#if defined(QTI_SDI_BUILD) && QTI_SDI_BUILD
	.extern	sysdbg_reset_check
	.extern	sysdbg_entry_handler
#endif

	/* -----------------------------------------------------
	 * SDI hook of plat_reset_handler: if this reset is an SDI
	 * debug (crash) reset, branch to sysdbg_entry_handler,
	 * which does not return. The caller saves LR, and sets up
	 * a stack if the chipset's sysdbg_reset_check() needs one.
	 * -----------------------------------------------------
	 */
	.macro qti_sysdbg_reset_hook
#if defined(QTI_SDI_BUILD) && QTI_SDI_BUILD
	bl	sysdbg_reset_check
	cbz	x0, 1f
	b	sysdbg_entry_handler
1:
#endif
	.endm

#endif /* QTI_SYSDBG_MACROS_S */
