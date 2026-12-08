/*===========================================================================
  Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
  All rights reserved.
  Confidential and Proprietary - Qualcomm Technologies, Inc.
===========================================================================*/

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <cdefs.h>
#include <common/debug.h>
#include <drivers/delay_timer.h>
#include <tmecom_errno.h>
#include <lib/utils_def.h>

#include <drivers/qti/mbox/qti_mbox.h>

#include <tmecom.h>
#include <tmecom_crc.h>
#include <tmecom_tfa.h>

/* -------------------------------------------------------------------------
 * Transport constants
 * ---------------------------------------------------------------------- */

#define TMECOM_CONNECT_TIMEOUT_US	5000000U
/* Largest millisecond timeout that still fits in the uint32_t usec argument. */
#define TMECOM_MAX_TIMEOUT_MS		(0xFFFFFFFFU / 1000U)
#define TMECOM_INITIAL_TXN_ID		0x00000001U

#define TMECOM_MSG_HDR_SIZE		sizeof(tmecom_msg_hdr_t)

/*
 * Message CRC: tme_calculate_crc16()/tme_does_crc16_match() (tmecom_crc.c)
 * implement CRC-16/X-25
 * (reflected polynomial 0x8408, init 0xFFFF, final XOR 0xFFFF), matching the
 * TME firmware.  It is applied over the message *payload only* (excluding the
 * tmecom_msg_hdr_t).
 */

/* -------------------------------------------------------------------------
 * Transport state
 * ---------------------------------------------------------------------- */

static struct qti_mbox_chan	*g_chan;
static uint32_t			 g_txn_id;
static bool			 g_connected;
static size_t			 g_mtu;

/*
 * At most one transaction may be outstanding at a time (the remote does not
 * queue requests).  g_pending is set by tmecom_send() and cleared by
 * tmecom_recv() on any terminal outcome; g_pending_txn_id identifies it.
 */
static bool			 g_pending;
static uint32_t			 g_pending_txn_id;

static uint8_t g_send_buf[TMECOM_MAX_MSG_SIZE] __aligned(sizeof(uint32_t));
static uint8_t g_recv_buf[TMECOM_MAX_MSG_SIZE] __aligned(sizeof(uint32_t));

/* -------------------------------------------------------------------------
 * Transport helpers
 * ---------------------------------------------------------------------- */

static size_t tmecom_build_msg(const void *payload, size_t payload_size,
			       uint32_t txn_id)
{
	tmecom_msg_hdr_t *hdr;
	size_t msg_size = TMECOM_MSG_HDR_SIZE + payload_size;

	hdr = (tmecom_msg_hdr_t *)(void *)g_send_buf;
	hdr->version = (uint16_t)TMECOM_VERSION(TMECOM_VERSION_MAJOR,
						TMECOM_VERSION_MINOR);
	hdr->crc     = 0U;
	hdr->txn_id   = txn_id;
	/* payload_size was bounded against g_send_buf by tmecom_send(). */
	(void)memcpy(g_send_buf + TMECOM_MSG_HDR_SIZE, payload, payload_size);
	/* CRC covers the payload only (excluding the header), matching TME. */
	hdr->crc = tme_calculate_crc16(g_send_buf + TMECOM_MSG_HDR_SIZE,
				       payload_size);
	return msg_size;
}

static int tmecom_validate_response(size_t msg_size, uint32_t expected_txn_id)
{
	const tmecom_msg_hdr_t *hdr;
	int ret = -E_BAD_DATA;

	do {
		if (msg_size < TMECOM_MSG_HDR_SIZE) {
			break;
		}

		hdr = (const tmecom_msg_hdr_t *)(const void *)g_recv_buf;
		if (hdr->version != (uint16_t)TMECOM_VERSION(TMECOM_VERSION_MAJOR,
								TMECOM_VERSION_MINOR)) {
			break;
		}

		/* CRC covers the payload only (excluding the header), matching TME. */
		if (!tme_does_crc16_match(hdr->crc,
					  g_recv_buf + TMECOM_MSG_HDR_SIZE,
					  msg_size - TMECOM_MSG_HDR_SIZE)) {
			break;
		}

		if (hdr->txn_id != expected_txn_id) {
			break;
		}

		ret = 0;
	} while (0);

	return ret;
}

