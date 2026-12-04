/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef SHIKRA_PLAT_LD_S
#define SHIKRA_PLAT_LD_S

#include <platform_def.h>

/*
 * EL3 sections that must remain resident in IMEM (warm-reset path, SDI).
 * LMA == VMA (>IMEM AT>IMEM): BL2 loads BL31 directly into IMEM; no copy loop.
 * All objects added to .text_imem must be co-located here: AArch64 PC-relative
 * branch instructions have limited reach and cannot span to DDR.
 */
MEMORY {
	IMEM (rwx) : ORIGIN = PLAT_BL31_IMEM_BASE,
	             LENGTH = PLAT_TFA_IMEM_CODE_DATA_SIZE
}

SECTIONS
{
	.text_imem PLAT_BL31_IMEM_BASE : {
		__BL31_IMEM_TEXT_START__ = .;
		KEEP(*bl31_entrypoint.o(.text.asm.bl31_entrypoint))
		KEEP(*bl31_entrypoint.o(.text.asm.bl31_warm_entrypoint))
		KEEP(*runtime_exceptions.o(.vectors))
		KEEP(*runtime_exceptions.o(.text.asm.imp_def_el3_handler))
		KEEP(*bruin_helpers.o(.text.asm.plat_reset_handler))
		/* KEEP(*sdi*.o(.text.asm.*)) */
		. = ALIGN(PAGE_SIZE);
		__BL31_IMEM_TEXT_END__ = .;
		ASSERT(__BL31_IMEM_TEXT_END__ <= (PLAT_BL31_IMEM_BASE + PLAT_TFA_IMEM_CODE_DATA_SIZE),
		       ".text_imem exceeds PLAT_TFA_IMEM_CODE_DATA_SIZE");
	} >IMEM AT>IMEM

	.data_imem ALIGN(PAGE_SIZE) : {
		__BL31_IMEM_DATA_START__ = .;
		KEEP(*(.data_imem))
		. = ALIGN(PAGE_SIZE);
		__BL31_IMEM_DATA_END__ = .;
		ASSERT(__BL31_IMEM_DATA_END__ <= (PLAT_BL31_IMEM_BASE + PLAT_TFA_IMEM_CODE_DATA_SIZE),
		       ".data_imem exceeds PLAT_TFA_IMEM_CODE_DATA_SIZE");
	} >IMEM AT>IMEM

	/* NOLOAD: zeroed by platform before IMEM code runs; not in the binary. */
	.bss_imem (NOLOAD) : ALIGN(PAGE_SIZE) {
		__BL31_IMEM_BSS_START__ = .;
		KEEP(*(.bss_imem))
		. = ALIGN(PAGE_SIZE);
		__BL31_IMEM_BSS_END__ = .;
		ASSERT(__BL31_IMEM_BSS_END__ <= (PLAT_BL31_IMEM_BASE + PLAT_TFA_IMEM_CODE_DATA_SIZE),
		       ".bss_imem exceeds PLAT_TFA_IMEM_CODE_DATA_SIZE");
	} >IMEM AT>IMEM
}

#endif /* SHIKRA_PLAT_LD_S */
