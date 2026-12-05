/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * Qualcomm Shared Memory Point-to-Point (SMP2P) - Core driver
 *
 * Implements the two public APIs:
 *   smp2p_out_open()    - open an outbound entry
 *   smp2p_out_update() - write bits and trigger the remote processor
 *
 * Business logic (SMEM item IDs, IPCC parameters, host IDs) lives in
 * smp2p_plat.c.  The negotiation sequence and ISR are implemented here.
 */

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <common/debug.h>
#include <lib/mmio.h>

#include <drivers/qti/smem/smem.h>
#include <drivers/qti/smp2p/smp2p.h>

#include "smp2p_internal.h"
#include "smp2p_plat.h"

/* -----------------------------------------------------------------------
 * Module-level state
 * -----------------------------------------------------------------------
 */

static const struct smp2p_plat_cfg *g_plat_cfg;

/* -----------------------------------------------------------------------
 * Internal helpers
 * -----------------------------------------------------------------------
 */

/*
 * smp2p_conn_by_host() - Look up a connection by remote SMEM host ID.
 *
 * Returns a pointer to the matching smp2p_conn, or NULL if not found.
 */
static struct smp2p_conn *smp2p_conn_by_host(uint16_t remote_host)
{
	uint32_t i;

	if (g_plat_cfg == NULL) {
		return NULL;
	}

	for (i = 0U; i < g_plat_cfg->num_conns; i++) {
		struct smp2p_conn *c = &g_plat_cfg->conns[i];

		if (c->in_use && (c->remote_host == remote_host)) {
			return c;
		}
	}

	return NULL;
}

/*
 * smp2p_conn_idx() - Return the index of @conn in the platform table.
 */
static uint32_t smp2p_conn_idx(const struct smp2p_conn *conn)
{
	return (uint32_t)(conn - g_plat_cfg->conns);
}

/*
 * smp2p_entry_alloc() - Allocate a free entry slot in a connection.
 *
 * Returns a pointer to the allocated entry, or NULL if all slots are full.
 */
static struct smp2p_entry *smp2p_entry_alloc(struct smp2p_conn *conn)
{
	uint32_t i;

	for (i = 0U; i < SMP2P_ENTRIES_MAX; i++) {
		struct smp2p_entry *e = &conn->entries[i];

		if (!e->in_use) {
			memset(e, 0, sizeof(*e));
			e->in_use   = true;
			e->conn_idx = smp2p_conn_idx(conn);
			e->index    = UINT32_MAX; /* not yet in SMEM */
			return e;
		}
	}

	return NULL;
}

/* -----------------------------------------------------------------------
 * Negotiation sequence
 * -----------------------------------------------------------------------
 */

/*
 * smp2pi_negotiate() - Advance the SMP2P negotiation state machine.
 *
 * State transitions:
 *
 *   CLOSED -> INIT:
 *     Allocate the TX SMEM item, write the local version/procs header,
 *     send an interrupt to the remote processor.
 *
 *   INIT -> OPEN:
 *     Look up the RX SMEM item.  If found, read the remote version word.
 *     If the remote version is compatible, write the agreed version back
 *     to the TX header and mark the connection open.
 *
 * Returns 0 when the connection is open, -EAGAIN when still negotiating,
 * or a negative errno on hard failure.
 */
