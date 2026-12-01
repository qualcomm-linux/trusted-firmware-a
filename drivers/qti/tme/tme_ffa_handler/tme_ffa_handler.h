/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef TME_FFA_HANDLER_H
#define TME_FFA_HANDLER_H

#include <stddef.h>
#include <stdint.h>

/*
 * TME service of the logical partition
 *
 * OP-TEE reaches the TME through two commands, which map one to one onto the
 * TME passthrough API. The bytes of the TME messages (CBOR) are in the shared
 * page of the LSP and are handed to and received from the
 * passthrough API in place. The LSP keeps x4 and x5 for its framing: x5 is the
 * size of the buffer in the shared page, in the request and in the response
 * (see qti_el3_spmc_tee_lsp.h). The registers of the service are x6..x17,
 * the command is in x6.
 *
 *   SEND_REQ (tme_passthrough_cmd())
 *     in : x5 = length in bytes of the request in the shared page
 *          x6 = TME_FFA_CMD_SEND_REQ
 *     out: x4 = status of the LSP (FFA_LSP_ST_*)
 *          x5 = 0, nothing is written to the shared page
 *          x6 = status of the service: 0 if the TME accepted the request,
 *               E_AGAIN if it is busy, another IxErrnoType otherwise
 *          x7 = transaction ID for AWAIT_RESP, valid if x6 is 0
 *
 *   AWAIT_RESP (tme_passthrough_await())
 *     in : x6 = TME_FFA_CMD_AWAIT_RESP
 *          x7 = transaction ID returned by SEND_REQ
 *          x8 = length in bytes of the response buffer, the shared page or
 *               less
 *     out: x4 = status of the LSP (FFA_LSP_ST_*)
 *          x5 = length in bytes of the response that tme_passthrough_await()
 *               wrote in the shared page, 0 unless the response is there
 *          x6 = status of the service: 0 if the response is there,
 *               E_IN_PROGRESS if the TME has not answered yet, another
 *               IxErrnoType otherwise
 *
 * Status of the service. 0 is success, any other value is an IxErrnoType (see
 * tmecom_errno.h). The passthrough API returns it negated (-E_AGAIN), the
 * service hands it out as a positive number, without translating it:
 *
 *   E_AGAIN            the TME is busy: SEND_REQ again later
 *   E_IN_PROGRESS      the TME has not answered yet: AWAIT_RESP again later
 *   E_INVALID_ARG      bad argument, unknown or stale transaction ID
 *   E_DATA_TOO_LARGE   the request is above the limit, or the response is
 *                      above the buffer
 *   E_BAD_DATA         bad version, CRC or transaction ID of the response
 *   E_NO_DEV           no link to the TME
 *   E_TIMER_EXP        the connection to the TME timed out
 *   E_FAILURE          any other failure
 *
 * The client has to use the values of tmecom_errno.h: its retry logic depends
 * on E_AGAIN and E_IN_PROGRESS.
 *
 * UUID of the TME service: 4dd829e1-7cf3-4dcf-9ecc-bda410aa53e1. Its 16 bytes
 * in the order of the text form are read as two little-endian 64-bit numbers.
 */
#define TME_FFA_UUID_X2			0xcf4df37ce129d84dULL
#define TME_FFA_UUID_X3			0xe153aa10a4bdcc9eULL

/* Commands (REQ2 x6). */
#define TME_FFA_CMD_SEND_REQ		0x1
#define TME_FFA_CMD_AWAIT_RESP		0x2

/*
 * Handler of the TME service, to be listed in the services of the LSP. Same
 * prototype as lsp_service_handler_t.
 */
uint64_t tme_ffa_handler(void *handle, void *buf, size_t buf_size,
			 size_t in_size, size_t *out_size, uint64_t *rsp_regs);

#endif /* TME_FFA_HANDLER_H */