/*
 * tmecom_probe_rx() - advance the transport once and report whether a
 * response is ready.
 *
 * Return: 1 if a message is ready, 0 if not yet ready, negative errno on a
 *         transport error / disconnect.
 */
static int tmecom_probe_rx(void)
{
	uint32_t events = 0U;
	int rc = -E_FAILURE;

	do {
		rc = qti_mbox_process(g_chan, &events);
		if (rc != 0) {
			break;
		}
		if ((events & QTI_MBOX_EVT_ERROR) != 0U) {
			rc = -E_FAILURE;
			break;
		}
		if ((events & (QTI_MBOX_EVT_DISCONNECTED |
			       QTI_MBOX_EVT_REMOTE_RESET)) != 0U) {
			g_connected = false;
			rc = -E_NO_DEV;
			break;
		}
		if ((events & QTI_MBOX_EVT_RX_READY) != 0U) {
			rc = 1;
		}
	} while (0);

	return rc;
}

/* -------------------------------------------------------------------------
 * Transport primitives (public; see tmecom_tfa.h).  Callers exchange message
 * *payloads* only: the tmecom_msg_hdr_t is built, checked and stripped here.
 * ---------------------------------------------------------------------- */

int tmecom_init(const char *channel_name)
{
	uint64_t deadline = 0U;
	uint32_t events = 0U;
	int rc = -E_INVALID_ARG;

	do {
		if ((channel_name == NULL) || (channel_name[0] == '\0')) {
			break;
		}

		if (g_chan != NULL) {
			/* Already open (state is clean whenever g_chan is NULL). */
			rc = 0;
			break;
		}

		rc = qti_mbox_request(channel_name, &g_chan);
		if (rc != 0) {
			break;
		}

		deadline = timeout_init_us(TMECOM_CONNECT_TIMEOUT_US);
		do {
			rc = qti_mbox_process(g_chan, &events);
			if (rc != 0) {
				break;
			}
			if ((events & QTI_MBOX_EVT_ERROR) != 0U) {
				rc = -E_FAILURE;
				break;
			}
			if ((events & QTI_MBOX_EVT_CONNECTED) != 0U) {
				rc = 0;
				break;
			}
		} while (!timeout_elapsed(deadline));
		if (rc != 0) {
			break;
		}
		if ((events & QTI_MBOX_EVT_CONNECTED) == 0U) {
			rc = -E_TIMER_EXP;
			break;
		}

		rc = qti_mbox_get_mtu(g_chan, &g_mtu);
		if (rc != 0) {
			break;
		}
		if (g_mtu <= TMECOM_MSG_HDR_SIZE) {
			rc = -E_NO_DEV;
			break;
		}

		g_connected = true;
		g_txn_id = TMECOM_INITIAL_TXN_ID;
	} while (0);

	if (rc != 0) {
		tmecom_deinit();
	}
	return rc;
}

void tmecom_deinit(void)
{
	if (g_chan != NULL) {
		qti_mbox_release(g_chan);
		g_chan = NULL;
	}
	g_connected = false;
	g_txn_id = 0U;
	g_mtu = 0U;
	g_pending = false;
	g_pending_txn_id = 0U;
	(void)memset(g_send_buf, 0, sizeof(g_send_buf));
	(void)memset(g_recv_buf, 0, sizeof(g_recv_buf));
}

