/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <asm_macros.S>

#include <platform_def.h>
#include <sysdbg_target_config.h>

	.globl	sysdbg_entry_handler

	/* ---------------------------------------------------------------
	 * void sysdbg_entry_handler(void)
	 * SDI crash path entry, taken from plat_reset_handler when
	 * sysdbg_reset_check() reports a debug reset. Each core switches to
	 * its own slice of sysdbg_stack and runs pass 1. Core 0 triggers the
	 * reset to the next pass; the other cores wait for it. Does not
	 * return.
	 * ---------------------------------------------------------------
	 */
func sysdbg_entry_handler
	clrex

	bl	plat_my_core_pos
	mov	x1, #SYSDBG_STACK_SIZE_PER_CPU
	mul	x0, x0, x1

	adr_l	x1, sysdbg_stack
	sub	x1, x1, x0
	mov	sp, x1

	bl	system_debug_reset_entry
1:
	wfi
	b	1b
endfunc sysdbg_entry_handler

	.section .bss.sysdbg_stacks, "aw", %nobits
	.p2align 7
sysdbg_stack_space:
	.space	(SYSDBG_STACK_SIZE_PER_CPU * PLATFORM_CORE_COUNT)
sysdbg_stack:
