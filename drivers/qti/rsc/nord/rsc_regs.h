/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Nord APSS RSC sequence registers. Offsets are from the downstream Nord
 * RSC register description; only registers used by the static sequence path
 * are defined here.
 */

#ifndef QTI_NORD_RSC_REGS_H
#define QTI_NORD_RSC_REGS_H

#include <lib/utils_def.h>

#define NORD_APSS_RSC_BASE			0x18900000U

#define RSC_PARAM_CONFIG_DRV0_OFF		0x008U
#define RSC_PARAM_CONFIG_NUM_SEQ_WORDS_MASK	0x00ff0000U
#define RSC_PARAM_CONFIG_NUM_SEQ_WORDS_SHIFT	16U

#define RSC_HIDDEN_TCS_CTRL_DRV0_OFF		0x01cU
#define RSC_HIDDEN_TCS_OWNER_MASK		0x3U

#define RSC_SEQ_OVERRIDE_START_ADDR_DRV0_OFF	0x400U
#define RSC_SEQ_BUSY_DRV0_OFF			0x404U
#define RSC_SEQ_BUSY_MASK			BIT(0)
#define RSC_SEQ_OVERRIDE_VALID_MASK		BIT(31)
#define RSC_SEQ_OVERRIDE_ADDR_MASK		0x3ffU

#define RSC_SEQ_CFG_BR_ADDR_DRV0_OFF		0x4bcU
#define RSC_SEQ_CFG_BR_ADDR_STRIDE		4U
#define RSC_SEQ_CFG_BR_ADDR_MASK		0x3ffU
#define RSC_SEQ_CFG_BR_ADDR_COUNT		4U

#define RSC_SEQ_MEM_DRV0_OFF			0x550U
#define RSC_SEQ_MEM_STRIDE			4U
#define RSC_SEQ_MEM_MAX_WORDS			128U
#define RSC_EXTENDED_CMDS_PER_WORD		2U

#define RSC_REG(base, off)	((uintptr_t)(base) + (uintptr_t)(off))

#endif /* QTI_NORD_RSC_REGS_H */
