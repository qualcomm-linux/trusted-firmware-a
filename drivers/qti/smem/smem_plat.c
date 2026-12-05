/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * Qualcomm Shared Memory (SMEM) - TFA platform integration
 *
 */
#include <errno.h>

#include <lib/mmio.h>

#include "smem.h"
#include "smem_plat.h"


/* -----------------------------------------------------------------------
 * SMEM target-info TLV definitions
 * -----------------------------------------------------------------------
 */

/** Magic identifier for the SMEM target-info block ("SIII" LE). */
#define SMEM_TARG_INFO_IDENTIFIER       0x49494953U

/** TLV type identifier for the SMEM hosts list ("SH" LE). */
#define SMEM_TARG_INFO_HOSTS_IDENTIFIER 0x4853U

/**
 * Maximum size of the target-info block used for TLV bounds checking.
 * The block lives in the last 4 KB of SMEM (the TOC page).
 */
#define SMEM_TARG_INFO_MAX_SIZE         4096U

/*
 * SMEM target-info block wire layout (little-endian).
 *
 * Located at the physical address encoded in the WONCE registers.
 * Immediately followed by smem_num_tlvs instances of smem_targ_info_tlv.
 *
 * Offsets:
 *   0x00  identifier      uint32  magic ("SIII")
 *   0x04  smem_size       uint32  total SMEM size in bytes
 *   0x08  smem_base_phys  uint64  SMEM physical base address
 *   0x10  smem_max_items  uint16  maximum SMEM item count
 *   0x12  smem_num_tlvs   uint16  number of TLV entries that follow
 */
#define SMEM_TARG_INFO_OFF_IDENTIFIER   0x00U
#define SMEM_TARG_INFO_OFF_SMEM_SIZE    0x04U
#define SMEM_TARG_INFO_OFF_MAX_ITEMS    0x10U  /* uint16 */
#define SMEM_TARG_INFO_OFF_NUM_TLVS     0x12U  /* uint16 */
#define SMEM_TARG_INFO_HDR_SIZE         0x14U  /* sizeof(smem_targ_info) */

/*
 * TLV entry header wire layout (little-endian).
 *
 *   0x00  tlv_type    uint16  TLV type identifier
 *   0x02  tlv_length  uint16  length of the value payload in bytes
 *
 * The value payload (tlv_length bytes) follows immediately after the header.
 */
#define SMEM_TARG_TLV_OFF_TYPE    0x00U  /* uint16 */
#define SMEM_TARG_TLV_OFF_LENGTH  0x02U  /* uint16 */
#define SMEM_TARG_TLV_HDR_SIZE    0x04U  /* sizeof(smem_targ_info_tlv) */

/* -----------------------------------------------------------------------
 * Internal helpers
 * -----------------------------------------------------------------------
 */

/*
 * smem_wonce_read_pa() - Read the SMEM target-info PA from WONCE registers.
 *
 * Reads two 32-bit WONCE registers and assembles the 64-bit physical address
 * of the SMEM target-info block.  The encoding matches the write performed
 * by the SMEM target initialisation:
 *
 *   targ_info_phy_addr = *wonce_reg_addrs[0] |
 *                        (uint64)*wonce_reg_addrs[1] << 32
 *
 * @pa_out: receives the 64-bit target-info physical address.
 *
 * Return: 0 on success, -ENODEV if the PA is zero (WONCE not programmed).
 */
static int smem_wonce_read_pa(uint64_t *pa_out)
{
	uint32_t lo;
	uint32_t hi;
	uint64_t pa;

	lo = mmio_read_32(QTI_SMEM_WONCE_LO);
	hi = mmio_read_32(QTI_SMEM_WONCE_HI);

	pa = ((uint64_t)hi << 32U) | (uint64_t)lo;
	if (pa == 0U) {
		ERROR("smem_plat: WONCE registers not programmed\n");
		return -ENODEV;
	}

	*pa_out = pa;
	return 0;
}

/*
 * smem_targ_info_read() - Parse the SMEM target-info block.
 *
 * Validates the magic identifier, extracts smem_size and smem_max_items,
 * then scans the TLV list for the hosts-list TLV
 * (SMEM_TARG_INFO_HOSTS_IDENTIFIER).  When found, plat_info->hosts is set
 * to point directly at the TLV payload (hosts_va) inside the SMEM region.
 * No copy is made; the pointer is valid for the lifetime of the driver
 * because SMEM is statically mapped 1:1 (PA == VA) in TFA.
 *
 * @targ_info_va: virtual address of the target-info block
 * @plat_info:    platform info struct to populate
 *
 * Return: 0 on success, -EIO if the block is invalid.
 */
static int smem_targ_info_read(uintptr_t targ_info_va,
			       struct qti_smem_plat_info *plat_info)
{
	uint32_t  magic;
	uint32_t  sz;
	uint32_t  w;
	uint16_t  max_items;
	uint16_t  num_tlvs;
	uintptr_t tlv_va;
	uintptr_t tlv_end;
	uint16_t  tlv_idx;

