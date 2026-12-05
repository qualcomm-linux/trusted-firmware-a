/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * SMP2P - Internal definitions
 *
 * This header is private to the SMP2P driver.  It must NOT be included by
 * any code outside of drivers/qti/smp2p/.
 */

#ifndef SMP2P_INTERNAL_H
#define SMP2P_INTERNAL_H

#include <stdbool.h>
#include <stdint.h>

#include <lib/mmio.h>
#include <lib/utils_def.h>

#include <drivers/qti/smp2p/smp2p.h>

/* -----------------------------------------------------------------------
 * Protocol constants
 * -----------------------------------------------------------------------
 */

/** Magic identifier written to every SMP2P SMEM header ("$SMP"). */
#define SMP2P_IDENTIFIER        U(0x504D5324)

/** Maximum length of an entry name including the NUL terminator. */
#define SMP2P_NAME_STRING_LEN   16U

/** Maximum number of entries per outbound SMEM item. */
#define SMP2P_ENTRIES_MAX       16U

/** Supported SMP2P protocol version. */
#define SMP2P_VERSION           1U

/** Feature flags advertised in the version word. */
#define SMP2P_FFLAGS_REQUESTED  U(0x000001)

/* -----------------------------------------------------------------------
 * SMEM wire-format structures
 *
 * All fields are little-endian 32-bit words as seen in SMEM.
 * Use mmio_read_32() / mmio_write_32() for all accesses.
 * -----------------------------------------------------------------------
 */

/*
 * smp2p_smem_version - version/flags word packed into a uint32_t.
 *
 *   bits [7:0]   version number
 *   bits [31:8]  feature flags
 */
#define SMP2P_VERSION_SHIFT     0U
#define SMP2P_VERSION_MASK      U(0x000000ff)
#define SMP2P_FFLAGS_SHIFT      8U
#define SMP2P_FFLAGS_MASK       U(0xffffff00)

static inline uint32_t smp2p_mk_version(uint32_t ver, uint32_t fflags)
{
	return ((ver & SMP2P_VERSION_MASK) << SMP2P_VERSION_SHIFT) |
	       ((fflags << SMP2P_FFLAGS_SHIFT) & SMP2P_FFLAGS_MASK);
}

static inline uint32_t smp2p_get_version(uint32_t word)
{
	return (word >> SMP2P_VERSION_SHIFT) & SMP2P_VERSION_MASK;
}

static inline uint32_t smp2p_get_fflags(uint32_t word)
{
	return (word >> SMP2P_FFLAGS_SHIFT) &
	       (SMP2P_FFLAGS_MASK >> SMP2P_FFLAGS_SHIFT);
}

/*
 * smp2p_smem_procs - processor pair packed into a uint32_t.
 *
 *   bits [15:0]  proc_local  (local processor ID)
 *   bits [31:16] proc_remote (remote processor ID)
 */
#define SMP2P_PROC_LOCAL_SHIFT  0U
#define SMP2P_PROC_LOCAL_MASK   U(0x0000ffff)
#define SMP2P_PROC_REMOTE_SHIFT 16U
#define SMP2P_PROC_REMOTE_MASK  U(0xffff0000)

static inline uint32_t smp2p_mk_procs(uint16_t local, uint16_t remote)
{
	return ((uint32_t)local  << SMP2P_PROC_LOCAL_SHIFT) |
	       ((uint32_t)remote << SMP2P_PROC_REMOTE_SHIFT);
}

/*
 * smp2p_smem_entry_count - entry count packed into a uint32_t.
 *
 *   bits [15:0]  entries_total  (capacity of the SMEM item)
 *   bits [31:16] entries_valid  (number of entries written so far)
 */
#define SMP2P_ENTRIES_TOTAL_SHIFT  0U
#define SMP2P_ENTRIES_TOTAL_MASK   U(0x0000ffff)
#define SMP2P_ENTRIES_VALID_SHIFT  16U
#define SMP2P_ENTRIES_VALID_MASK   U(0xffff0000)

