/*
 * Copyright (c) 2026, Qualcomm Innovation Center, Inc. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <stdbool.h>
#include <stdint.h>

#include <common/debug.h>
#include <drivers/qti/sysdbg/sysdbg_crumbs.h>
#include <drivers/qti/sysdbg/sysdbg_log.h>
#include <drivers/qti/sysdbg/sysdbg_reset.h>
#include <lib/mmio.h>

static sysdbg_buffer_type sysdbg_log_buffer;

void sysdbg_log_init(void)
{
	static bool init;

	if (!init) {
		sysdbg_log_buffer.index = 0U;
		sysdbg_log_buffer.register_config = NULL;

		/* Publish the log for the dump parsers */
		mmio_write_64(sysdbg_get_shared_imem_base() + SYSDBG_LOGBUFPTR_OFFSET,
			      (uint64_t)(uintptr_t)&sysdbg_log_buffer);
		init = true;
	}

	INFO("SDI: Logging initialized (buffer at %p)\n",
	     (void *)&sysdbg_log_buffer);
}

/*
 * Not locked: the pass 1 events are logged by core 0 only, and the cold boot
 * runs on a single core.
 */
void sysdbg_log_event_id4(sysdbg_event_type id, uint64_t arg1, uint64_t arg2,
			  uint64_t arg3)
{
	uint32_t entry = sysdbg_log_buffer.index;

	if (entry >= SYSDBG_LOG_SIZE) {
		entry = 0U;
	}

	sysdbg_log_buffer.buffer[entry].id = id;
	sysdbg_log_buffer.buffer[entry].arg1 = arg1;
	sysdbg_log_buffer.buffer[entry].arg2 = arg2;
	sysdbg_log_buffer.buffer[entry].arg3 = arg3;

	sysdbg_log_buffer.index = (entry + 1U) % SYSDBG_LOG_SIZE;
}
