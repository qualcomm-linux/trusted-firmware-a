/*===========================================================================
  Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
  All rights reserved.
  Confidential and Proprietary - Qualcomm Technologies, Inc.
===========================================================================*/

/*
 * Thin framing layer over tmecom.  tmecom exchanges message payloads only;
 * the tme_passthrough*() API takes and returns framed buffers (header +
 * payload, see tme_interfaces.h).  This file only strips and re-creates the
 * header area and opens the channel on first use -- the remaining argument
 * validation and all size limits are enforced by tmecom.
 */

#include <stddef.h>
#include <stdint.h>

#include <tmecom_errno.h>

#include <tmecom.h>
#include <tmecom_crc.h>
#include <tmecom_tfa.h>

#include "tme_interfaces.h"

#define TME_CHANNEL_NAME		"tme-qmp"

/*
 * Responses from the TME SS can be slow depending on the requested operation.
 * Failure to return within the allotted time period is considered terminal
 * as the TME-FW has become unresponsive.
 */
#define TME_RESPONSE_TIMEOUT_MS		(10U * 1000U)

/* Transaction id reported in the response header of tme_passthrough(). */
#define TME_SYNC_RSP_TXN_ID		1U

#define TME_HDR_SIZE			sizeof(tmecom_msg_hdr_t)

/*
 * Fill in the header at the start of a framed response buffer.  This is for
 * callers of this API only; tmecom has already verified the real header.
 */
static void tme_fill_rsp_hdr(void *rsp_buf, uint32_t txn_id, size_t payload_size)
{
	tmecom_msg_hdr_t *hdr = (tmecom_msg_hdr_t *)rsp_buf;

	hdr->version = (uint16_t)TMECOM_VERSION(TMECOM_VERSION_MAJOR,
						TMECOM_VERSION_MINOR);
	hdr->txn_id = txn_id;
	hdr->crc = tme_calculate_crc16((const uint8_t *)rsp_buf + TME_HDR_SIZE,
				       payload_size);
}

int tme_passthrough(void *req_buf,
		   size_t      req_size,
		   void       *rsp_buf,
		   size_t     *rsp_buf_size)
{
	size_t payload_size;
	int    ret = -E_INVALID_ARG;

	do {
		if ((req_buf == NULL) || (req_size <= TME_HDR_SIZE) ||
		    (rsp_buf == NULL) || (rsp_buf_size == NULL) ||
		    (*rsp_buf_size < TME_HDR_SIZE)) {
			break;
		}

		ret = tmecom_init(TME_CHANNEL_NAME);
		if (ret != 0) {
			break;
		}

		payload_size = *rsp_buf_size - TME_HDR_SIZE;
		ret = tmecom_send_recv((const uint8_t *)req_buf + TME_HDR_SIZE,
				       req_size - TME_HDR_SIZE,
				       (uint8_t *)rsp_buf + TME_HDR_SIZE,
				       &payload_size,
				       TME_RESPONSE_TIMEOUT_MS);
		if (ret == 0) {
			tme_fill_rsp_hdr(rsp_buf, TME_SYNC_RSP_TXN_ID,
					 payload_size);
			*rsp_buf_size = TME_HDR_SIZE + payload_size;
		} else if (ret == -E_DATA_TOO_LARGE) {
			*rsp_buf_size = TME_HDR_SIZE + payload_size;
		}
	} while (0);

	return ret;
}

int tme_passthrough_cmd(void *req_buf, size_t req_size, uint32_t *handle)
{
	int ret = -E_INVALID_ARG;

	do {
		if ((req_buf == NULL) || (req_size <= TME_HDR_SIZE) ||
		    (handle == NULL)) {
			break;
		}

		ret = tmecom_init(TME_CHANNEL_NAME);
		if (ret != 0) {
			break;
		}

		ret = tmecom_send((const uint8_t *)req_buf + TME_HDR_SIZE,
				  req_size - TME_HDR_SIZE, handle);
	} while (0);

	return ret;
}

int tme_passthrough_await(uint32_t handle, void *rsp_buf, size_t *rsp_buf_size)
{
	size_t payload_size;
	int    ret = -E_INVALID_ARG;

	do {
		if ((rsp_buf == NULL) || (rsp_buf_size == NULL) ||
		    (*rsp_buf_size < TME_HDR_SIZE)) {
			break;
		}

		ret = tmecom_init(TME_CHANNEL_NAME);
		if (ret != 0) {
			break;
		}

		payload_size = *rsp_buf_size - TME_HDR_SIZE;
		ret = tmecom_recv(handle,
				  (uint8_t *)rsp_buf + TME_HDR_SIZE,
				  &payload_size);
		if (ret == 0) {
			tme_fill_rsp_hdr(rsp_buf, handle, payload_size);
			*rsp_buf_size = TME_HDR_SIZE + payload_size;
		} else if (ret == -E_DATA_TOO_LARGE) {
			*rsp_buf_size = TME_HDR_SIZE + payload_size;
		}
	} while (0);

	return ret;
}
