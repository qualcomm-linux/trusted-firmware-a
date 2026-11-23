/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * SMP2P - Platform configuration interface
 *
 * The platform layer (plat/qti/common/src/qti_smp2p_config.c) provides
 * the static table of SMP2P connections and the initialisation entry point.
 * The driver core calls smp2p_plat_get_cfg() to obtain the table.
 */

#ifndef SMP2P_PLAT_H
#define SMP2P_PLAT_H

#include <stdint.h>

#include "smp2p_internal.h"

/*
 * struct smp2p_plat_cfg - platform-supplied SMP2P configuration table.
 *
 * @conns:      Pointer to an array of smp2p_conn descriptors.
 *              The driver writes runtime state (state, hdr_tx, hdr_rx, …)
 *              into these structs, so the array must be in read-write memory.
 * @num_conns:  Number of entries in @conns.
 */
struct smp2p_plat_cfg {
	struct smp2p_conn *conns;
	uint32_t           num_conns;
};

/*
 * smp2p_plat_get_cfg() - Return the platform SMP2P configuration.
 *
 * Called once by smp2p_init() during driver initialisation.
 * The returned pointer must remain valid for the lifetime of the system.
 *
 * Return: pointer to the platform configuration, never NULL.
 */
const struct smp2p_plat_cfg *smp2p_plat_get_cfg(void);

#endif /* SMP2P_PLAT_H */