int smp2pi_negotiate(struct smp2p_conn *conn)
{
	void *tx_ptr = NULL;
	void *rx_ptr = NULL;
	size_t rx_size = 0U;
	uint32_t smem_size;
	uint32_t remote_version_word;
	uint32_t remote_ver;
	uint32_t local_version_word;
	int rc;

	if (conn->state == SMP2P_STATE_OPEN) {
		return 0;
	}

	/* ----------------------------------------------------------------
	 * CLOSED -> INIT: allocate TX SMEM item and write initial header.
	 * ----------------------------------------------------------------
	 */
	if (conn->state == SMP2P_STATE_CLOSED) {
		smem_size = SMP2P_SMEM_ITEM_SIZE((uint32_t)conn->max_entries);

		rc = qti_smem_alloc(conn->remote_host,
				    conn->smem_item_tx,
				    (size_t)smem_size,
				    &tx_ptr);
		if (rc != 0) {
			ERROR("smp2p: alloc TX item %u for host 0x%04x failed: %d\n",
			      (unsigned int)conn->smem_item_tx,
			      (unsigned int)conn->remote_host, rc);
			return rc;
		}

		conn->hdr_tx = (uintptr_t)tx_ptr;

		/*
		 * Write the initial TX header.  The identifier and procs
		 * fields are written once; version is written with the
		 * local advertisement.  entry_count is set to total=max,
		 * valid=0.
		 */
		mmio_write_32(conn->hdr_tx + SMP2P_HDR_OFF_IDENTIFIER,
			      SMP2P_IDENTIFIER);
		mmio_write_32(conn->hdr_tx + SMP2P_HDR_OFF_PROCS,
			      smp2p_mk_procs(conn->local_host,
					     conn->remote_host));
		mmio_write_32(conn->hdr_tx + SMP2P_HDR_OFF_ENTRY_COUNT,
			      smp2p_mk_entry_count(conn->max_entries, 0U));
		mmio_write_32(conn->hdr_tx + SMP2P_HDR_OFF_FLAGS, 0U);

		/* Advertise local version and requested feature flags. */
		local_version_word = smp2p_mk_version(SMP2P_VERSION,
						      SMP2P_FFLAGS_REQUESTED);
		mmio_write_32(conn->hdr_tx + SMP2P_HDR_OFF_VERSION,
			      local_version_word);

		conn->state = SMP2P_STATE_INIT;

		/* Notify remote processor of the new TX item. */
		smp2pi_send_interrupt(conn);
	}

	/* ----------------------------------------------------------------
	 * INIT: look up RX SMEM item and check remote version.
	 * ----------------------------------------------------------------
	 */
	rc = qti_smem_lookup(conn->remote_host,
			     conn->smem_item_rx,
			     QTI_SMEM_FLAG_NONE,
			     &rx_ptr, &rx_size);
	if (rc != 0) {
		/* Remote has not yet created its TX item - still waiting. */
		return -EAGAIN;
	}

	conn->hdr_rx = (uintptr_t)rx_ptr;

	/* Read the remote version word. */
	remote_version_word = mmio_read_32(conn->hdr_rx + SMP2P_HDR_OFF_VERSION);
	remote_ver = smp2p_get_version(remote_version_word);

	if (remote_ver == 0U) {
		/* Remote has not yet written its version - still waiting. */
		return -EAGAIN;
	}

	/*
	 * Negotiate: use the minimum of local and remote versions.
	 * Only version 1 is supported; reject anything else.
	 */
	if (remote_ver > SMP2P_VERSION) {
		remote_ver = SMP2P_VERSION;
	}

	if (remote_ver == 0U) {
		ERROR("smp2p: host 0x%04x version negotiation failed\n",
		      (unsigned int)conn->remote_host);
		return -ENOTSUP;
	}

	/* Write the agreed version back to the TX header. */
	local_version_word = smp2p_mk_version(remote_ver, 0U);
	mmio_write_32(conn->hdr_tx + SMP2P_HDR_OFF_VERSION,
		      local_version_word);

	/* Cache the remote entries_valid shadow. */
	conn->remote_entries_valid = smp2p_get_entries_valid(
		mmio_read_32(conn->hdr_rx + SMP2P_HDR_OFF_ENTRY_COUNT));

	conn->state = SMP2P_STATE_OPEN;

	VERBOSE("smp2p: connection to host 0x%04x open (version %u)\n",
		(unsigned int)conn->remote_host, (unsigned int)remote_ver);

	/* Notify remote that we have completed negotiation. */
	smp2pi_send_interrupt(conn);

	return 0;
}

/*
 * smp2pi_isr() - SMP2P interrupt handler / negotiate-on-interrupt path.
 *
 * Interrupt registration is disabled in this implementation.  This
 * function is retained so that the negotiate sequence can be driven
 * from a polling context or a future interrupt handler.
 *
 * When called, it advances the negotiation state machine for @conn and
 * processes any new RX entries (not implemented - RX path disabled).
 */
void smp2pi_isr(struct smp2p_conn *conn)
{
	int rc;

	if (conn == NULL) {
		return;
	}

	if (conn->state != SMP2P_STATE_OPEN) {
		rc = smp2pi_negotiate(conn);
		if ((rc != 0) && (rc != -EAGAIN)) {
			ERROR("smp2p: negotiate for host 0x%04x failed: %d\n",
			      (unsigned int)conn->remote_host, rc);
		}
		return;
	}

	/*
	 * Connection is open.  RX entry processing (register/read path)
	 * is intentionally not implemented in this driver.
	 */
}

/* -----------------------------------------------------------------------
 * TX entry management
 * -----------------------------------------------------------------------
 */

/*
 * smp2pi_find_tx_entry() - Scan the TX SMEM item for an entry by name.
 *
 * Returns the entry index (>= 0) if found, or -ENOENT.
 */
