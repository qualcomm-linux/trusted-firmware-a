/*===========================================================================
  Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
  All rights reserved.
  Confidential and Proprietary - Qualcomm Technologies, Inc.
===========================================================================*/

#ifndef TME_INTERFACES_H_INCLUDED
#define TME_INTERFACES_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Buffer layout used by all functions below
 * -----------------------------------------
 * Both request and response buffers are "framed": the first
 * sizeof(tmecom_msg_hdr_t) bytes are the TMECom message header, followed by
 * the CBOR payload.
 *
 * The header in the request buffer is reserved space only; its contents are
 * ignored and left untouched, because the transport layer builds the header
 * it sends from the payload.  The header at the start of a response is filled
 * in for the caller's convenience (version, transaction id and the CRC of the
 * payload); the transport layer has already verified the real one.
 */

/*
 * tme_passthrough() - forward a pre-encoded (CBOR) request to
 * TME and return the raw response.
 *
 * The request buffer contains a complete TMECom request (header space plus
 * CBOR payload); no CBOR serialization is performed here.
 * A hard-coded communication timeout is applied internally; callers do not
 * supply or influence the timeout value.
 *
 * @param [in]     req_buf       Pointer to the pre-encoded request buffer.
 * @param [in]     req_size      Size of the complete request buffer in bytes.
 * @param [out]    rsp_buf       Pointer to the response buffer.
 * @param [in/out] rsp_buf_size  On input: size of the response buffer in
 *                               bytes.  On output: size of the complete
 *                               response (header plus payload) in bytes, or
 *                               the size required if E_DATA_TOO_LARGE.
 *
 * @return 0 on success, error code otherwise.
 */
int tme_passthrough(void *req_buf,
		   size_t      req_size,
		   void       *rsp_buf,
		   size_t     *rsp_buf_size);

/*
 * tme_passthrough_cmd() - asynchronously forward a pre-encoded (CBOR)
 * request to TME. The request must reserve space for the header; see the
 * buffer layout above.
 *
 * Returns as soon as the request has been handed to the transport; does not
 * wait for TME to finish processing it. The TME CPU processes one request
 * at a time and does not support queuing, so only one request -- submitted
 * via this function or tme_passthrough() -- may be outstanding at a time.
 *
 * Use tme_passthrough_await() with the returned handle to poll for the
 * response.
 *
 * @param [in]  req_buf  Pointer to the pre-encoded request buffer.
 * @param [in]  req_size Size of the complete request buffer in bytes.
 * @param [out] handle   Opaque handle identifying this request, to be
 *                       passed to tme_passthrough_await().
 *
 * @return 0 and *handle set if the request was submitted.
 *         E_AGAIN if TME is currently processing another request; the
 *         caller should retry later.
 *         Other error code on failure to submit the request.
 */
int tme_passthrough_cmd(void *req_buf, size_t req_size, uint32_t *handle);

/*
 * tme_passthrough_await() - poll, without blocking, for the response to a
 * request previously submitted via tme_passthrough_cmd().
 *
 * @param [in]     handle        Handle returned by tme_passthrough_cmd().
 * @param [out]    rsp_buf       Pointer to the response buffer.
 * @param [in/out] rsp_buf_size  On input: capacity of rsp_buf in bytes.
 *                               On output: actual response size in bytes
 *                               (or the size required if E_DATA_TOO_LARGE).
 * The response includes the complete tmecom message header.
 *
 * @return 0 and response copied into rsp_buf if TME has finished
 *         processing the request.
 *         E_IN_PROGRESS if TME is still processing the request; call again
 *         later.
 *         Other error code if handle is invalid/stale.
 */
int tme_passthrough_await(uint32_t handle, void *rsp_buf, size_t *rsp_buf_size);


#endif /* TME_INTERFACES_H_INCLUDED */
