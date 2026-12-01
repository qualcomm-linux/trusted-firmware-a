/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * XPU service of the QTI TEE LSP.
 *
 * ASSIGN deserializes src/dst VM lists from the shared page and calls
 * qti_accesscontrol_mem_assign(). Both protect and release use this same
 * command; OP-TEE controls the direction by swapping src and dst.
 */

#include <stddef.h>
#include <stdint.h>

#include <smccc_helpers.h>

#include <drivers/qti/accesscontrol/accesscontrol.h>
#include <xpu_common.h>
#include <vmidmt.h>

#include "qti_el3_spmc_tee_lsp.h"
#include "qti_xpu_ffa_handler.h"

/* Index in rsp_regs[] for the return status (-> x6 of RESP2) */
#define XPU_FFA_RSP_STATUS	0U

/* Wire-format header at the start of the shared-page payload */
struct xpu_assign_hdr {
	uint32_t src_count;
	uint32_t dst_count;
};

/* ------------------------------------------------------------------ */
/* ASSIGN handler                                                      */
/* ------------------------------------------------------------------ */

/*
 * xpu_cmd_assign - handle XPU_FFA_CMD_ASSIGN
 * @handle:   SMC handle (used to read x7/x8 GP regs for mem_addr/mem_size)
 * @buf:      pointer to the shared-page payload (xpu_assign_hdr + VM lists)
 * @buf_size: total size of the shared page in bytes
 * @in_size:  number of valid input bytes written by the caller into @buf
 * @rsp_regs: output registers; rsp_regs[XPU_FFA_RSP_STATUS] receives the
 *            accesscontrol return code
 */
static uint64_t xpu_cmd_assign(void *handle, void *buf, size_t buf_size,
				size_t in_size, uint64_t *rsp_regs)
{
	uintptr_t mem_addr = (uintptr_t)SMC_GET_GP(handle, CTX_GPREG_X7);
	size_t    mem_size = (size_t)   SMC_GET_GP(handle, CTX_GPREG_X8);
	const struct xpu_assign_hdr *hdr;

	if (buf == NULL)
		return FFA_LSP_ST_INVALID_PARAM;

	hdr = buf;
	const uint32_t *src_vms = NULL;
	const qti_accesscontrol_perm_t *dst_vms = NULL;
	qti_accesscontrol_mem_t mem = { .mem_addr = mem_addr,
					.mem_size  = mem_size };
	uint32_t src_count = 0U;
	uint32_t dst_count = 0U;
	size_t expected = 0U;
	uint64_t rc = 0U;

	if (in_size < sizeof(*hdr))
		return FFA_LSP_ST_INVALID_PARAM;

	src_count = hdr->src_count;
	dst_count = hdr->dst_count;

	expected = sizeof(*hdr)
		   + (size_t)src_count * sizeof(uint32_t)
		   + (size_t)dst_count * sizeof(qti_accesscontrol_perm_t);

	if (in_size < expected || expected > buf_size)
		return FFA_LSP_ST_INVALID_PARAM;

	src_vms = (const uint32_t *)(hdr + 1);
	dst_vms = (const qti_accesscontrol_perm_t *)(src_vms + src_count);

	rc = qti_accesscontrol_mem_assign(&mem, 1U,
					  src_vms, src_count,
					  dst_vms, dst_count);
	rsp_regs[XPU_FFA_RSP_STATUS] = rc;

	return FFA_LSP_ST_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Top-level dispatcher                                                */
/* ------------------------------------------------------------------ */

uint64_t xpu_ffa_handler(void *handle, void *buf, size_t buf_size,
			 size_t in_size, size_t *out_size, uint64_t *rsp_regs)
{
	const uint64_t cmd = SMC_GET_GP(handle, CTX_GPREG_X6);

	*out_size = 0U;

	switch (cmd) {
	case XPU_FFA_CMD_ASSIGN:
		return xpu_cmd_assign(handle, buf, buf_size, in_size, rsp_regs);
	default:
		return FFA_LSP_ST_NOT_SUPPORTED;
	}
}