int smp2pi_find_tx_entry(struct smp2p_conn *conn, const char *name)
{
	uint32_t valid;
	uint32_t i;
	uintptr_t entry_base;
	char entry_name[SMP2P_NAME_STRING_LEN];

	if (conn->hdr_tx == 0UL) {
		return -ENOENT;
	}

	valid = (uint32_t)smp2p_get_entries_valid(
		mmio_read_32(conn->hdr_tx + SMP2P_HDR_OFF_ENTRY_COUNT));

	for (i = 0U; i < valid; i++) {
		uint32_t j;

		entry_base = conn->hdr_tx + SMP2P_HDR_SIZE +
			     (uintptr_t)(i * SMP2P_ENTRY_SIZE);

		/* Read the 16-byte name field word by word. */
		for (j = 0U; j < SMP2P_NAME_STRING_LEN / 4U; j++) {
			uint32_t w = mmio_read_32(entry_base +
						  SMP2P_ENTRY_OFF_NAME +
						  j * 4U);
			memcpy(&entry_name[j * 4U], &w, sizeof(w));
		}
		entry_name[SMP2P_NAME_STRING_LEN - 1U] = '\0';

		if (strncmp(entry_name, name, SMP2P_NAME_STRING_LEN) == 0) {
			return (int)i;
		}
	}

	return -ENOENT;
}

/*
 * smp2pi_add_tx_entry() - Append a new entry to the TX SMEM item.
 *
 * Writes the entry name into the next free slot and increments
 * entries_valid.  Returns the new entry index on success.
 */
int smp2pi_add_tx_entry(struct smp2p_conn *conn, struct smp2p_entry *entry)
{
	uint32_t entry_count_word;
	uint16_t total;
	uint16_t valid;
	uintptr_t entry_base;
	uint32_t j;
	uint32_t w;

	if (conn->hdr_tx == 0UL) {
		return -EIO;
	}

	entry_count_word = mmio_read_32(conn->hdr_tx + SMP2P_HDR_OFF_ENTRY_COUNT);
	total = smp2p_get_entries_total(entry_count_word);
	valid = smp2p_get_entries_valid(entry_count_word);

	if (valid >= total) {
		return -ENOMEM;
	}

	entry_base = conn->hdr_tx + SMP2P_HDR_SIZE +
		     (uintptr_t)((uint32_t)valid * SMP2P_ENTRY_SIZE);

	/* Write the name field word by word. */
	for (j = 0U; j < SMP2P_NAME_STRING_LEN / 4U; j++) {
		memcpy(&w, &entry->name[j * 4U], sizeof(w));
		mmio_write_32(entry_base + SMP2P_ENTRY_OFF_NAME + j * 4U, w);
	}

	/* Initialise data to zero. */
	mmio_write_32(entry_base + SMP2P_ENTRY_OFF_DATA, 0U);

	/* Increment entries_valid. */
	mmio_write_32(conn->hdr_tx + SMP2P_HDR_OFF_ENTRY_COUNT,
		      smp2p_mk_entry_count(total, (uint16_t)(valid + 1U)));

	entry->index = (uint32_t)valid;

	return (int)valid;
}

/* -----------------------------------------------------------------------
 * Public API
 * -----------------------------------------------------------------------
 */

/*
 * smp2p_out_open() - Open an outbound SMP2P entry.
 *
 * See include/drivers/qti/smp2p/smp2p.h for the full contract.
 */
int smp2p_out_open(uint16_t remote_host,
		   const char *name,
		   struct smp2p_entry **entry)
{
	struct smp2p_conn *conn;
	struct smp2p_entry *e;
	size_t name_len;
	int rc;

	if ((name == NULL) || (entry == NULL)) {
		return -EINVAL;
	}

	name_len = strlen(name);
	if ((name_len == 0U) || (name_len >= SMP2P_NAME_STRING_LEN)) {
		return -EINVAL;
	}

	conn = smp2p_conn_by_host(remote_host);
	if (conn == NULL) {
		return -ENOENT;
	}

	/* Advance negotiation if not yet open. */
	if (conn->state != SMP2P_STATE_OPEN) {
		rc = smp2pi_negotiate(conn);
		/*
		 * -EAGAIN is acceptable here: the connection is still
		 * negotiating.  We allocate the entry slot now so that
		 * smp2p_out_update() can be called immediately; it returns
		 * -EAGAIN until the connection opens and the entry has been
		 * written to SMEM.
		 */
		if ((rc != 0) && (rc != -EAGAIN)) {
			return rc;
		}
	}

