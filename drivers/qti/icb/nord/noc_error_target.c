/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Nord (SA8797P / NordAU) target back-end for the QTI NoC error handler.
 */

#include <stddef.h>
#include <string.h>

#include <lib/mmio.h>

#include "noc_error.h"
#include "noc_error_target.h"

void qti_noc_error_init_target(struct nocerr_info_type *noc_info_list,
			       uint32_t len,
			       struct nocerr_info_type_oem *noc_info_oem_list)
{
	uint32_t i;

	(void)noc_info_oem_list;

	/*
	 * >= v2.0 silicon leaves a stale NSINOC error pending from the PBL
	 * at boot. Clear it here, before the ISR below is enabled, so the
	 * leftover PBL fault isn't picked up as a live NoC error on the
	 * first read.
	 */
	if (chipinfo_get_chip_version() >= CHIPINFO_VERSION(2, 0)) {
		for (i = 0; i < len; i++) {
			if (strcmp(noc_info_list[i].name, "NSINOC") == 0) {
				mmio_write_32((uintptr_t)noc_info_list[i].base_addr +
					      noc_info_list[i].hw->err_clear_low, 0x1);
				break;
			}
		}
	}
}

bool qti_noc_error_handle_target(struct nocerr_info_type *noc_info,
				 struct nocerr_info_type_oem *noc_info_oem,
				 bool *delay_fatal)
{
	if (delay_fatal != NULL) {
		*delay_fatal = false;
	}

	if (noc_info == NULL || noc_info_oem == NULL) {
		return true;
	}

	return noc_info_oem->error_fatal;
}
