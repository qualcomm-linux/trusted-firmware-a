/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef QTI_PLATFORM_PM_H
#define QTI_PLATFORM_PM_H

/*----------------------------------------------------------------------------*/
/* Power-related macros */
/*----------------------------------------------------------------------------*/

#define QTI_PWR_LVL0 MPIDR_AFFLVL0
#define QTI_PWR_LVL1 MPIDR_AFFLVL1
#define QTI_PWR_LVL2 MPIDR_AFFLVL2
#define QTI_PWR_LVL3 MPIDR_AFFLVL3

/*
 *  Macros for local power states encoded by State-ID field
 *  within the power-state parameter.
 */
/* Local power state for power domains in Run state. */
#define QTI_LOCAL_STATE_RUN 0
/*
 * Local power state for clock-gating. Valid only for CPU and not cluster power
 * domains
 */
#define QTI_LOCAL_STATE_STB 1
/*
 * Local power state for retention. Valid for CPU and cluster power
 * domains
 */
#define QTI_LOCAL_STATE_RET 15
/*
 * Local power state for OFF/power down. Valid for CPU, cluster, RSC and PDC
 * power domains
 */
#define QTI_LOCAL_STATE_OFF 16
/*
 * Local power state for DEEPOFF/power rail down. Valid for CPU, cluster and RSC
 * power domains
 */
#define QTI_LOCAL_STATE_DEEPOFF 17

/* Context-retaining NCC LPM substates, all within the PSCI retention range.
 * Keep core C4 at least as deep as cluster CL4/CL5 for OS-initiated checks.
 */
#define QTI_NORD_LOCAL_STATE_C3	2
#define QTI_NORD_LOCAL_STATE_C4	QTI_LOCAL_STATE_RET
#define QTI_NORD_LOCAL_STATE_CL4	4
#define QTI_NORD_LOCAL_STATE_CL5	QTI_LOCAL_STATE_RET
/* SS1 retains CPU context and is selected by the system LPM controller. */
#define QTI_NORD_LOCAL_STATE_SS1	5
/* Eight SS3 variants retain CPU context. Offset encodes PDC/LLCC choices. */
#define QTI_NORD_LOCAL_STATE_SS3_BASE	6
#define QTI_NORD_LOCAL_STATE_SS3_LAST	13

/*
 * This macro defines the deepest retention state possible. A higher state
 * id will represent an invalid or a power down state.
 */
#define PLAT_MAX_RET_STATE QTI_LOCAL_STATE_RET

/*
 * This macro defines the deepest power down states possible. Any state ID
 * higher than this is invalid.
 */
#define PLAT_MAX_OFF_STATE QTI_LOCAL_STATE_DEEPOFF

/*----------------------------------------------------------------------------*/
/* PSCI power domain topology definitions */
/*----------------------------------------------------------------------------*/
/*
 * nord has 18 physical cores distributed across 3 clusters (6 cores per
 * cluster).
 */
#define PLAT_CLUSTER_COUNT 3
#define PLAT_CORE_COUNT_PER_CLUSTER 6
#define PLAT_MAX_PWR_LVL 2

/* The QTI power domain tree descriptor */
#define PLAT_TREE_DESC              \
{                                   \
	1, /* Overall CX Rail */    \
	PLAT_CLUSTER_COUNT,         \
	6, /* 6 cores in cluster 0 */ \
	6, /* 6 cores in cluster 1 */ \
	6, /* 6 cores in cluster 2 */ \
}

#define PLATFORM_CORE_COUNT 18

/* Define indexes of qti_power_domain_tree_desc */
#define PLAT_RAIL_COUNT_IDX (0U)
#define PLAT_CLUSTER_COUNT_IDX (1U)
#define PLAT_CLUSTER_CORE_COUNT_START_IDX (2U)

#define PLAT_QTI_PSCI_FIELD_WIDTHS	{ 4U, 4U, 8U }

#endif /* QTI_PLATFORM_PM_H */
