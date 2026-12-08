/*===========================================================================
  Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
  All rights reserved.
  Confidential and Proprietary - Qualcomm Technologies, Inc.
===========================================================================*/

#ifndef TMECOM_H
#define TMECOM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TMECOM_VERSION(major, minor) (((major) << 8) | (minor))
#define TMECOM_VERSION_NONE          TMECOM_VERSION(0, 0)
#define TMECOM_VERSION_MAJOR         1
#define TMECOM_VERSION_MINOR         0

#define TMECOM_PROTOCOL_FAILURE   100
#define TMECOM_TME_ERROR_FATAL    132

/**
 * tmecom_msg_hdr_t - Request/Response message header between TFA and TME.
 *
 * This header is proceeding any request specific parameters.
 * The transaction id is used to match request with response.
 */
typedef struct tmecom_msg_hdr {
	uint16_t version;       /* TMECom Version */
	uint16_t crc;           /* Message CRC    */
	uint32_t txn_id;         /* transaction ID */
} __attribute__((__packed__)) tmecom_msg_hdr_t;

/**
 * Static storage capacity for a TME COM message.
 */
#define TMECOM_MAX_MSG_SIZE (2048U)

/**
 * Request buffer size for outbound message
 */
/* Round a byte count up to the nearest number of uint32_t words. */
#define TME_BYTES2WORDS(n)  (((n) + sizeof(uint32_t) - 1U) / sizeof(uint32_t))

#define TMECOM_MAX_REQUEST_SIZE      (TMECOM_MAX_MSG_SIZE - \
                                      sizeof(tmecom_msg_hdr_t))

/**
 * Response buffer size for inbound message
 */
#define TMECOM_MAX_RESPONSE_SIZE     (TMECOM_MAX_MSG_SIZE - \
                                      sizeof(tmecom_msg_hdr_t))

typedef struct tmecom_req {
	uint8_t buf[TMECOM_MAX_REQUEST_SIZE];
	bool in_use;
} __attribute__((aligned(sizeof(uint32_t)))) tmecom_req_t;

typedef struct tmecom_rsp {
	uint8_t buf[TMECOM_MAX_RESPONSE_SIZE];
	bool in_use;
} __attribute__((aligned(sizeof(uint32_t)))) tmecom_rsp_t;

#endif  /* TMECOM_H */
