/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <stddef.h>
#include <stdint.h>

#include <drivers/qti/pcu/pcu.h>
#include <lib/mmio.h>

#include "pcu_hwio.h"

#define SAW_SPM_CMDS_PER_WORD	4U

/* APC0 power-collapse sequence, matching the Shikra PCU configuration. */
static const uint8_t apc0_spm_sequence[] = {
	0x42U, /* De-assert AUX clock on request. */
	0x52U, /* De-assert AHB clock on request. */
	0x11U, /* PMIC_DATA_1: PMIC voltage shutdown. */
	0x04U, /* Assert l3_apc_rail_dn_ack. */
	0x07U, /* Sleep with RPM handshake. */
	0x01U, /* PMIC_DATA_0: PMIC voltage on. */
	0x42U, /* Assert AUX clock on request. */
	0x52U, /* Assert AHB clock on request. */
	0x04U, /* De-assert l3_apc_rail_dn_ack. */
	0x0fU, /* End of program. */
};

void saw_spm_sequence_init(void)
{
	size_t i;

	/* Clear the full sequencer memory before loading the program. */
	for (i = 0U; i < SAW_SPM_SEQ_MEM_WORD_COUNT; i++) {
		mmio_write_32(SAW_SPM_SEQ_MEM_BASE + (uint32_t)(4U * i), 0U);
	}

	/* Pack four byte-sized opcodes into each 32-bit sequencer word. */
	for (i = 0U; i < sizeof(apc0_spm_sequence);
	     i += SAW_SPM_CMDS_PER_WORD) {
		uint32_t word = 0U;
		size_t byte_idx;

		for (byte_idx = 0U; byte_idx < SAW_SPM_CMDS_PER_WORD;
		     byte_idx++) {
			if ((i + byte_idx) < sizeof(apc0_spm_sequence)) {
				word |= (uint32_t)apc0_spm_sequence[i + byte_idx] <<
					(8U * byte_idx);
			}
		}

		mmio_write_32(SAW_SPM_SEQ_MEM_BASE +
			      (uint32_t)(4U * (i / SAW_SPM_CMDS_PER_WORD)), word);
	}
}
