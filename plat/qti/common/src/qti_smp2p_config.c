/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <stdbool.h>
#include <stdint.h>

#include <common/debug.h>

#include <drivers/qti/ipcc/ipcc.h>
#include <drivers/qti/smem/smem.h>

/*
 * SoC-specific overrides: connection enable flags and optional IPCC signal
 * index overrides.  Included before the defaults below so that any #define
 * in the SoC header takes precedence over the fallback values.
 */
#include <qti_smp2p_config.h>

/* Pull in the driver-internal types via the plat header. */
#include "smp2p_plat.h"

/* -----------------------------------------------------------------------
 * IPCC signal indices for SMP2P on each edge.
 *
 * Default value is 2.  Override in qti_smp2p_config.h for a specific SoC.
 * -----------------------------------------------------------------------
 */
#ifndef QTI_SMP2P_IPCC_SIG_LMCU
#define QTI_SMP2P_IPCC_SIG_LMCU  2U
#endif

#ifndef QTI_SMP2P_IPCC_SIG_CDSP
#define QTI_SMP2P_IPCC_SIG_CDSP  2U
#endif

#ifndef QTI_SMP2P_IPCC_SIG_MODEM
#define QTI_SMP2P_IPCC_SIG_MODEM  2U
#endif

#ifndef QTI_SMP2P_IPCC_SIG_ADSP
#define QTI_SMP2P_IPCC_SIG_ADSP   2U
#endif

#ifndef QTI_SMP2P_IPCC_SIG_ADSP1
#define QTI_SMP2P_IPCC_SIG_ADSP1  2U
#endif

#ifndef QTI_SMP2P_IPCC_SIG_ADSP2
#define QTI_SMP2P_IPCC_SIG_ADSP2  2U
#endif

#ifndef QTI_SMP2P_IPCC_SIG_SOCCP
#define QTI_SMP2P_IPCC_SIG_SOCCP  2U
#endif

#ifndef QTI_SMP2P_IPCC_SIG_CDSP1
#define QTI_SMP2P_IPCC_SIG_CDSP1  2U
#endif

#ifndef QTI_SMP2P_IPCC_SIG_CDSP2
#define QTI_SMP2P_IPCC_SIG_CDSP2  2U
#endif

#ifndef QTI_SMP2P_IPCC_SIG_CDSP3
#define QTI_SMP2P_IPCC_SIG_CDSP3  2U
#endif

/* -----------------------------------------------------------------------
 * SMEM item ID base values per subsystem.
 *
 * The TX item ID for a connection from TZ to subsystem X is:
 *   SMP2P_SMEM_BASE_<X> + QTI_SMEM_PROC_TZ
 * The RX item ID (subsystem X to TZ) is:
 *   SMP2P_SMEM_BASE_TZ + QTI_SMEM_PROC_<X>
 *
 * Write the addition expression literally in the connection table for
 * readability and easier debugging.
 * -----------------------------------------------------------------------
 */

/** SMEM item base for the MODEM (MODEM) subsystem. */
#define SMP2P_SMEM_BASE_MODEM   435U

/** SMEM item base for the ADSP subsystem. */
#define SMP2P_SMEM_BASE_ADSP    443U

/** SMEM item base for the CDSP subsystem. */
#define SMP2P_SMEM_BASE_CDSP    94U

/** SMEM item base for the SOCCP subsystem. */
#define SMP2P_SMEM_BASE_SOCCP   471U

/** SMEM item base for TZ (used as the RX base for all TZ connections). */
#define SMP2P_SMEM_BASE_TZ      489U

/*
 * Fixed SMEM item IDs for other edges.
 */
/** TZ -> edge outbound SMEM item. */
#define SMP2P_SMEM_ID_TX        616U
/** edge -> TZ inbound SMEM item. */
#define SMP2P_SMEM_ID_RX        617U

/* -----------------------------------------------------------------------
 * Number of outbound SMP2P entries per subsystem
 * -----------------------------------------------------------------------
 */

/** Maximum outbound entries for the MODEM edge. */
#define SMP2P_ENTRIES_MODEM     16U

/** Maximum outbound entries for the CDSP edge. */
#define SMP2P_ENTRIES_CDSP      16U

/** Maximum outbound entries for the LMCU edge. */
#define SMP2P_ENTRIES_LMCU      16U