static inline uint32_t smp2p_mk_entry_count(uint16_t total, uint16_t valid)
{
	return ((uint32_t)total << SMP2P_ENTRIES_TOTAL_SHIFT) |
	       ((uint32_t)valid << SMP2P_ENTRIES_VALID_SHIFT);
}

static inline uint16_t smp2p_get_entries_total(uint32_t word)
{
	return (uint16_t)((word >> SMP2P_ENTRIES_TOTAL_SHIFT) &
			  SMP2P_ENTRIES_TOTAL_MASK);
}

static inline uint16_t smp2p_get_entries_valid(uint32_t word)
{
	return (uint16_t)((word >> SMP2P_ENTRIES_VALID_SHIFT) &
			  (SMP2P_ENTRIES_VALID_MASK >> SMP2P_ENTRIES_VALID_SHIFT));
}

/*
 * Layout of the SMP2P SMEM item (all offsets in bytes from item base):
 *
 *   [0x00]  identifier    uint32  "$SMP" magic
 *   [0x04]  version       uint32  version:8, fflags:24
 *   [0x08]  procs         uint32  proc_local:16, proc_remote:16
 *   [0x0c]  entry_count   uint32  entries_total:16, entries_valid:16
 *   [0x10]  flags         uint32  handshake flags
 *   [0x14]  reserved[3]   uint32  reserved
 *   [0x20]  entry[0]      20 bytes  name[16] + data[4]
 *   [0x34]  entry[1]      ...
 */
#define SMP2P_HDR_OFF_IDENTIFIER   U(0x00)
#define SMP2P_HDR_OFF_VERSION      U(0x04)
#define SMP2P_HDR_OFF_PROCS        U(0x08)
#define SMP2P_HDR_OFF_ENTRY_COUNT  U(0x0c)
#define SMP2P_HDR_OFF_FLAGS        U(0x10)
#define SMP2P_HDR_SIZE             U(0x20)

/** Size of one SMP2P entry in SMEM (name[16] + data[4]). */
#define SMP2P_ENTRY_SIZE           U(0x14)
#define SMP2P_ENTRY_OFF_NAME       U(0x00)
#define SMP2P_ENTRY_OFF_DATA       U(0x10)

/** Total SMEM item size for a given number of entries. */
#define SMP2P_SMEM_ITEM_SIZE(n)    (SMP2P_HDR_SIZE + (n) * SMP2P_ENTRY_SIZE)

/* -----------------------------------------------------------------------
 * Driver state
 * -----------------------------------------------------------------------
 */

/** Connection states. */
typedef enum {
	SMP2P_STATE_CLOSED = 0, /* initial state */
	SMP2P_STATE_INIT   = 1, /* negotiation in progress */
	SMP2P_STATE_OPEN   = 2, /* connection ready */
} smp2p_state_t;

/*
 * struct smp2p_entry - outbound entry handle (public opaque type).
 *
 * The struct definition is here (internal) so the driver can allocate
 * entries from a static pool.  Callers only ever hold a pointer to it.
 */
struct smp2p_entry {
	bool     in_use;                      /* slot occupied */
	uint32_t index;                       /* index in the SMEM entry array */
	uint32_t conn_idx;                    /* index into smp2p_conn[] */
	char     name[SMP2P_NAME_STRING_LEN]; /* entry name */
};

/*
 * struct smp2p_host_info - SMEM host identifier components.
 *
 * Holds the four fields passed to qti_smem_host_id() to construct a
 * SMEM host identifier.  The resolved uint16_t host ID is stored in
 * the parent smp2p_conn's local_host / remote_host fields.
 *
 * Only proc_id is mandatory; proc_num, pd_num, and chiplet default to
 * 0 (BSS initialisation) which is correct for single-instance processors.
 */
struct smp2p_host_info {
	uint16_t proc_id;   /* processor ID (QTI_SMEM_PROC_*) */
	uint16_t proc_num;  /* processor instance number (0 for single-instance) */
	uint16_t pd_num;    /* protection-domain number (0 if unused) */
	uint16_t chiplet;   /* chiplet identifier (0 if unused) */
};

