/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef SYSDBG_TARGET_CONFIG_H
#define SYSDBG_TARGET_CONFIG_H

/* Shared IMEM used for the SDI cookies: the start of SYSTEM_IMEM on Nord */
#define SYSTEM_SHAREDIMEM_BASE		0x14680000
/* Size of SYSTEM_IMEM; dump buffers must not overlap it */
#define SYSDBG_IMEM_SIZE		0x59000

/* Minimum size of the dump buffers, per dump table entry */
#define CPU_BUF_MIN_SIZE		0x800
#define CACHE_L1_BUF_MIN_SIZE		0x8000
#define TLB_L1_BUF_MIN_SIZE		0x300
#define SCANDUMP_BUF_MIN_SIZE		0x10000
#define RPMHDUMP_BUF_MIN_SIZE		0x400000
#define BUF_MIN_SIZE			0x200

/* Per-core stack used on the crash path, see sysdbg_entry.S */
#define SYSDBG_STACK_SIZE_PER_CPU	0x200

#endif /* SYSDBG_TARGET_CONFIG_H */
