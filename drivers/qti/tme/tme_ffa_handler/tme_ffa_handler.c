/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * TME service of the FF-A LSP.
 *
 * The service is a thin layer over the TME passthrough API: SEND_REQ is
 * tme_passthrough_cmd() and AWAIT_RESP is tme_passthrough_await().
 */

#include <stddef.h>
#include <stdint.h>

#include <smccc_helpers.h>

#include "tme_ffa_handler.h"
#include "qti_el3_spmc_tee_lsp.h"
#include "tme_interfaces.h"

/* Index in rsp_regs[] of the results of the commands */
#define TME_FFA_RSP_STATUS		0	/* SEND_REQ and AWAIT_RESP */
#define TME_FFA_RSP_TXN			1	/* SEND_REQ */

static uint64_t tme_ffa_status(int ret)
{
	return (ret < 0) ? (0U - (unsigned int)ret) : (unsigned int)ret;
}

/*
 * SEND_REQ: hand the request, the first req_len bytes of buf, to the
 * passthrough API.
 */
static uint64_t tme_ffa_cmd_send(void *buf, size_t req_len,
				 uint64_t *rsp_regs)
{
	uint32_t txn = 0U;
	int ret;

	ret = tme_passthrough_cmd(buf, req_len, &txn);

	rsp_regs[TME_FFA_RSP_STATUS] = tme_ffa_status(ret);
	rsp_regs[TME_FFA_RSP_TXN] = txn;

	return FFA_LSP_ST_SUCCESS;
}

/*
 * AWAIT_RESP: one poll for the response of an earlier SEND_REQ, which the API
 * writes at the start of buf.
 */
static uint64_t tme_ffa_cmd_await(void *handle, void *buf, size_t buf_size,
				  size_t *out_size, uint64_t *rsp_regs)
{
	const uint64_t txn = SMC_GET_GP(handle, CTX_GPREG_X7);
	const uint64_t rsp_max_len = SMC_GET_GP(handle, CTX_GPREG_X8);
	uint64_t status = FFA_LSP_ST_SUCCESS;
	size_t rsp_size = (size_t)rsp_max_len;
	int ret;

	/* The transaction ID is 32 bit, the response has to fit the buffer. */
	if ((txn > UINT32_MAX) || (rsp_max_len > buf_size)) {
		return FFA_LSP_ST_INVALID_PARAM;
	}

	ret = tme_passthrough_await((uint32_t)txn, buf, &rsp_size);

	/*
	 * The size is only meaningful if the response was written, and then it
	 * cannot exceed the buffer. Do not hand out any other value.
	 */
	if (ret != 0) {
		rsp_size = 0U;
	} else if (rsp_size > rsp_max_len) {
		rsp_size = 0U;
		status = FFA_LSP_ST_FAILURE;
	}

	*out_size = rsp_size;
	rsp_regs[TME_FFA_RSP_STATUS] = tme_ffa_status(ret);

	return status;
}

uint64_t tme_ffa_handler(void *handle, void *buf, size_t buf_size,
			 size_t in_size, size_t *out_size, uint64_t *rsp_regs)
{
	const uint64_t tme_cmd = SMC_GET_GP(handle, CTX_GPREG_X6);

	switch (tme_cmd) {
	case TME_FFA_CMD_SEND_REQ:
		return tme_ffa_cmd_send(buf, in_size, rsp_regs);
	case TME_FFA_CMD_AWAIT_RESP:
		return tme_ffa_cmd_await(handle, buf, buf_size, out_size,
					 rsp_regs);
	default:
		return FFA_LSP_ST_NOT_SUPPORTED;
	}
}