	/* Validate magic ("SIII" LE = 0x49494953) */
	magic = mmio_read_32(targ_info_va + SMEM_TARG_INFO_OFF_IDENTIFIER);
	if (magic != SMEM_TARG_INFO_IDENTIFIER) {
		ERROR("smem_plat: bad target-info magic 0x%08x\n",
		      (unsigned int)magic);
		return -EIO;
	}

	sz = mmio_read_32(targ_info_va + SMEM_TARG_INFO_OFF_SMEM_SIZE);

	/*
	 * smem_max_items (uint16) and smem_num_tlvs (uint16) are adjacent;
	 * read as one 32-bit word and split (little-endian layout):
	 *   bits [15:0]  = smem_max_items
	 *   bits [31:16] = smem_num_tlvs
	 */
	w         = mmio_read_32(targ_info_va + SMEM_TARG_INFO_OFF_MAX_ITEMS);
	max_items = (uint16_t)(w & 0xffffU);
	num_tlvs  = (uint16_t)(w >> 16U);

	if ((sz == 0U) || (max_items == 0U)) {
		ERROR("smem_plat: invalid target-info "
		      "(sz=%u max_items=%u)\n",
		      (unsigned int)sz, (unsigned int)max_items);
		return -EIO;
	}

	plat_info->max_items = max_items;
	plat_info->smem_size = (size_t)sz;

	/* Scan TLVs for the hosts-list entry */
	tlv_va  = targ_info_va + SMEM_TARG_INFO_HDR_SIZE;
	tlv_end = targ_info_va + SMEM_TARG_INFO_MAX_SIZE;

	for (tlv_idx = 0U; tlv_idx < num_tlvs; tlv_idx++) {
		uint16_t tlv_type;
		uint16_t tlv_len;
		size_t   tlv_total;
		uint32_t tlv_hdr;

		if (tlv_va + SMEM_TARG_TLV_HDR_SIZE > tlv_end)
			break;

		/*
		 * tlv_type (uint16) and tlv_length (uint16) are adjacent;
		 * read as one 32-bit word (little-endian layout):
		 *   bits [15:0]  = tlv_type
		 *   bits [31:16] = tlv_length
		 */
		tlv_hdr  = mmio_read_32(tlv_va + SMEM_TARG_TLV_OFF_TYPE);
		tlv_type = (uint16_t)(tlv_hdr & 0xffffU);
		tlv_len  = (uint16_t)(tlv_hdr >> 16U);

		tlv_total = SMEM_TARG_TLV_HDR_SIZE + (size_t)tlv_len;
		if (tlv_va + tlv_total > tlv_end)
			break;

		if (tlv_type == SMEM_TARG_INFO_HOSTS_IDENTIFIER) {
			uintptr_t hosts_va;
			uint16_t  n;

			/* tlv_length must be a multiple of sizeof(uint16_t) */
			if ((tlv_len % (uint16_t)sizeof(uint16_t)) != 0U)
				break;

			n        = tlv_len / (uint16_t)sizeof(uint16_t);
			hosts_va = tlv_va + SMEM_TARG_TLV_HDR_SIZE;

			/*
			 * Cache hosts_va directly into plat_info->hosts.
			 * The pointer is valid for the lifetime of the driver
			 * because SMEM is statically mapped 1:1 (PA == VA).
			 */
			plat_info->hosts = (const uint16_t *)hosts_va;
			plat_info->num_hosts = n;
			break;
		}

		/* Advance to the next TLV */
		tlv_va += tlv_total;
	}

	return 0;
}


/* -----------------------------------------------------------------------
 * Public interface
 * -----------------------------------------------------------------------
 */

/*
 * qti_smem_plat_init() - Platform entry point for SMEM initialization.
 *
 * Return: 0 on success, negative errno on failure.
 */
int qti_smem_plat_init(struct qti_smem_plat_info *plat_info)
{
	int ret;

	if (plat_info == NULL)
		return -EINVAL;

	ret = qti_smem_host_id(QTI_SMEM_PROC_TZ, 0, 0, 0,
			       &plat_info->local_host);

	if (ret != 0)
		return ret;

	plat_info->max_items = 0xFFFF;
	plat_info->smem_size = QTI_SMEM_SIZE;

	{
		uint64_t targ_info_pa = 0;

		plat_info->hosts     = NULL;
		plat_info->num_hosts = 0U;

		ret = smem_wonce_read_pa(&targ_info_pa);
		if (ret != 0) {
			WARN("smem_plat: WONCE read failed (%d); "
			     "MULTIHOST partitions will be skipped\n", ret);
		} else {
			/*
			 * The target-info block resides within SMEM which is
			 * statically mapped 1:1 (PA == VA) in TFA.  Use the
			 * physical address directly as the virtual address.
			 */
			ret = smem_targ_info_read((uintptr_t)targ_info_pa,
						  plat_info);
			if (ret != 0) {
				WARN("smem_plat: target-info parse failed "
				     "(%d); MULTIHOST partitions will be "
				     "skipped\n", ret);
			}
		}

		for (unsigned short i = 0; i < plat_info->num_hosts; ++i) {
		}
	}

	return 0;
}
