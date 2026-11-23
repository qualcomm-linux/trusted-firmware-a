/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */
#ifndef PLATFORM_DEF_H
#define PLATFORM_DEF_H

#include <shikra_def.h>
#include <cpuss_regs.h>

#define MAX_XLAT_TABLES			12

#define MAX_XLAT_TABLES			12

/*
 * Maximum BL31 size is 0xFF000 (1020 KB)
 *
 * 0xA13F_F000 - 0xA140_0000 (4 KB) is reserved for FF-A communication
 * between secure OS and QTI TEE LSP.
 */

#define BL31_BASE			0xA1300000
#define BL31_SIZE			0x000C8000	/* 800KB */
#define BL31_LIMIT			(BL31_BASE + BL31_SIZE)

#if SPMC_AT_EL3

/*
 * Number of Secure Partitions supported.
 * SPMC at EL3, uses this count to configure the maximum number of supported
 * secure partitions.
 */
#define SECURE_PARTITION_COUNT		1

/*
 * Number of Normal World Partitions supported.
 * SPMC at EL3, uses this count to configure the maximum number of supported
 * NWd partitions.
 */
#define NS_PARTITION_COUNT		1

/*
 * Number of Logical Partitions supported.
 * SPMC at EL3, uses this count to configure the maximum number of supported
 * logical partitions.
 */
#define MAX_EL3_LP_DESCS_COUNT		1

/*
 * Secure memory region reserved for the SPMC to store transaction
 * descriptors while memory is shared/lent between OP-TEE and TF-A.
 */
#define PLAT_SPMC_SHMEM_DATASTORE_SIZE	(4 * 1024)

#endif /* SPMC_AT_EL3 */

#endif /* PLATFORM_DEF_H */