/** Maximum outbound entries for the ADSP edge. */
#define SMP2P_ENTRIES_ADSP      16U

/** Maximum outbound entries for the SOCCP edge. */
#define SMP2P_ENTRIES_SOCCP     16U

/* -----------------------------------------------------------------------
 * Connection table
 *
 * Each subsystem is conditionally included based on the QTI_SMP2P_xxx
 * flags from qti_smp2p_config.h.  No designated-initialiser indices
 * ([N] = {...}) are used; entries are appended in order so the array
 * index is determined by which flags are enabled.
 *
 * The runtime fields (state, hdr_tx, hdr_rx, local_host, remote_host,
 * entries[]) are zero-initialised by the BSS and updated at runtime.
 *
 * remote_host_multi.proc_id is set here; the remaining proc_num / pd_num /
 * chiplet fields default to 0 (BSS) which is correct for single-instance
 * processors.  smp2p_resolve_host_ids() iterates the table and calls
 * qti_smem_host_id() to populate local_host and remote_host.
 * -----------------------------------------------------------------------
 */

static struct smp2p_conn smp2p_conns[] = {
#if QTI_SMP2P_LMCU
	/*
	 * LMCU connection.
	 *
	 * LMCU uses LMCU as its SMEM processor ID.
	 * IPCC: MPROC protocol, LMCU client, signal QTI_SMP2P_IPCC_SIG_LMCU.
	 *
	 * SMEM item IDs are fixed (not base+proc_id):
	 *   TX: SMP2P_SMEM_ID_TX (616)
	 *   RX: SMP2P_SMEM_ID_RX (617)
	 */
	{
		.in_use       = true,
		.smem_item_tx = SMP2P_SMEM_ID_TX,
		.smem_item_rx = SMP2P_SMEM_ID_RX,
		.max_entries  = SMP2P_ENTRIES_LMCU,
		.ipcc = {
			.protocol = (uint8_t)IPCC_PROTO_MPROC,
			.client   = (uint8_t)IPCC_CLIENT_LMCU,
			.signal   = QTI_SMP2P_IPCC_SIG_LMCU,
		},
		.remote_host_multi = {
			.proc_id = QTI_SMEM_PROC_LMCU,
			/* proc_num, pd_num, chiplet default to 0 */
		},
	},
#endif /* QTI_SMP2P_LMCU */

#if QTI_SMP2P_CDSP
	/*
	 * CDSP connection.
	 *
	 * CDSP uses NSP0 (proc_id 5) as its SMEM processor ID.
	 * IPCC: MPROC protocol, NSP0 client, signal QTI_SMP2P_IPCC_SIG_CDSP.
	 *
	 * SMEM item IDs follow the base+proc_id formula:
	 *   TX: SMP2P_SMEM_BASE_TZ   + QTI_SMEM_PROC_CDSP (489 + 5 = 494)
	 *   RX: SMP2P_SMEM_BASE_CDSP + QTI_SMEM_PROC_TZ   (94 + 7 = 101)
	 */
	{
		.in_use       = true,
		.smem_item_tx = SMP2P_SMEM_BASE_TZ   + QTI_SMEM_PROC_CDSP,
		.smem_item_rx = SMP2P_SMEM_BASE_CDSP + QTI_SMEM_PROC_TZ,
		.max_entries  = SMP2P_ENTRIES_CDSP,
		.ipcc = {
			.protocol = (uint8_t)IPCC_PROTO_MPROC,
			.client   = (uint8_t)IPCC_CLIENT_NSP0,
			.signal   = QTI_SMP2P_IPCC_SIG_CDSP,
		},
		.remote_host_multi = {
			.proc_id = QTI_SMEM_PROC_CDSP,
			/* proc_num, pd_num, chiplet default to 0 */
		},
	},
#endif /* QTI_SMP2P_CDSP */

#if QTI_SMP2P_MODEM
	/*
	 * MODEM connection.
	 *
	 * MODEM uses MODEM (proc_id 1) as its SMEM processor ID.
	 * IPCC: MPROC protocol, MODEM client, signal QTI_SMP2P_IPCC_SIG_MODEM.
	 *
	 * SMEM item IDs follow the base+proc_id formula:
	 *   TX: SMP2P_SMEM_BASE_TZ    + QTI_SMEM_PROC_MODEM (489 + 1 = 490)
	 *   RX: SMP2P_SMEM_BASE_MODEM + QTI_SMEM_PROC_TZ    (435 + 7 = 442)
	 */
	{
		.in_use       = true,
		.smem_item_tx = SMP2P_SMEM_BASE_TZ    + QTI_SMEM_PROC_MODEM,
		.smem_item_rx = SMP2P_SMEM_BASE_MODEM + QTI_SMEM_PROC_TZ,
		.max_entries  = SMP2P_ENTRIES_MODEM,
		.ipcc = {
			.protocol = (uint8_t)IPCC_PROTO_MPROC,
			.client   = (uint8_t)IPCC_CLIENT_MPSS,
			.signal   = QTI_SMP2P_IPCC_SIG_MODEM,
		},
		.remote_host_multi = {
			.proc_id = QTI_SMEM_PROC_MODEM,
			/* proc_num, pd_num, chiplet default to 0 */
		},
	},
#endif /* QTI_SMP2P_MODEM */

#if QTI_SMP2P_ADSP
	/*
	 * ADSP instance 0 connection (proc_num = 0).
	 *
	 * ADSP uses LPASS (proc_id 2) as its SMEM processor ID.
	 * IPCC: MPROC protocol, ADSP0/LPASS client, signal QTI_SMP2P_IPCC_SIG_ADSP.
	 *
	 * SMEM item IDs follow the base+proc_id formula:
	 *   TX: SMP2P_SMEM_BASE_TZ   + QTI_SMEM_PROC_LPASS (489 + 2 = 491)
	 *   RX: SMP2P_SMEM_BASE_ADSP + QTI_SMEM_PROC_TZ    (443 + 7 = 450)
	 */
	{
		.in_use       = true,
		.smem_item_tx = SMP2P_SMEM_BASE_TZ   + QTI_SMEM_PROC_LPASS,
		.smem_item_rx = SMP2P_SMEM_BASE_ADSP + QTI_SMEM_PROC_TZ,
		.max_entries  = SMP2P_ENTRIES_ADSP,
		.ipcc = {
			.protocol = (uint8_t)IPCC_PROTO_MPROC,
			.client   = (uint8_t)IPCC_CLIENT_ADSP0,
			.signal   = QTI_SMP2P_IPCC_SIG_ADSP,
		},
		.remote_host_multi = {
			.proc_id  = QTI_SMEM_PROC_LPASS,
			.proc_num = 0U,
		},
	},
#endif /* QTI_SMP2P_ADSP */

#if QTI_SMP2P_ADSP1
	/*
	 * ADSP instance 1 connection (proc_num = 1).
	 *
	 * ADSP1 uses LPASS (proc_id 2) with proc_num = 1.
	 * IPCC: MPROC protocol, ADSP1/GPDSP0 client, signal QTI_SMP2P_IPCC_SIG_ADSP1.
	 *
	 * SMEM item IDs are fixed (not base+proc_id):
	 *   TX: SMP2P_SMEM_ID_TX (616)
	 *   RX: SMP2P_SMEM_ID_RX (617)
	 */
	{
		.in_use       = true,
		.smem_item_tx = SMP2P_SMEM_ID_TX,
		.smem_item_rx = SMP2P_SMEM_ID_RX,
		.max_entries  = SMP2P_ENTRIES_ADSP,
		.ipcc = {
			.protocol = (uint8_t)IPCC_PROTO_MPROC,
			.client   = (uint8_t)IPCC_CLIENT_ADSP1,
			.signal   = QTI_SMP2P_IPCC_SIG_ADSP1,
		},
		.remote_host_multi = {
			.proc_id  = QTI_SMEM_PROC_LPASS,
			.proc_num = 1U,
		},
	},
#endif /* QTI_SMP2P_ADSP1 */

#if QTI_SMP2P_ADSP2
	/*
	 * ADSP instance 2 connection (proc_num = 2).
	 *
	 * ADSP2 uses LPASS (proc_id 2) with proc_num = 2.
	 * IPCC: MPROC protocol, ADSP2/GPDSP1 client, signal QTI_SMP2P_IPCC_SIG_ADSP2.
	 *
	 * SMEM item IDs are fixed (not base+proc_id):
	 *   TX: SMP2P_SMEM_ID_TX (616)
	 *   RX: SMP2P_SMEM_ID_RX (617)
	 */
	{
		.in_use       = true,
		.smem_item_tx = SMP2P_SMEM_ID_TX,
		.smem_item_rx = SMP2P_SMEM_ID_RX,
		.max_entries  = SMP2P_ENTRIES_ADSP,
		.ipcc = {
			.protocol = (uint8_t)IPCC_PROTO_MPROC,
			.client   = (uint8_t)IPCC_CLIENT_ADSP2,
			.signal   = QTI_SMP2P_IPCC_SIG_ADSP2,
		},
		.remote_host_multi = {
			.proc_id  = QTI_SMEM_PROC_LPASS,
			.proc_num = 2U,
		},
	},
#endif /* QTI_SMP2P_ADSP2 */

#if QTI_SMP2P_SOCCP
	/*
	 * SOCCP connection.
	 *
	 * SOCCP uses SOCCP (proc_id 19) as its SMEM processor ID.
	 * IPCC: MPROC protocol, SOCCP client, signal QTI_SMP2P_IPCC_SIG_SOCCP.
	 *
	 * SMEM item IDs follow the base+proc_id formula:
	 *   TX: SMP2P_SMEM_BASE_TZ    + QTI_SMEM_PROC_SOCCP (489 + 19 = 508)
	 *   RX: SMP2P_SMEM_BASE_SOCCP + QTI_SMEM_PROC_TZ    (471 + 7  = 478)
	 */
	{
		.in_use       = true,
		.smem_item_tx = SMP2P_SMEM_BASE_TZ    + QTI_SMEM_PROC_SOCCP,
		.smem_item_rx = SMP2P_SMEM_BASE_SOCCP + QTI_SMEM_PROC_TZ,
		.max_entries  = SMP2P_ENTRIES_SOCCP,
		.ipcc = {
			.protocol = (uint8_t)IPCC_PROTO_MPROC,
			.client   = (uint8_t)IPCC_CLIENT_SOCCP,
			.signal   = QTI_SMP2P_IPCC_SIG_SOCCP,
		},
		.remote_host_multi = {
			.proc_id  = QTI_SMEM_PROC_SOCCP,
			.proc_num = 0U,
		},
	},
#endif /* QTI_SMP2P_SOCCP */

#if QTI_SMP2P_CDSP1
	/*
	 * CDSP instance 1 connection (proc_num = 1).
	 *
	 * CDSP1 uses NSP (proc_id 5) with proc_num = 1.
	 * IPCC: MPROC protocol, NSP1 client, signal QTI_SMP2P_IPCC_SIG_CDSP1.
	 *
	 * SMEM item IDs are fixed (not base+proc_id):
	 *   TX: SMP2P_SMEM_ID_TX (616)
	 *   RX: SMP2P_SMEM_ID_RX (617)
	 */
	{
		.in_use       = true,
		.smem_item_tx = SMP2P_SMEM_ID_TX,
		.smem_item_rx = SMP2P_SMEM_ID_RX,
		.max_entries  = SMP2P_ENTRIES_CDSP,
		.ipcc = {
			.protocol = (uint8_t)IPCC_PROTO_MPROC,
			.client   = (uint8_t)IPCC_CLIENT_NSP1,
			.signal   = QTI_SMP2P_IPCC_SIG_CDSP1,
		},
		.remote_host_multi = {
			.proc_id  = QTI_SMEM_PROC_CDSP,
			.proc_num = 1U,
		},
	},
#endif /* QTI_SMP2P_CDSP1 */

#if QTI_SMP2P_CDSP2
	/*
	 * CDSP instance 2 connection (proc_num = 2).
	 *
	 * CDSP2 uses NSP (proc_id 5) with proc_num = 2.
	 * IPCC: MPROC protocol, NSP2 client, signal QTI_SMP2P_IPCC_SIG_CDSP2.
	 *
	 * SMEM item IDs are fixed (not base+proc_id):
	 *   TX: SMP2P_SMEM_ID_TX (616)
	 *   RX: SMP2P_SMEM_ID_RX (617)
	 */
	{
		.in_use       = true,
		.smem_item_tx = SMP2P_SMEM_ID_TX,
		.smem_item_rx = SMP2P_SMEM_ID_RX,
		.max_entries  = SMP2P_ENTRIES_CDSP,
		.ipcc = {
			.protocol = (uint8_t)IPCC_PROTO_MPROC,
			.client   = (uint8_t)IPCC_CLIENT_NSP2,
			.signal   = QTI_SMP2P_IPCC_SIG_CDSP2,
		},
		.remote_host_multi = {
			.proc_id  = QTI_SMEM_PROC_CDSP,
			.proc_num = 2U,
		},
	},
#endif /* QTI_SMP2P_CDSP2 */

#if QTI_SMP2P_CDSP3
	/*
	 * CDSP instance 3 connection (proc_num = 3).
	 *
	 * CDSP3 uses NSP (proc_id 5) with proc_num = 3.
	 * IPCC: MPROC protocol, NSP3 client, signal QTI_SMP2P_IPCC_SIG_CDSP3.
	 *
	 * SMEM item IDs are fixed (not base+proc_id):
	 *   TX: SMP2P_SMEM_ID_TX (616)
	 *   RX: SMP2P_SMEM_ID_RX (617)
	 */
	{
		.in_use       = true,
		.smem_item_tx = SMP2P_SMEM_ID_TX,
		.smem_item_rx = SMP2P_SMEM_ID_RX,
		.max_entries  = SMP2P_ENTRIES_CDSP,
		.ipcc = {
			.protocol = (uint8_t)IPCC_PROTO_MPROC,
			.client   = (uint8_t)IPCC_CLIENT_NSP3,
			.signal   = QTI_SMP2P_IPCC_SIG_CDSP3,
		},
		.remote_host_multi = {
			.proc_id  = QTI_SMEM_PROC_CDSP,
			.proc_num = 3U,
		},
	},
#endif /* QTI_SMP2P_CDSP3 */
};

