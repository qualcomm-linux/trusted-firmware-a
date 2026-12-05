/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * RIMPS: Silver/Gold/L3 CPU PLL bring-up plus the full OSM/DCVS runtime
 * (CPUCP/RIMPS firmware load, VPP-derived LUT/ACD/BCL programming,
 * automatic APM, and enabling all three OSM domains).
 */

#ifndef QTI_RIMPS_H
#define QTI_RIMPS_H

/*
 * One-time boot init: enables the Silver, Gold and L3 CPU PLLs and switches
 * each domain's mux onto its PLL at a safe cold-boot frequency.
 */
void rimps_cpu_pll_init(void);

/*
 * One-time OSM/DCVS bring-up: loads the CPUCP firmware, derives each domain's
 * LUT/ACD/BCL configuration from VPP, configures automatic APM, and enables
 * the L3, Silver and Gold OSM domains with an initial perf-state request.
 * Requires vpp_init() to have populated the voltage plans.
 */
void rimps_dcvs_init(void);

#endif /* QTI_RIMPS_H */