/*
 * struct smp2p_ipcc - IPCC signalling parameters for one connection.
 *
 * Groups the three IPCC fields that are always used together when
 * triggering the remote processor.
 */
struct smp2p_ipcc {
	uint8_t  protocol; /* enum ipcc_protocol value */
	uint8_t  client;   /* enum ipcc_client value */
	uint16_t signal;   /* signal index */
};

/*
 * struct smp2p_conn - per-connection (per-remote-processor) state.
 *
 * Connections are identified by remote_host (SMEM host ID).  The
 * remote_host field is the primary key used by smp2p_out_open() to
 * locate the correct connection.
 *
 * local_host_multi / remote_host_multi hold the raw components that are
 * passed to qti_smem_host_id() at init time to produce local_host and
 * remote_host respectively.  Only proc_id needs to be set in the static
 * table; the remaining fields default to 0 via BSS initialisation.
 */
struct smp2p_conn {
	bool                   in_use;               /* slot occupied */
	uint16_t               local_host;           /* local SMEM host ID (resolved) */
	uint16_t               remote_host;          /* remote SMEM host ID (resolved, lookup key) */
	uint16_t               smem_item_tx;         /* SMEM item ID for TX (local->remote) */
	uint16_t               smem_item_rx;         /* SMEM item ID for RX (remote->local) */
	uint8_t                max_entries;          /* max entries in TX SMEM item */
	/* IPCC signalling parameters (grouped) */
	struct smp2p_ipcc      ipcc;
	/* Host identifier components for qti_smem_host_id() */
	struct smp2p_host_info local_host_multi;
	struct smp2p_host_info remote_host_multi;
	/* Runtime state */
	smp2p_state_t          state;
	uintptr_t              hdr_tx;               /* VA of TX SMEM header */
	uintptr_t              hdr_rx;               /* VA of RX SMEM header */
	uint16_t               remote_entries_valid; /* shadow of remote entries_valid */
	/* Entry pool for this connection */
	struct smp2p_entry     entries[SMP2P_ENTRIES_MAX];
};

/* -----------------------------------------------------------------------
 * Internal function declarations
 * -----------------------------------------------------------------------
 */

/*
 * smp2pi_negotiate() - Perform or advance the SMP2P negotiation sequence.
 *
 * Allocates the TX SMEM item if not yet done, writes the local version
 * and processor IDs, looks up the RX SMEM item, and checks whether the
 * remote side has completed negotiation.
 *
 * Returns 0 when the connection transitions to SMP2P_STATE_OPEN.
 * Returns -EAGAIN when negotiation is still in progress.
 * Returns a negative errno on hard failure.
 */
int smp2pi_negotiate(struct smp2p_conn *conn);

/*
 * smp2pi_isr() - SMP2P interrupt service routine / negotiate handler.
 *
 * Called when an interrupt arrives from the remote processor.  Advances
 * the negotiation state machine and processes any new RX entries.
 *
 * NOTE: Interrupt registration is disabled in this implementation.
 * This function is retained for the negotiate sequence and may be called
 * directly from the negotiation path.
 */
void smp2pi_isr(struct smp2p_conn *conn);

/*
 * smp2pi_add_tx_entry() - Write a new entry into the TX SMEM item.
 *
 * Copies @name into the next free entry slot and increments entries_valid.
 * Returns the entry index on success, or a negative errno on failure.
 */
int smp2pi_add_tx_entry(struct smp2p_conn *conn, struct smp2p_entry *entry);

/*
 * smp2pi_find_tx_entry() - Find an existing TX entry by name.
 *
 * Returns the entry index (>= 0) if found, or -ENOENT if not found.
 */
int smp2pi_find_tx_entry(struct smp2p_conn *conn, const char *name);

/*
 * smp2pi_send_interrupt() - Trigger the remote processor via IPCC.
 */
void smp2pi_send_interrupt(const struct smp2p_conn *conn);

#endif /* SMP2P_INTERNAL_H */
