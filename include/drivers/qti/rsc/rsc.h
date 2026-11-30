/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Minimal RSC sequence driver interface for the Nord APSS RSC.
 */

#ifndef QTI_RSC_H
#define QTI_RSC_H

#include <stdint.h>

/* Nord APSS sequence configured by the downstream platform. */
#define RSC_APSS_MODE_SS_PDC_HS	0U

typedef enum {
	RSC_SUCCESS = 0,
	RSC_INVALID_HANDLE = 1,
	RSC_INVALID_PARAM = 2,
	RSC_NO_SEQ_MEMORY = 3,
	RSC_ERROR = 0xffffffffU
} rsc_result_t;

struct rsc_instance;
typedef struct rsc_instance *rsc_handle;

/* Initialize the target's static RSC instance table. */
void rsc_driver_init(void);

/* Return the number of instances, or handles, matching an entity name. */
uint32_t rsc_get_count(const char *entity);
uint32_t rsc_get_handles(const char *entity, uint32_t count,
			 rsc_handle *handles);

/* Install the configured sequence and select its start address. */
rsc_result_t rsc_instance_init(rsc_handle handle);
rsc_result_t rsc_set_low_power_mode(rsc_handle handle, uint8_t mode_id);

#endif /* QTI_RSC_H */