	/* Check for duplicate name in the SMEM TX item. */
	if (conn->state == SMP2P_STATE_OPEN) {
		rc = smp2pi_find_tx_entry(conn, name);
		if (rc >= 0) {
			return -EEXIST;
		}
	}

	/* Check for duplicate name in the local entry pool. */
	{
		uint32_t i;

		for (i = 0U; i < SMP2P_ENTRIES_MAX; i++) {
			struct smp2p_entry *slot = &conn->entries[i];

			if (slot->in_use &&
			    (strncmp(slot->name, name,
				     SMP2P_NAME_STRING_LEN) == 0)) {
				return -EEXIST;
			}
		}
	}

	/* Allocate a local entry slot. */
	e = smp2p_entry_alloc(conn);
	if (e == NULL) {
		return -ENOMEM;
	}

	/* Copy the name into the entry. */
	memset(e->name, 0, SMP2P_NAME_STRING_LEN);
	memcpy(e->name, name, name_len);

	/* If the connection is already open, write the entry to SMEM now. */
	if (conn->state == SMP2P_STATE_OPEN) {
		rc = smp2pi_add_tx_entry(conn, e);
		if (rc < 0) {
			e->in_use = false;
			return rc;
		}

		/* Notify remote of the new entry. */
		smp2pi_send_interrupt(conn);
	}

	*entry = e;

	VERBOSE("smp2p: opened entry '%s' -> host 0x%04x (conn state %d)\n",
		name, (unsigned int)remote_host, (int)conn->state);

	return 0;
}

/*
 * smp2p_out_update() - Update bits in an outbound SMP2P entry.
 *
 * See include/drivers/qti/smp2p/smp2p.h for the full contract.
 */
int smp2p_out_update(struct smp2p_entry *entry, uint32_t value)
{
	struct smp2p_conn *conn;
	uintptr_t data_addr;
	int rc;

	if (entry == NULL) {
		return -EINVAL;
	}

	if (!entry->in_use) {
		return -EINVAL;
	}

	if (g_plat_cfg == NULL) {
		return -ENODEV;
	}

	if (entry->conn_idx >= g_plat_cfg->num_conns) {
		return -EINVAL;
	}

	conn = &g_plat_cfg->conns[entry->conn_idx];

	/* If not yet open, perform negotiation. */
	if (conn->state != SMP2P_STATE_OPEN) {
		rc = smp2pi_negotiate(conn);
		if (rc != 0) {
			/* -EAGAIN: still negotiating, caller must retry. */
			return rc;
		}
	}

	/*
	 * The connection is open.  If this entry has not yet been written
	 * to SMEM (index == UINT32_MAX), do it now.
	 */
	if (entry->index == UINT32_MAX) {
		rc = smp2pi_add_tx_entry(conn, entry);
		if (rc < 0) {
			return rc;
		}
	}

	/* The update must never be reported as done unless it reaches SMEM. */
	if (entry->index == UINT32_MAX) {
		return -EAGAIN;
	}

	/* Compute the address of the data field in SMEM. */
	data_addr = conn->hdr_tx + SMP2P_HDR_SIZE +
		    (uintptr_t)(entry->index * SMP2P_ENTRY_SIZE) +
		    SMP2P_ENTRY_OFF_DATA;

	/* Write the new value using mmio. */
	mmio_write_32(data_addr, value);

	/* Trigger the remote processor. */
	smp2pi_send_interrupt(conn);

	return 0;
}

/* -----------------------------------------------------------------------
 * Driver initialisation
 * -----------------------------------------------------------------------
 */

/*
 * smp2p_init() - Initialise the SMP2P driver.
 *
 * Obtains the platform configuration and starts the negotiation sequence
 * for every configured connection.
 */
void smp2p_init(void)
{
	uint32_t i;
	int rc;

	g_plat_cfg = smp2p_plat_get_cfg();
	if (g_plat_cfg == NULL) {
		ERROR("smp2p: no platform configuration\n");
		return;
	}

	for (i = 0U; i < g_plat_cfg->num_conns; i++) {
		struct smp2p_conn *conn = &g_plat_cfg->conns[i];

		if (!conn->in_use) {
			continue;
		}

		rc = smp2pi_negotiate(conn);
		if ((rc != 0) && (rc != -EAGAIN)) {
			ERROR("smp2p: initial negotiate for host 0x%04x failed: %d\n",
			      (unsigned int)conn->remote_host, rc);
		}
	}
}
