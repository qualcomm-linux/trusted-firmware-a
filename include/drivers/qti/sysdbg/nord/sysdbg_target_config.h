/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef SYSDBG_TARGET_CONFIG_H
#define SYSDBG_TARGET_CONFIG_H

/* Shared IMEM used for the SDI cookies: the start of SYSTEM_IMEM on Nord */
#define SYSTEM_SHAREDIMEM_BASE		0x14680000

/* Per-core stack used on the crash path, see sysdbg_entry.S */
#define SYSDBG_STACK_SIZE_PER_CPU	0x200

#endif /* SYSDBG_TARGET_CONFIG_H */
