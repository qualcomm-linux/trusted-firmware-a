/*
 * Copyright (c) 2026 Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef PDC_RSC_H
#define PDC_RSC_H

#include <lib/utils_def.h>

/* RSC hidden-TCS layout shared by the Nord and LeMans PDC backends. */
#define PDC_RSC_TIMER_OWNER_OFF		U(0x1c)
#define PDC_RSC_TIMER_OWNER_MASK		U(0x3)
#define PDC_RSC_DRV_STRIDE		U(0x10000)
#define PDC_RSC_TIMER_HIGH_OFF		U(0x38)
#define PDC_RSC_TIMER_LOW_OFF		U(0x40)
#define PDC_RSC_SEQ_START_OFF		U(0x48)
#define PDC_RSC_SEQ_START_MASK		U(0xffff)
#define PDC_RSC_DATA_VALID		BIT(31)

#endif /* PDC_RSC_H */
