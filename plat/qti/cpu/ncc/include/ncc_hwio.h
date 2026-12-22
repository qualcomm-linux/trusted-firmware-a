/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * NCC (Next-generation CPU Cluster) hardware register definitions for Nord.
 *
 * Defines the NCC0 architecture register addresses, bit-field masks/shifts,
 * and LPM state identifiers used by qcom_ncc_psci.c to program the NCC LPM
 * permission bits.
 *
 * The addresses and fields below match the Nord PSCI HWIO definitions in
 * TZ.XF.5.34 (NCC architecture base 0x19880000, register offsets 0x260,
 * 0x290 and the per-cluster stride of 0x01000000).
 */

#ifndef NCC_HWIO_H
#define NCC_HWIO_H

#include <stdint.h>

/* --------------------------------------------------------------------------
 * NCC cluster topology
 * -------------------------------------------------------------------------- */

/*
 * Physical stride between consecutive NCC cluster register banks.
 */
#define NCC_CLUSTER_STRIDE		(0x01000000ULL)

/* --------------------------------------------------------------------------
 * NCC0 architecture register base addresses (cluster 0).
 * Cluster N base = NCC0_NCC_NCC_ARCH_0_BASE + N * NCC_CLUSTER_STRIDE
 *
 * -------------------------------------------------------------------------- */
#define NCC0_NCC_NCC_ARCH_0_BASE	(0x19880000ULL)

/*
 * NCC_PWR_CFG1 – core and cluster LPM permission register.
 * Controls OK2ENTERC3/C4 (per-core) and OK2ENTERCL3/CL4 (per-cluster) bits.
 */
#define NCC0_NCC_NCC_ARCH_0_NCC_PWR_CFG1 \
	(NCC0_NCC_NCC_ARCH_0_BASE + 0x0290ULL)

/*
 * NCC_BOOT_CFG1 – cluster boot/power configuration register.
 * Controls OK2ENTERCL5 (cluster CL5 permission) bit.
 */
#define NCC0_NCC_NCC_ARCH_0_NCC_BOOT_CFG1 \
	(NCC0_NCC_NCC_ARCH_0_BASE + 0x0260ULL)

/* Cluster power sequencer and NCC debug register windows (Nord HWIO). */
#define NCC_CLUSTER_LPM_CTRL_BASE	(0x18878000ULL)
#define NCC_CLUSTER_LPM_CTRL_CL5_TRIG_CTRL	0x0040U
#define NCC_CLUSTER_LPM_CTRL_DBG_PWRUP_WAKE_CFG	0x0080U
#define NCC_CLUSTER_LPM_CTRL_SS_LPM_MODE	0x0400U
#define NCC_SS_LPM_MODE_SS1_EN		(1U << 0U)
#define NCC_SS_LPM_MODE_SS2_EN		(1U << 1U)
#define NCC_SS_LPM_MODE_SS3_EN		(1U << 2U)
#define NCC_SS_LPM_MODE_MASK		(NCC_SS_LPM_MODE_SS1_EN | \
					 NCC_SS_LPM_MODE_SS2_EN | \
					 NCC_SS_LPM_MODE_SS3_EN)

/* GIC sleep sequencer handshake with the APSS RSC. */
#define NCC_GICSLP_CTRL			0x17750800U
#define NCC_GICSLP_DISABLE_EXT_INTF	(1U << 2U)
#define NCC_GICSLP_SEQ_CFG0		0x188a0088U
#define NCC_GICSLP_SEQ_EN			(1U << 0U)

/* CPU LLCC slice (SCID 1), from Nord TRP register definitions. */
#define NCC_LLCC_TRP_BASE			0x21400000U
#define NCC_LLCC_CPU_SCID			1U
#define NCC_LLCC_SCID_STRIDE		0x1000U
#define NCC_LLCC_ACT_CTRL			0x0U
#define NCC_LLCC_STATUS			0x4U
#define NCC_LLCC_ACT_TRIGGER		(1U << 0U)
#define NCC_LLCC_ACTIVATE			(1U << 1U)
#define NCC_LLCC_DEACTIVATE		(2U << 1U)
#define NCC_LLCC_STATUS_ACTIVE		(1U << 0U)
#define NCC_LLCC_STATUS_DEACTIVE		(1U << 1U)
#define NCC_NCC_UDBG_BASE		(0x19830000ULL)
#define NCC_NCC_UDBG_HID34_EL3		0x00F8U