int tmecom_send(const void *req, size_t req_size, uint32_t *txn_id)
{
	size_t msg_size = 0U;
	uint32_t current_txn_id = 0U;
	int rc = -E_INVALID_ARG;

	do {
		if ((req == NULL) || (txn_id == NULL) || (req_size == 0U)) {
			break;
		}
		if ((g_chan == NULL) || !g_connected) {
			rc = -E_NO_DEV;
			break;
		}
		if ((req_size > sizeof(g_send_buf) - TMECOM_MSG_HDR_SIZE) ||
			(req_size > g_mtu - TMECOM_MSG_HDR_SIZE)) {
			rc = -E_DATA_TOO_LARGE;
			break;
		}
		if (g_pending) {
			rc = -E_AGAIN;
			break;
		}

		current_txn_id = g_txn_id;
		g_txn_id++;
		if (g_txn_id == 0U) {
			g_txn_id = TMECOM_INITIAL_TXN_ID;
		}

		msg_size = tmecom_build_msg(req, req_size, current_txn_id);
		rc = qti_mbox_send(g_chan, g_send_buf, msg_size);
		if (rc != 0) {
			break;
		}

		g_pending = true;
		g_pending_txn_id = current_txn_id;
		*txn_id = current_txn_id;
	} while (0);

	return rc;
}

int tmecom_recv(uint32_t txn_id, void *rsp, size_t *rsp_size)
{
	size_t recv_size = MIN(g_mtu, sizeof(g_recv_buf));
	size_t payload_size = 0U;
	int rc = -E_INVALID_ARG;

	do {
		if ((rsp == NULL) || (rsp_size == NULL) ||
			(!g_pending || (txn_id != g_pending_txn_id))) {
			break;
		}
		if ((g_chan == NULL) || !g_connected) {
			g_pending = false;
			rc = -E_NO_DEV;
			break;
		}

		rc = tmecom_probe_rx();
		if (rc == 0) {
			rc = -E_IN_PROGRESS;
			break;
		}
		if (rc < 0) {
			g_pending = false;
			break;
		}

		g_pending = false;
		rc = qti_mbox_recv(g_chan, g_recv_buf, &recv_size);
		if (rc != 0) {
			break;
		}

		rc = tmecom_validate_response(recv_size, txn_id);
		if (rc != 0) {
			break;
		}

		payload_size = recv_size - TMECOM_MSG_HDR_SIZE;
		if (payload_size > *rsp_size) {
			*rsp_size = payload_size;
			rc = -E_DATA_TOO_LARGE;
			break;
		}

		/* payload_size <= *rsp_size was checked above. */
		(void)memcpy(rsp, g_recv_buf + TMECOM_MSG_HDR_SIZE, payload_size);
		*rsp_size = payload_size;
		rc = 0;
	} while (0);

	return rc;
}

int tmecom_send_recv(const void *req, size_t req_size,
		     void *rsp, size_t *rsp_size, uint32_t timeout_msec)
{
	uint64_t deadline;
	uint32_t txn_id;
	int rc;

	do {
		if ((rsp == NULL) || (rsp_size == NULL)) {
			rc = -E_INVALID_ARG;
			break;
		}

		rc = tmecom_send(req, req_size, &txn_id);
		if (rc != 0) {
			break;
		}

		if (timeout_msec > TMECOM_MAX_TIMEOUT_MS) {
			timeout_msec = TMECOM_MAX_TIMEOUT_MS;
		}
		deadline = timeout_init_us(timeout_msec * 1000U);

		/* Always poll at least once, even if the timeout is 0. */
		do {
			size_t rsp_capacity = *rsp_size;

			rc = tmecom_recv(txn_id, rsp, &rsp_capacity);
			if (rc != -E_IN_PROGRESS) {
				*rsp_size = rsp_capacity;
				break;
			}
		} while (!timeout_elapsed(deadline));

		if (rc == -E_IN_PROGRESS) {
			/* Timed out waiting for the remote; drop the stale transaction. */
			ERROR("tmecom_send_recv: TIMEOUT after %u ms\n", timeout_msec);
			g_pending = false;
			rc = -E_TIMER_EXP;
		}
	} while (0);

	return rc;
}
