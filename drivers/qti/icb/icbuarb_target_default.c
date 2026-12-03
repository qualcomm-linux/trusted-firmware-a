/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Default ICB micro-arbiter target back-end.
 *
 * Provides icbuarb_target_init() as required by the common ICB
 * micro-arbiter driver (icbuarb.c). Used by chipsets that have no
 * target-specific initialisation to perform; a chipset that needs one
 * provides its own drivers/qti/icb/<CHIPSET>/icbuarb_target.c instead.
 */

#include "icbuarbi.h"

bool icbuarb_target_init(struct icb_info *icb_info_ptr)
{
	(void)icb_info_ptr;
	return true;
}
