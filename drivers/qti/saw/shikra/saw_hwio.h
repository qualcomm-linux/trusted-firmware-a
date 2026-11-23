/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Shikra SAW4 SPM and AVS register definitions used during initialization.
 */

#ifndef SAW_HWIO_H
#define SAW_HWIO_H

#include <shikra_def.h>

/* Silver SPM sequencer, coordinated with the CPU power-collapse sequence. */
#define SILVER_SAW4_SRM_BASE		(QTI_APSS_HM_BASE + 0x00900000U)
#define SILVER_SAW4_SRM_CTL		(SILVER_SAW4_SRM_BASE + 0x0U)
#define SILVER_SAW4_CFG			(SILVER_SAW4_SRM_BASE + 0xcU)
#define SILVER_SAW4_CFG_CLK_DIV_BMSK	0x1fU
#define SILVER_SAW4_CFG_CLK_DIV_SHFT	0U
#define SILVER_SAW4_SRM_PMIC_DATA_n(n)	(SILVER_SAW4_SRM_BASE + 0x40U + (0x4U * (n)))

#define HWIO_SAW4_AVS_CTL_ADDR(x)		((x) + 0x104U)

#define HWIO_SAW4_AVS_CTL_VLVL_STEP_DN_BMSK	0xff000000UL
#define HWIO_SAW4_AVS_CTL_VLVL_STEP_DN_SHFT	24U
#define HWIO_SAW4_AVS_CTL_VLVL_STEP_UP_BMSK	0xff0000UL
#define HWIO_SAW4_AVS_CTL_VLVL_STEP_UP_SHFT	16U
#define HWIO_SAW4_AVS_CTL_CPR_RAMP_EN_BMSK	0x8000U
#define HWIO_SAW4_AVS_CTL_CPR_RAMP_EN_SHFT	15U
#define HWIO_SAW4_AVS_CTL_VCTL_RAMP_EN_BMSK	0x4000U
#define HWIO_SAW4_AVS_CTL_VCTL_RAMP_EN_SHFT	14U
#define HWIO_SAW4_AVS_CTL_TMR_CLK_DIV_BMSK	0x1f00U
#define HWIO_SAW4_AVS_CTL_TMR_CLK_DIV_SHFT	8U
#define HWIO_SAW4_AVS_CTL_VLVL_WIDTH_BMSK	0x20U
#define HWIO_SAW4_AVS_CTL_VLVL_WIDTH_SHFT	5U
#define HWIO_SAW4_AVS_CTL_CTL_SEL_BMSK		0x10U
#define HWIO_SAW4_AVS_CTL_CTL_SEL_SHFT		4U
#define HWIO_SAW4_AVS_CTL_EN_BMSK		0x1U
#define HWIO_SAW4_AVS_CTL_EN_SHFT		0U

/* shikra has a single AVS rail (APC0). */
#define SAW_AVS_BASE_ADDR			0x0F900800U

#endif /* SAW_HWIO_H */
