/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef QTI_RSC_INTERNAL_H
#define QTI_RSC_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <drivers/qti/rsc/rsc.h>

struct rsc_branch {
	uint8_t index;
	uint16_t address;
};

struct rsc_mode {
	uint8_t id;
	uint16_t start_addr;
	const uint16_t *commands;
	size_t command_count;
	const struct rsc_branch *branches;
	size_t branch_count;
};

struct rsc_instance {
	const char *name;
	uintptr_t base;
	const struct rsc_mode *modes;
	size_t mode_count;
	uint8_t hidden_tcs_owner;
	bool initialized;
};

struct rsc_instance *rsc_target_get_instances(size_t *count);

#endif /* QTI_RSC_INTERNAL_H */