static const struct smp2p_plat_cfg smp2p_plat_cfg = {
	.conns     = smp2p_conns,
	.num_conns = (uint32_t)(sizeof(smp2p_conns) / sizeof(smp2p_conns[0])),
};

/* -----------------------------------------------------------------------
 * Host ID resolution
 *
 * Iterates every entry in smp2p_conns[] and calls qti_smem_host_id()
 * using the remote_host_multi components to produce the resolved
 * remote_host.  local_host is set to the TZ host ID for all connections.
 *
 * Called once from smp2p_plat_get_cfg() before the table is returned.
 * -----------------------------------------------------------------------
 */

static void smp2p_resolve_host_ids(void)
{
	uint16_t tz_host = (uint16_t)QTI_SMEM_HOST_INVALID;
	uint32_t i;
	int rc;

	rc = qti_smem_host_id(QTI_SMEM_PROC_TZ, 0U, 0U, 0U, &tz_host);
	if (rc != 0) {
		ERROR("smp2p_cfg: failed to resolve TZ host ID: %d\n", rc);
		return;
	}

	for (i = 0U;
	     i < (uint32_t)(sizeof(smp2p_conns) / sizeof(smp2p_conns[0]));
	     i++) {
		struct smp2p_conn *c = &smp2p_conns[i];
		uint16_t remote_host = (uint16_t)QTI_SMEM_HOST_INVALID;

		rc = qti_smem_host_id(c->remote_host_multi.proc_id,
				      c->remote_host_multi.proc_num,
				      c->remote_host_multi.pd_num,
				      c->remote_host_multi.chiplet,
				      &remote_host);
		if (rc != 0) {
			ERROR("smp2p_cfg: conn[%u]: failed to resolve "
			      "remote host (proc_id=%u): %d\n",
			      (unsigned int)i,
			      (unsigned int)c->remote_host_multi.proc_id,
			      rc);
		}

		c->local_host  = tz_host;
		c->remote_host = remote_host;
	}
}

/* -----------------------------------------------------------------------
 * Public interface
 * -----------------------------------------------------------------------
 */

/*
 * smp2p_plat_get_cfg() - Return the platform SMP2P configuration.
 *
 * Resolves SMEM host IDs on the first call and returns the static
 * configuration table.  The table is valid for the lifetime of the system.
 *
 * Callers use the remote_host field of each smp2p_conn as the key when
 * calling smp2p_out_open().
 */
const struct smp2p_plat_cfg *smp2p_plat_get_cfg(void)
{
	static bool resolved;

	if (!resolved) {
		smp2p_resolve_host_ids();
		resolved = true;
	}

	return &smp2p_plat_cfg;
}
