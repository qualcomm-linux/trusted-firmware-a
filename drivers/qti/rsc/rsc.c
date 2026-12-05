/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Static RSC sequence support needed by the Nord APSS low-power path.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <common/debug.h>
#include <drivers/qti/rsc/rsc.h>
#include <lib/mmio.h>

#include "nord/rsc_regs.h"
#include "rsc_internal.h"

static struct rsc_instance *rsc_instances;
static size_t rsc_instance_count;
static bool rsc_driver_ready;

static bool rsc_is_valid_handle(rsc_handle handle)
{
	size_t i;

	if (!rsc_driver_ready || (handle == NULL)) {
		return false;
	}

	for (i = 0U; i < rsc_instance_count; i++) {
		if (handle == &rsc_instances[i]) {
			return true;
		}
	}

	return false;
}

void rsc_driver_init(void)
{
	if (rsc_driver_ready) {
		return;
	}

	rsc_instances = rsc_target_get_instances(&rsc_instance_count);
	if ((rsc_instances == NULL) || (rsc_instance_count == 0U)) {
		ERROR("RSC: target has no configured instances\n");
		return;
	}

	rsc_driver_ready = true;
}

uint32_t rsc_get_count(const char *entity)
{
	size_t i;
	uint32_t count = 0U;

	if (!rsc_driver_ready || (entity == NULL)) {
		return 0U;
	}

	for (i = 0U; i < rsc_instance_count; i++) {
		if (strcmp(entity, rsc_instances[i].name) == 0) {
			count++;
		}
	}

	return count;
}

uint32_t rsc_get_handles(const char *entity, uint32_t count,
			 rsc_handle *handles)
{
	size_t i;
	uint32_t copied = 0U;

	if (!rsc_driver_ready || (entity == NULL) || (handles == NULL) ||
	    (count == 0U)) {
		return 0U;
	}

	for (i = 0U; (i < rsc_instance_count) && (copied < count); i++) {
		if (strcmp(entity, rsc_instances[i].name) == 0) {
			handles[copied++] = &rsc_instances[i];
		}
	}

	return copied;
}

static const struct rsc_mode *rsc_find_mode(const struct rsc_instance *inst,
						    uint8_t mode_id)
{
	size_t i;

	for (i = 0U; i < inst->mode_count; i++) {
		if (inst->modes[i].id == mode_id) {
			return &inst->modes[i];
		}
	}

	return NULL;
}

static bool rsc_program_sequence(struct rsc_instance *inst,
				 const struct rsc_mode *mode)
{
	uintptr_t config_reg = RSC_REG(inst->base,
				      RSC_PARAM_CONFIG_DRV0_OFF);
	uint32_t config = mmio_read_32(config_reg);
	uint32_t words = (config & RSC_PARAM_CONFIG_NUM_SEQ_WORDS_MASK) >>
			 RSC_PARAM_CONFIG_NUM_SEQ_WORDS_SHIFT;
	size_t max_commands = (size_t)words * RSC_EXTENDED_CMDS_PER_WORD;
	size_t i;

	if ((words == 0U) || (words > RSC_SEQ_MEM_MAX_WORDS) ||
	    (mode->command_count > max_commands)) {
		return false;
	}

	for (i = 0U; i < mode->command_count; i += RSC_EXTENDED_CMDS_PER_WORD) {
		uint32_t value = mode->commands[i];
		uintptr_t reg = RSC_REG(inst->base, RSC_SEQ_MEM_DRV0_OFF +
					(i / RSC_EXTENDED_CMDS_PER_WORD) *
					RSC_SEQ_MEM_STRIDE);

		if ((i + 1U) < mode->command_count) {
			value |= (uint32_t)mode->commands[i + 1U] << 16U;
		}
		mmio_write_32(reg, value);
	}

	for (i = 0U; i < mode->branch_count; i++) {
		const struct rsc_branch *branch = &mode->branches[i];
		uintptr_t reg;

		if ((branch->index >= RSC_SEQ_CFG_BR_ADDR_COUNT) ||
		    (branch->address > RSC_SEQ_CFG_BR_ADDR_MASK)) {
			return false;
		}

		reg = RSC_REG(inst->base, RSC_SEQ_CFG_BR_ADDR_DRV0_OFF +
			      (uintptr_t)branch->index *
			      RSC_SEQ_CFG_BR_ADDR_STRIDE);
		mmio_write_32(reg, branch->address);
	}

	mmio_clrsetbits_32(RSC_REG(inst->base, RSC_HIDDEN_TCS_CTRL_DRV0_OFF),
			   RSC_HIDDEN_TCS_OWNER_MASK,
			   inst->hidden_tcs_owner &
			   RSC_HIDDEN_TCS_OWNER_MASK);

	return true;
}

rsc_result_t rsc_instance_init(rsc_handle handle)
{
	const struct rsc_mode *mode;
	uint32_t busy;

	if (!rsc_is_valid_handle(handle)) {
		return RSC_INVALID_HANDLE;
	}
	if ((handle->modes == NULL) || (handle->mode_count == 0U)) {
		return RSC_INVALID_PARAM;
	}

	busy = mmio_read_32(RSC_REG(handle->base, RSC_SEQ_BUSY_DRV0_OFF));
	if ((busy & RSC_SEQ_BUSY_MASK) != 0U) {
		WARN("RSC: refusing to reprogram a busy APSS sequencer\n");
		return RSC_ERROR;
	}

	mode = &handle->modes[0];
	if (!rsc_program_sequence(handle, mode)) {
		ERROR("RSC: invalid or oversized APSS sequence configuration\n");
		return RSC_NO_SEQ_MEMORY;
	}

	handle->initialized = true;
	INFO("RSC: APSS sequence initialized (%zu commands)\n",
	     mode->command_count);

	return RSC_SUCCESS;
}

rsc_result_t rsc_set_low_power_mode(rsc_handle handle, uint8_t mode_id)
{
	const struct rsc_mode *mode;
	uintptr_t reg;
	uint32_t value;
	size_t i;

	if (!rsc_is_valid_handle(handle)) {
		return RSC_INVALID_HANDLE;
	}
	if (!handle->initialized) {
		return RSC_INVALID_HANDLE;
	}

	mode = rsc_find_mode(handle, mode_id);
	if ((mode == NULL) ||
	    (mode->start_addr > RSC_SEQ_OVERRIDE_ADDR_MASK)) {
		return RSC_INVALID_PARAM;
	}

	if ((mmio_read_32(RSC_REG(handle->base, RSC_SEQ_BUSY_DRV0_OFF)) &
	     RSC_SEQ_BUSY_MASK) != 0U) {
		return RSC_ERROR;
	}

	for (i = 0U; i < mode->branch_count; i++) {
		const struct rsc_branch *branch = &mode->branches[i];
		reg = RSC_REG(handle->base, RSC_SEQ_CFG_BR_ADDR_DRV0_OFF +
			      (uintptr_t)branch->index *
			      RSC_SEQ_CFG_BR_ADDR_STRIDE);
		mmio_write_32(reg, branch->address);
	}

	reg = RSC_REG(handle->base, RSC_SEQ_OVERRIDE_START_ADDR_DRV0_OFF);
	value = mmio_read_32(reg);
	value &= ~(RSC_SEQ_OVERRIDE_VALID_MASK | RSC_SEQ_OVERRIDE_ADDR_MASK);
	value |= RSC_SEQ_OVERRIDE_VALID_MASK | mode->start_addr;
	mmio_write_32(reg, value);

	return RSC_SUCCESS;
}
