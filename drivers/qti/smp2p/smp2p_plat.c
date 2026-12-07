/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * SMP2P - Platform business logic
 *
 * Implements the platform-facing helpers used by the SMP2P core:
 *   smp2pi_send_interrupt() - trigger the remote processor via IPCC
 *
 * The platform configuration table (smp2p_plat_get_cfg()) is provided by
 * plat/qti/common/src/qti_smp2p_config.c, not by this file.
 */

#include <stdint.h>

#include <common/debug.h>

#include <drivers/qti/ipcc/ipcc.h>

#include "smp2p_internal.h"

/*
 * smp2pi_send_interrupt() - Trigger the remote processor via IPCC.
 *
 * Uses the IPCC protocol, client, and signal stored in @conn to send a
 * single-signal interrupt to the remote processor.
 *
 * If IPCC is not available (qti_ipcc_signal returns an error), the failure
 * is logged at VERBOSE level and silently ignored so that the negotiation
 * sequence can continue on the next call.
 */
void smp2pi_send_interrupt(const struct smp2p_conn *conn)
{
	int32_t rc;

	if (conn == NULL) {
		return;
	}

	rc = qti_ipcc_signal((enum ipcc_protocol)conn->ipcc.protocol,
			     (enum ipcc_client)conn->ipcc.client,
			     conn->ipcc.signal,
			     conn->ipcc.signal);
	if (rc != 0) {
		VERBOSE("smp2p: IPCC signal to host 0x%04x failed: %d\n",
			(unsigned int)conn->remote_host, (int)rc);
	}
}
