/*
 * Copyright (c) 2026 Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef NCC_SYSTEM_PM_H
#define NCC_SYSTEM_PM_H

#include <stdbool.h>
#include <stdint.h>

/* SS3 capabilities: PDC mode is 1 + bits[1:0]; bit 2 selects LLCC off. */
#define NCC_SS3_CX_OFF		(1U << 0U)
#define NCC_SS3_AOSS_SLEEP	(1U << 1U)
#define NCC_SS3_LLCC_OFF		(1U << 2U)
#define NCC_SS3_CAP_MASK		(NCC_SS3_CX_OFF | NCC_SS3_AOSS_SLEEP | \
				 NCC_SS3_LLCC_OFF)

/* Translate the HLOS system byte and coordinate independent SS3 choices. */
uint8_t ncc_system_lpm_state(uint8_t state_id);
uint8_t ncc_system_lpm_coordinate(const uint8_t *states, unsigned int count);

/* Initialize after APSS RSC setup. False leaves SS1 available, but not SS3. */
bool ncc_system_lpm_init(void);

/* Runtime calls require ncc_pm_lock; exit is safe even if entry was skipped. */
bool ncc_system_lpm_enter(uint8_t state, uint64_t wakeup);
void ncc_system_lpm_exit(void);

#endif /* NCC_SYSTEM_PM_H */
