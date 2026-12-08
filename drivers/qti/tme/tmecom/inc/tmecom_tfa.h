/*===========================================================================
  Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
  All rights reserved.
  Confidential and Proprietary - Qualcomm Technologies, Inc.
===========================================================================*/

#ifndef TMECOM_TFA_H
#define TMECOM_TFA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "tmecom.h"

/**
  * @addtogroup TMECom
  * @{
  *
  * Requests and responses are exchanged as message *payloads* only.  The
  * tmecom_msg_hdr_t (version, CRC, transaction id) is added to outgoing
  * messages, and verified and stripped from incoming ones, by this layer.
  * Payload sizes are limited to @c TMECOM_MAX_REQUEST_SIZE and
  * @c TMECOM_MAX_RESPONSE_SIZE.
  */

/**
  * Open the mailbox channel to the TME SS and wait (up to a fixed timeout)
  * for it to connect.
  *
  * Does nothing and returns 0 if the channel is already open; call
  * @c tmecom_deinit() first to re-open it.
  *
  * @param [in]  channel_name  Mailbox channel name.
  *
  * @return @c 0 if successfully handled, error code otherwise
  */
int tmecom_init(const char *channel_name);

/**
  * Close the channel opened by @c tmecom_init() and discard any outstanding
  * transaction. Safe to call when the channel is not open.
  */
void tmecom_deinit(void);

/**
  * Submit a request to the TME SS without waiting for a response.
  *
  * Returns once the request has been handed to the transport layer (this
  * still involves a bounded, internal wait for the local transport's tx
  * acknowledgement) -- it does not wait for the TME SS to finish processing
  * the request. Use @c tmecom_recv() to poll for the response.
  *
  * Only one transaction -- sent via this function or @c tmecom_send_recv() --
  * may be outstanding on a channel at a time, since the TME SS does not
  * support queuing.
  *
  * @param [in]  req       Pointer to the request payload.
  * @param [in]  req_size  Size of the request payload (in bytes).
  * @param [out] txn_id    Transaction id identifying this request, to be
  *                        passed to @c tmecom_recv().
  *
  * @return @c 0 if the request was submitted.
  *         @c -E_AGAIN if a transaction is already outstanding on this
  *         channel; the caller should retry later.
  *         @c -E_NO_DEV if the channel is not open or not connected.
  *         @c -E_DATA_TOO_LARGE if the payload does not fit in a message.
  *         Other error codes on failure to submit the request.
  */
int tmecom_send(const void *req, size_t req_size, uint32_t *txn_id);

/**
  * Poll, without blocking, for the response to a request previously
  * submitted via @c tmecom_send().
  *
  * @param [in]     txn_id    Transaction id returned by @c tmecom_send().
  * @param [out]    rsp       Pointer to a buffer to receive the response
  *                           payload.
  * @param [in/out] rsp_size  Capacity of @c rsp (in bytes); updated with the
  *                           payload size on success, or with the required
  *                           size on @c -E_DATA_TOO_LARGE.
  *
  * @return @c 0 if the response is ready and its payload has been copied out.
  *         @c -E_IN_PROGRESS if the TME SS has not yet responded; the caller
  *         should retry later.
  *         @c -E_INVALID_ARG if @c txn_id does not match the outstanding
  *         transaction on this channel.
  *         @c -E_BAD_DATA if the response header or CRC is invalid.
  *         @c -E_DATA_TOO_LARGE if @c rsp is too small; the response is
  *         consumed and the transaction is complete.
  *         @c -E_NO_DEV if the channel was disconnected.
  */
int tmecom_recv(uint32_t txn_id, void *rsp, size_t *rsp_size);

/**
  * Send a request to the TME SS and wait for its response.
  *
  * @param [in]     req           Pointer to the request payload.
  * @param [in]     req_size      Size of the request payload (in bytes).
  * @param [out]    rsp           Pointer to a buffer to receive the response
  *                               payload.
  * @param [in/out] rsp_size      Capacity of @c rsp (in bytes); updated with
  *                               the payload size on success, or with the
  *                               required size on @c -E_DATA_TOO_LARGE.
  * @param [in]     timeout_msec  Timeout in msec for receiving a response.
  *
  * @return @c 0 if successfully handled, error code otherwise
  *         (@c -E_TIMER_EXP on timeout, plus the codes of @c tmecom_send()
  *         and @c tmecom_recv()).
  *
  * @note This function is blocking and will not return unless there is
  *       either a timeout or the TME SS returns with a response.  The same
  *       one-outstanding-transaction limit as @c tmecom_send() applies.
  */
int tmecom_send_recv(const void *req, size_t req_size,
                     void *rsp, size_t *rsp_size, uint32_t timeout_msec);

/** @} */ /* end addtogroup TMECom */

#endif /* TMECOM_TFA_H */
