/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef QTI_NOC_HW_TYPE_H
#define QTI_NOC_HW_TYPE_H

#include "noc_error.h"

extern struct noc_hw qnoc_4_0;

/* NOC SidebandManager HW Register Offsets */
extern struct noc_sideband_hw qnoc_sb_4_0_l;
extern struct noc_sideband_hw qnoc_sb_4_0;
extern struct noc_sideband_hw qnoc_sb_4_0_2l;
extern struct noc_sideband_hw qnoc_sb_4_0_2;
extern struct noc_sideband_hw qnoc_sb_4_0_3l;
extern struct noc_sideband_hw qnoc_sb_4_0_3;

/* NOC Msi HW Register Offsets */
extern struct noc_msi_hw qnoc_msi_1_0;

/* NOC Point-Of-Coherency HW Register Offsets - with errloguser */
extern struct noc_poc_hw qnoc_poc_1_0;

/* NOC Point-Of-Coherency HW Register Offsets - without errloguser */
extern struct noc_poc_hw qnoc_poc_1_0_l;

/* NOC Point-Of-Coherency HW Register Offsets - with errlogmisc (HSCNOC V2) */
extern struct noc_poc_hw qnoc_poc_1_0_hscnoc_v2;

#endif /* QTI_NOC_HW_TYPE_H */
