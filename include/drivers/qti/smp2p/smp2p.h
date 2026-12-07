/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * Qualcomm Shared Memory Point-to-Point (SMP2P) - Public API
 *
 * SMP2P provides a lightweight, 32-bit signalling channel between two
 * processors over a shared SMEM item.  Each channel is identified by a
 * (remote-host, entry-name) pair.  The local side allocates the outbound
 * SMEM item and negotiates the protocol version with the remote side before
 * any data exchange can occur.
 *
 * Exposed API (outbound / TX direction only):
 *
 *   smp2p_out_open()    - Open an outbound SMP2P entry.
 *   smp2p_out_update() - Atomically update bits in an open entry.
 */

#ifndef SMP2P_H
#define SMP2P_H

#include <stdint.h>

/*
 * struct smp2p_entry - opaque handle for an outbound SMP2P entry.
 *
 * Callers must treat this as an opaque pointer obtained from
 * smp2p_out_open().  The internal layout is defined in smp2p_internal.h
 * and must not be accessed directly.
 */
struct smp2p_entry;

/*
 * smp2p_out_open() - Open an outbound SMP2P entry.
 *
 * @remote_host: [in]  SMEM host identifier of the remote subsystem.
 *                     Must be a valid host ID constructed with
 *                     qti_smem_host_id() (e.g. for MPSS, CDSP, LMCU).
 *                     Must match a connection registered via the platform
 *                     configuration.
 * @name:        [in]  Entry name string, at most SMP2P_NAME_STRING_LEN - 1
 *                     bytes.  Must be unique among outbound entries to
 *                     @remote_host.
 * @entry:       [out] Receives a pointer to the allocated entry handle on
 *                     success.  The handle remains valid until the system
 *                     is reset.
 *
 * Allocates the outbound SMEM item for the given remote processor if it has
 * not been allocated yet, performs the SMP2P version negotiation, and
 * registers the named entry in the outbound table.
 *
 * If the connection to the remote processor is not yet open (negotiation
 * pending), the function initiates negotiation and returns 0.  The caller
 * may call smp2p_out_update() immediately; it returns -EAGAIN until the
 * connection transitions to the open state.
 *
 * Return:
 *   0        success
 *  -EINVAL   @name is NULL, or @name is empty / too long
 *  -ENOENT   @remote_host does not match any registered connection
 *  -EEXIST   an entry with the same @name already exists for @remote_host
 *  -ENOMEM   no free entry slots in the outbound SMEM item
 *  -EIO      SMEM metadata is corrupted
 */
int smp2p_out_open(uint16_t remote_host,
		   const char *name,
		   struct smp2p_entry **entry);

/*
 * smp2p_out_update() - Update bits in an open outbound SMP2P entry.
 *
 * @entry: [in] Entry handle obtained from smp2p_out_open().
 * @value: [in] New 32-bit value to write to the entry.
 *
 * Writes @value to the entry's data field in SMEM and triggers an
 * interrupt to the remote processor via IPCC.
 *
 * If the connection is not yet open, negotiation is performed first.  If
 * negotiation is still in progress, or the update could not be written to
 * SMEM, -EAGAIN is returned and the caller must retry the update.
 *
 * Return:
 *   0        success, the value was written to SMEM
 *  -EAGAIN   negotiation pending or update not written, retry later
 *  -EINVAL   @entry is NULL or invalid
 *  -ENODEV   SMP2P driver is not initialised
 */
int smp2p_out_update(struct smp2p_entry *entry,
		      uint32_t value);

/*
 * smp2p_init() - Initialise the SMP2P driver.
 *
 * Must be called after qti_smem_init() and qti_ipcc_init().
 * Iterates over all platform-configured connections and starts the
 * negotiation sequence for each one.
 */
#if QTI_SMP2P_ENABLED
void smp2p_init(void);
#else
static inline void smp2p_init(void)
{
}
#endif /* QTI_SMP2P_ENABLED */

#endif /* SMP2P_H */