/* Secure and non-secure MPAM register windows (Nord HWIO). */
#define NCC_MPAM_S_LLC0_BASE		(0x19860000ULL)
#define NCC_MPAM_S_LLC3_BASE		(0x19863000ULL)
#define NCC_MPAM_NS_LLC0_BASE		(0x19870000ULL)
#define NCC_MPAM_NS_LLC3_BASE		(0x19873000ULL)
#define NCC_MPAM_PART_SEL		0x0100U
#define NCC_MPAM_PRI			0x0400U
#define NCC_MPAM_SLC_SCID		0x0000U

/* NCC_PWR_CFG1 software-off controls, set after CL5 exit. */
#define NCC_PWR_CFG1_OK2SWOFFCAGSRAM	(1ULL << 44)
#define NCC_PWR_CFG1_OK2SWOFFCAGLOGIC	(1ULL << 43)
#define NCC_PWR_CFG1_OK2SWOFFCPUSRAM	(1ULL << 38)
#define NCC_PWR_CFG1_OK2SWOFFCPULOGIC	(1ULL << 37)

/* NCC_BOOT_CFG1 controls. */
#define NCC_BOOT_CFG1_SKIPARCHRESTORE	(1ULL << 0)

/* HID34_EL3 cluster power-management override. */
#define NCC_HID34_CAGPSML3CGOVRRIDE	(1U << 11)

/* MPAM fields used by the downstream CL5 exit restore sequence. */
#define NCC_MPAM_PARTID_SEL_MASK	0xFFU
#define NCC_MPAM_SLC_SCID_MASK		0x3FU
#define NCC_MPAM_PRI_DSPRI_MASK		(0x3U << 16)

/* --------------------------------------------------------------------------
 * NCC_PWR_CFG1 bit-field definitions
 *
 * Per-core C3/C4 LPM permission bits (bits[7:0] = core mask):
 *   OK2ENTERC3: allow core to enter C3 (clock-gated)
 *   OK2ENTERC4: allow core to enter the NCC C4 LPM
 *
 * Per-cluster CL3/CL4 LPM permission bits:
 *   OK2ENTERCL3: allow cluster to enter CL3
 *   OK2ENTERCL4: allow cluster to enter the NCC CL4 LPM
 *
 * -------------------------------------------------------------------------- */
#define OK2ENTERC3_SHIFT	0U
#define OK2ENTERC3_MASK		0xFFU
#define OK2ENTERC4_SHIFT	8U
#define OK2ENTERC4_MASK		0xFFU
#define OK2ENTERCL3_SHIFT	17U
#define OK2ENTERCL3_MASK	0x1U
#define OK2ENTERCL4_SHIFT	18U
#define OK2ENTERCL4_MASK	0x1U

/* --------------------------------------------------------------------------
 * NCC_BOOT_CFG1 bit-field definitions
 *
 * OK2ENTERCL5: allow cluster to enter CL5 (fully powered off).
 *
 * -------------------------------------------------------------------------- */
#define OK2ENTERCL5_SHIFT	10U
#define OK2ENTERCL5_MASK	0x1U

/* --------------------------------------------------------------------------
 * NCC LPM state identifiers.
 *
 * Internal register-helper selectors, independent of PSCI local-state values.
 * Both CPU_OFF and CPU_SUSPEND translate their coordinated states to these
 * selectors before programming NCC registers.
 *
 * Note: STATE_C4 and STATE_CL4 share the same numeric value (6) because
 * they are used in separate switch statements (core vs cluster context).
 * -------------------------------------------------------------------------- */
#define STATE_C3	(5U)
#define STATE_C4	(6U)
#define STATE_CL4	(6U)
#define STATE_CL5	(7U)

#endif /* NCC_HWIO_H */
