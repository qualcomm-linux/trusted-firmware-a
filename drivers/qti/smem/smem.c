/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * Qualcomm Shared Memory (SMEM) - Common Core
 *
 */

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <common/debug.h>

#include "smem_internal.h"
#include "smem_plat.h"

/* -----------------------------------------------------------------------
 * Driver state instance
 * -----------------------------------------------------------------------
 */

static struct qti_smem_info qti_smem_info;

/* -----------------------------------------------------------------------
 * Internal helpers
 * -----------------------------------------------------------------------
 */

static inline uint16_t smem_rd16(const void *ptr)
{
	uint16_t val;

	memcpy(&val, ptr, sizeof(val));
	return val;
}

static inline uint32_t smem_rd32(const void *ptr)
{
	uint32_t val;

	memcpy(&val, ptr, sizeof(val));
	return val;
}

static inline void smem_wr16(void *ptr, uint16_t val)
{
	memcpy(ptr, &val, sizeof(val));
}

static inline void smem_wr32(void *ptr, uint32_t val)
{
	memcpy(ptr, &val, sizeof(val));
}

/* -----------------------------------------------------------------------
 * Overflow-safe arithmetic helpers
 * -----------------------------------------------------------------------
 */

static int smem_add_u32(uint32_t a, uint32_t b, uint32_t *out)
{
	if (b > (uint32_t)(UINT32_MAX - a)) {
		return -EIO;
	}
	*out = a + b;
	return 0;
}

static int smem_range_valid(uint32_t offset, uint32_t size, uint32_t limit)
{
	uint32_t end;

	if (smem_add_u32(offset, size, &end) != 0) {
		return -EIO;
	}
	if (end > limit) {
		return -EIO;
	}
	return 0;
}

/* -----------------------------------------------------------------------
 * TOC entry type classifiers
 * -----------------------------------------------------------------------
 */

/*
 * smem_toc_is_common() - Check whether a TOC entry is the common partition.
 */
static int smem_toc_is_common(const struct qti_smem_toc_entry *e)
{
	uint16_t h0 = smem_rd16(&e->host0);
	uint16_t h1 = smem_rd16(&e->host1);

	return ((h0 == (uint16_t)QTI_SMEM_HOST_COMMON) &&
		(h1 == (uint16_t)QTI_SMEM_HOST_COMMON)) ? 1 : 0;
}

/*
 * smem_toc_is_edge_pair() - Check whether a TOC entry is an edge-pair
 * partition (host0 != host1).
 */
static int smem_toc_is_edge_pair(const struct qti_smem_toc_entry *e)
{
	return (smem_rd16(&e->host0) != smem_rd16(&e->host1)) ? 1 : 0;
}

/*
 * smem_toc_is_multihost() - Check whether a TOC entry describes a Multi-Host
 * partition.
 *
 * A Multi-Host partition has host0 == host1 == QTI_SMEM_HOST_MULTIHOST.
 */
static int smem_toc_is_multihost(const struct qti_smem_toc_entry *e)
{
	uint16_t h0 = smem_rd16(&e->host0);
	uint16_t h1 = smem_rd16(&e->host1);

	return ((h0 == (uint16_t)QTI_SMEM_HOST_MULTIHOST) &&
		(h1 == (uint16_t)QTI_SMEM_HOST_MULTIHOST)) ? 1 : 0;
}

/*
 * smem_multihost_host_to_bit() - Resolve a host identifier to its bit index
 * in the Multi-Host membership bitmap.
 *
 * Return:
 *   0        success; *bit_index is set and is < 64
 *  -EINVAL   bit_index is NULL or @host is a reserved/special value
 *  -ENOENT   @host is not in the host list, or host list is absent
 */
static int smem_multihost_host_to_bit(uint16_t host, uint8_t *bit_index)
{
	uint16_t i;

	if (bit_index == NULL) {
		return -EINVAL;
	}
	if (host == (uint16_t)QTI_SMEM_HOST_INVALID ||
	    host == (uint16_t)QTI_SMEM_HOST_COMMON ||
	    host == (uint16_t)QTI_SMEM_HOST_MULTIHOST) {
		return -EINVAL;
	}

	if ((qti_smem_info.hosts == NULL) ||
	    (qti_smem_info.num_hosts == 0U)) {
		return -ENOENT;
	}

	for (i = 0U; i < qti_smem_info.num_hosts; i++) {
		if (qti_smem_info.hosts[i] == host) {
			if (i >= 64U) {
				return -ENOENT;
			}
			*bit_index = (uint8_t)i;
			return 0;
		}
	}
	return -ENOENT;
}

/*
 * smem_multihost_contains() - Check whether a host is a member of a
 * Multi-Host partition described by @host_mask.
 *
 * Return: 1 if @host is a member, 0 otherwise.
 */
static int smem_multihost_contains(uint64_t host_mask, uint16_t host)
{
	uint8_t bit_index;
	int     rc;

	rc = smem_multihost_host_to_bit(host, &bit_index);
	if (rc != 0) {
		return 0;
	}
	if (bit_index >= 64U) {
		return 0;
	}
	return ((host_mask >> bit_index) & 1U) ? 1 : 0;
}

/* -----------------------------------------------------------------------
 * Flags validation
 * -----------------------------------------------------------------------
 */

/*
 * smem_flags_valid() - Validate qti_smem_lookup() / qti_smem_alloc() flags.
 *
 * Only QTI_SMEM_FLAG_NONE is accepted.
 * Return: 0 if valid, -EINVAL if unknown flags are set.
 */
static int smem_flags_valid(uint32_t flags)
{
	if (flags != QTI_SMEM_FLAG_NONE) {
		return -EINVAL;
	}
	return 0;
}

static int smem_validate_toc_entry(const struct qti_smem_toc_entry *e)
{
	uint32_t off = smem_rd32(&e->offset);
	uint32_t sz = smem_rd32(&e->size);

	/* Partition must be large enough to hold the partition header. */
	if (sz < (uint32_t)sizeof(struct qti_smem_partition_header))
		return -EIO;
	return smem_range_valid(off, sz, qti_smem_info.smem_size);
}

/* -----------------------------------------------------------------------
 * TOC entry matching
 * -----------------------------------------------------------------------
 */

/*
 * smem_part_involves_local() - Check if a TOC entry involves the local host.
 *
 * A partition is relevant to the local host if it is:
 *   - the common partition, or
 *   - a Multi-Host partition where local_host is a member, or
 *   - an edge-pair partition where local_host is one of the endpoints.
 *
 * Return: 1 if relevant, 0 otherwise.
 */
static int smem_part_involves_local(const struct qti_smem_toc_entry *e)
{
	uint16_t lh = qti_smem_info.local_host;
	uint16_t h0 = smem_rd16(&e->host0);
	uint16_t h1 = smem_rd16(&e->host1);

	if (smem_toc_is_common(e)) {
		return 1;
	}

	if (smem_toc_is_multihost(e)) {
		uint64_t host_mask;
		uint32_t lo = smem_rd32(&e->hosts_bitmap[0]);
		uint32_t hi = smem_rd32(&e->hosts_bitmap[1]);

		host_mask = ((uint64_t)hi << 32U) | (uint64_t)lo;
		if (host_mask == 0U) {
			return 0;
		}
		return smem_multihost_contains(host_mask, lh);
	}

	return ((h0 == lh) || (h1 == lh)) ? 1 : 0;
}

/*
 * smem_part_matches() - Check if a TOC entry matches the requested host pair.
 *
 *   - If @remote_host == QTI_SMEM_HOST_COMMON: match the common partition.
 *   - Otherwise: match an edge-pair partition where one endpoint is
 *     local_host and the other is @remote_host.
 *
 * Return: 1 if matched, 0 otherwise.
 */
static int smem_part_matches(const struct qti_smem_toc_entry *e, uint16_t remote_host)
{
	uint16_t lh = qti_smem_info.local_host;
	uint16_t rh = remote_host;
	uint16_t h0 = smem_rd16(&e->host0);
	uint16_t h1 = smem_rd16(&e->host1);

	/* Common partition lookup. */
	if (remote_host == (uint16_t)QTI_SMEM_HOST_COMMON) {
		return smem_toc_is_common(e) ? 1 : 0;
	}
	if (smem_toc_is_edge_pair(e) == 0) {
		return 0;
	}
	/* Edge-pair: one endpoint must be local, the other must be remote. */
	return (((h0 == lh) && (h1 == rh)) || ((h0 == rh) && (h1 == lh))) ? 1 :
									    0;
}

/*
 * smem_part_matches_multihost() - Check if a Multi-Host TOC entry serves the
 * requested host pair.
 *
 * Verifies that both local_host and remote_host are members of the partition.
 * Return: 1 if matched, 0 otherwise.
 */
static int smem_part_matches_multihost(const struct qti_smem_toc_entry *e,
				       uint16_t remote_host)
{
	uint64_t host_mask;
	uint32_t lo;
	uint32_t hi;

	if (smem_toc_is_multihost(e) == 0) {
		return 0;
	}
	if (remote_host == (uint16_t)QTI_SMEM_HOST_COMMON ||
	    remote_host == (uint16_t)QTI_SMEM_HOST_INVALID ||
	    remote_host == (uint16_t)QTI_SMEM_HOST_MULTIHOST) {
		return 0;
	}

	lo = smem_rd32(&e->hosts_bitmap[0]);
	hi = smem_rd32(&e->hosts_bitmap[1]);
	host_mask = ((uint64_t)hi << 32U) | (uint64_t)lo;

	if (host_mask == 0U) {
		return 0;
	}
	if (smem_multihost_contains(host_mask, qti_smem_info.local_host) == 0) {
		return 0;
	}
	if (smem_multihost_contains(host_mask, remote_host) == 0) {
		return 0;
	}
	return 1;
}

/*
 * smem_toc_entry_matches() - Check if a TOC entry matches the lookup request.
 * @e:           TOC entry to inspect.
 * @remote_host: remote host for the lookup.
 *
 * Return: 1 if matched, 0 otherwise.
 */
static int smem_toc_entry_matches(const struct qti_smem_toc_entry *e,
				  uint16_t remote_host)
{
	if (smem_toc_is_multihost(e)) {
		return smem_part_matches_multihost(e, remote_host);
	}

	return smem_part_matches(e, remote_host);
}

/* -----------------------------------------------------------------------
 * Item scan
 * -----------------------------------------------------------------------
 */

/*
 * smem_scan_uncached() - Scan the uncached/upward item list in a partition.
 *
 * @h0 and @h1 are the expected
 * host pair in the item header.  Pass QTI_SMEM_HOST_INVALID for @h0 to
 * skip the host-pair check (standard partitions).
 *
 * Return:
 *   0       item found; *item_ptr and *item_size (if non-NULL) are set
 *  -ENOENT  item not present in the uncached region
 *  -EIO     corrupted item metadata detected
 */
static int smem_scan_uncached(const uint8_t *base, uint32_t scan_limit,
			      uint16_t item_id,
			      uint16_t h0, uint16_t h1,
			      void **item_ptr, size_t *item_size)
{
	const uint8_t *limit;
	const uint8_t *ptr;
	const struct qti_smem_item_header *ihdr;
	uint16_t hdr_canary;
	uint16_t hdr_item;
	uint32_t hdr_size;
	uint16_t hdr_pad_data;
	uint16_t hdr_pad_hdr;
	uint32_t step;


	if (scan_limit < (uint32_t)sizeof(struct qti_smem_partition_header))
		return -EIO;

	limit = base + scan_limit;

	for (ptr = base + sizeof(struct qti_smem_partition_header);
	     ptr < limit; ptr += (size_t)step) {
		if ((uintptr_t)limit - (uintptr_t)ptr <
		    sizeof(struct qti_smem_item_header)) {
			return -EIO;
		}

		ihdr = (const struct qti_smem_item_header *)(const void *)ptr;

		hdr_canary   = smem_rd16(&ihdr->canary);
		hdr_item     = smem_rd16(&ihdr->item);
		hdr_size     = smem_rd32(&ihdr->size);
		hdr_pad_data = smem_rd16(&ihdr->padding_data);
		hdr_pad_hdr  = smem_rd16(&ihdr->padding_header);


		if (hdr_canary != (uint16_t)QTI_SMEM_ITEM_CANARY)
			return -EIO;
		if (hdr_size == 0U)
			return -EIO;
		if ((uint32_t)hdr_pad_data > hdr_size)
			return -EIO;

		step = (uint32_t)sizeof(struct qti_smem_item_header) +
		       (uint32_t)hdr_pad_hdr + hdr_size;
		if (step < hdr_size)
			return -EIO;
		if ((uintptr_t)limit - (uintptr_t)ptr < (uintptr_t)step)
			return -EIO;

		if (hdr_item == item_id) {
			int host_match = 1;

			if (h0 != (uint16_t)QTI_SMEM_HOST_INVALID) {
				uint16_t hdr_h0 = smem_rd16(&ihdr->host0);
				uint16_t hdr_h1 = smem_rd16(&ihdr->host1);

				host_match =
					(((hdr_h0 == h0) && (hdr_h1 == h1)) ||
					 ((hdr_h0 == h1) && (hdr_h1 == h0)))
					? 1 : 0;
			}
			if (host_match != 0) {
				*item_ptr = (void *)(ptr +
					sizeof(struct qti_smem_item_header) +
					(size_t)hdr_pad_hdr);
				if (item_size != NULL) {
					*item_size = (size_t)(hdr_size -
							      (size_t)hdr_pad_data);
				}
				return 0;
			}
		}
	}
	return -ENOENT;
}

/*
 * smem_search_partition() - Search a single partition for an item.
 *
 * Return:
 *   0       item found
 *  -ENOENT  item not found in uncached region
 *  -EIO     corrupted partition metadata
 *  -EPERM   partition not mapped
 */
static int smem_search_partition(uint32_t part_offset, uint32_t part_size,
				 uint16_t item_id,
				 uint16_t h0, uint16_t h1,
				 void **item_ptr, size_t *item_size)
{
	const struct qti_smem_partition_header *phdr;
	void    *va;
	int      rc;
	uint32_t offset_free_uncached;
	uint32_t offset_free_cached;
	uint32_t min_uncached;


	/* Validate partition range before any memory access. */
	if (part_size < (uint32_t)sizeof(struct qti_smem_partition_header))
		return -EIO;
	if (smem_range_valid(part_offset, part_size,
			     qti_smem_info.smem_size) != 0) {
		return -EIO;
	}

	va = qti_smem_plat_get_addr(part_offset);
	if (va == NULL)
		return -EPERM;

	phdr = (const struct qti_smem_partition_header *)va;

	/*
	 * Validate static partition fields.
	 * magic and size are written once at partition creation time and
	 * never change, so they can be read without the HW lock.
	 */
	if (smem_rd32(&phdr->magic) != QTI_SMEM_PART_MAGIC) {
		ERROR("smem: bad partition magic 0x%08x\n",
		      (unsigned int)smem_rd32(&phdr->magic));
		return -EIO;
	}
	if (smem_rd32(&phdr->size) != part_size) {
		ERROR("smem: partition size mismatch (header=%u toc=%u)\n",
		      (unsigned int)smem_rd32(&phdr->size),
		      (unsigned int)part_size);
		return -EIO;
	}

	/* Read mutable heap pointers. */
	offset_free_uncached = smem_rd32(&phdr->offset_free_uncached);
	offset_free_cached = smem_rd32(&phdr->offset_free_cached);

	/*
	 * Validate heap pointers:
	 *   offset_free_uncached >= sizeof(partition_header)
	 *   offset_free_uncached <= offset_free_cached
	 *   offset_free_cached   <= part_size
	 */
	min_uncached = (uint32_t)sizeof(struct qti_smem_partition_header);
	if ((offset_free_uncached < min_uncached) ||
	    (offset_free_uncached > offset_free_cached) ||
	    (offset_free_cached > part_size)) {
		ERROR("smem: bad heap pointers uncached=%u cached=%u size=%u\n",
		      (unsigned int)offset_free_uncached,
		      (unsigned int)offset_free_cached,
		      (unsigned int)part_size);
		return -EIO;
	}

	rc = smem_scan_uncached((const uint8_t *)va, offset_free_uncached,
				item_id,
				h0, h1,
				item_ptr, item_size);

	return rc;
}

/* -----------------------------------------------------------------------
 * Allocation helpers
 * -----------------------------------------------------------------------
 */

/*
 * smem_round_up8() - Round @n up to the next multiple of 8.
 */
static uint32_t smem_round_up8(uint32_t n)
{
	return (n + 7U) & ~7U;
}

/*
 * smem_alloc_in_partition() - Allocate or return an item in a partition.
 *
 * Scans the uncached region first.  If the item already exists and its
 * allocated size >= @payload_size, returns the existing pointer.
 * Otherwise carves a new item from the free uncached space.
 *
 * @h0/@h1 identify the logical
 * host pair for the item header.  Pass QTI_SMEM_HOST_INVALID for @h0 for
 * standard (non-Multi-Host) partitions.
 */
static int smem_alloc_in_partition(uint32_t part_offset, uint32_t part_size,
				   uint16_t item_id, uint32_t payload_size,
				   uint16_t h0, uint16_t h1,
				   void **item_ptr)
{
	struct qti_smem_partition_header *phdr;
	struct qti_smem_item_header      *ihdr;
	void    *va;
	uint32_t offset_free_uncached;
	uint32_t offset_free_cached;
	uint32_t min_uncached;
	uint32_t size_rounded;
	uint32_t step;
	uint32_t new_offset;
	uint8_t *base;
	uint8_t *ptr;
	uint8_t *limit;

	if (part_size < (uint32_t)sizeof(struct qti_smem_partition_header)) {
		return -EIO;
	}
	if (smem_range_valid(part_offset, part_size,
			     qti_smem_info.smem_size) != 0) {
		return -EIO;
	}

	va = qti_smem_plat_get_addr(part_offset);
	if (va == NULL) {
		return -EPERM;
	}

	phdr = (struct qti_smem_partition_header *)va;

	if (smem_rd32(&phdr->magic) != QTI_SMEM_PART_MAGIC ||
	    smem_rd32(&phdr->size) != part_size) {
		return -EIO;
	}

	offset_free_uncached = smem_rd32(&phdr->offset_free_uncached);
	offset_free_cached   = smem_rd32(&phdr->offset_free_cached);

	min_uncached = (uint32_t)sizeof(struct qti_smem_partition_header);
	if ((offset_free_uncached < min_uncached) ||
	    (offset_free_uncached > offset_free_cached) ||
	    (offset_free_cached > part_size)) {
		return -EIO;
	}

	/* Scan existing items for a match. */
	base  = (uint8_t *)va;
	limit = base + offset_free_uncached;

	for (ptr = base + sizeof(struct qti_smem_partition_header);
	     ptr < limit; ) {
		uint32_t item_size;
		uint16_t hdr_pad_hdr;

		if ((uintptr_t)limit - (uintptr_t)ptr <
		    sizeof(struct qti_smem_item_header)) {
			return -EIO;
		}

		ihdr = (struct qti_smem_item_header *)(void *)ptr;

		if (smem_rd16(&ihdr->canary) != (uint16_t)QTI_SMEM_ITEM_CANARY) {
			return -EIO;
		}

		item_size   = smem_rd32(&ihdr->size);
		hdr_pad_hdr = smem_rd16(&ihdr->padding_header);

		if (item_size == 0U) {
			return -EIO;
		}
		if ((uint32_t)smem_rd16(&ihdr->padding_data) > item_size) {
			return -EIO;
		}

		step = (uint32_t)sizeof(struct qti_smem_item_header) +
		       (uint32_t)hdr_pad_hdr + item_size;
		if (step < item_size) {
			return -EIO;
		}
		if ((uintptr_t)limit - (uintptr_t)ptr < (uintptr_t)step) {
			return -EIO;
		}

		if (smem_rd16(&ihdr->item) == item_id) {
			int host_match = 1;

			if (h0 != (uint16_t)QTI_SMEM_HOST_INVALID) {
				uint16_t hdr_h0 = smem_rd16(&ihdr->host0);
				uint16_t hdr_h1 = smem_rd16(&ihdr->host1);

				host_match =
					(((hdr_h0 == h0) && (hdr_h1 == h1)) ||
					 ((hdr_h0 == h1) && (hdr_h1 == h0)))
					? 1 : 0;
			}
			if (host_match != 0) {
				/* Policy A: existing size must be >= requested. */
				if (item_size < payload_size) {
					return -EINVAL;
				}
				*item_ptr = (void *)(ptr +
					sizeof(struct qti_smem_item_header) +
					(size_t)hdr_pad_hdr);
				return 0;
			}
		}

		ptr += (size_t)step;
	}

	/* Item not found: allocate a new one. */
	size_rounded = smem_round_up8(payload_size);
	if (size_rounded < payload_size) {
		return -ENOMEM;
	}

	step = (uint32_t)sizeof(struct qti_smem_item_header) + size_rounded;
	if (step < size_rounded) {
		return -ENOMEM;
	}

	if ((uint64_t)offset_free_uncached + (uint64_t)step >
	    (uint64_t)offset_free_cached) {
		return -ENOMEM;
	}

	new_offset = offset_free_uncached + step;

	/* Write item header. */
	ihdr = (struct qti_smem_item_header *)(void *)(base + offset_free_uncached);
	smem_wr16(&ihdr->canary,         (uint16_t)QTI_SMEM_ITEM_CANARY);
	smem_wr16(&ihdr->item,           item_id);
	smem_wr32(&ihdr->size,           size_rounded);
	smem_wr16(&ihdr->padding_data,   (uint16_t)(size_rounded - payload_size));
	smem_wr16(&ihdr->padding_header, 0U);

	if (h0 != (uint16_t)QTI_SMEM_HOST_INVALID) {
		smem_wr16(&ihdr->host0, h0);
		smem_wr16(&ihdr->host1, h1);
	} else {
		smem_wr16(&ihdr->host0, 0U);
		smem_wr16(&ihdr->host1, 0U);
	}

	/* Zero-initialise payload. */
	*item_ptr = (void *)(base + offset_free_uncached +
			     sizeof(struct qti_smem_item_header));
	memset(*item_ptr, 0, size_rounded);

	/* Commit: advance the free pointer. */
	smem_wr32(&phdr->offset_free_uncached, new_offset);

	return 0;
}

/* -----------------------------------------------------------------------
 * TOC validation helpers
 * -----------------------------------------------------------------------
 */

static int
smem_validate_boot_version(const struct qti_smem_static_header *static_hdr)
{
	uint32_t boot_version;
	uint32_t boot_major;
	uint32_t local_major;

	boot_version =
		smem_rd32(&static_hdr->ver[QTI_SMEM_VERSION_BOOT_OFFSET]);
	boot_major = boot_version & QTI_SMEM_MAJOR_VERSION_MASK;
	local_major = QTI_SMEM_VERSION_ID & QTI_SMEM_MAJOR_VERSION_MASK;

	if (boot_major != local_major) {
		ERROR("smem: BOOT version major mismatch: got 0x%08x expected 0x%08x\n",
		      (unsigned int)boot_version, (unsigned int)local_major);
		return -ENODEV;
	}

	return 0;
}

static int smem_validate_toc_header(const struct qti_smem_toc_header *toc,
				    uint32_t *num_entries_out)
{
	uint32_t num_entries;
	uint32_t entries_size;

	if (smem_rd32(&toc->magic) != QTI_SMEM_TOC_MAGIC) {
		ERROR("smem: bad TOC magic 0x%08x\n",
		      (unsigned int)smem_rd32(&toc->magic));
		return -EIO;
	}

	if (smem_rd32(&toc->version) != QTI_SMEM_TOC_VERSION) {
		ERROR("smem: unsupported TOC version %u\n",
		      (unsigned int)smem_rd32(&toc->version));
		return -ENODEV;
	}

	num_entries  = smem_rd32(&toc->num_entries);
	entries_size = num_entries * (uint32_t)sizeof(struct qti_smem_toc_entry);

	if ((num_entries == 0U) || (num_entries > QTI_SMEM_TOC_MAX_ENTRIES) ||
	    smem_add_u32((uint32_t)sizeof(struct qti_smem_toc_header),
			 entries_size, &entries_size) != 0 ||
	    entries_size > QTI_SMEM_TOC_SIZE) {
		ERROR("smem: invalid TOC num_entries %u\n",
		      (unsigned int)num_entries);
		return -EIO;
	}

	*num_entries_out = num_entries;
	return 0;
}

static int smem_map_partitions(const struct qti_smem_toc_entry *entries,
			       uint32_t num_entries)
{
	uint32_t i;
	int ret;

	for (i = 0U; i < num_entries; i++) {
		const struct qti_smem_toc_entry *e = &entries[i];

		if (smem_validate_toc_entry(e) != 0)
			continue; /* skip malformed entries silently */

		if (smem_part_involves_local(e) == 0)
			continue; /* not relevant partition - do not map */

		ret = qti_smem_plat_map(smem_rd32(&e->offset),
					(size_t)smem_rd32(&e->size),
					QTI_SMEM_PLAT_MAP_RW);
		if (ret != 0) {
			ERROR("smem: failed to map partition host0=%u host1=%u offset=%u: %d\n",
			      (unsigned int)smem_rd16(&e->host0),
			      (unsigned int)smem_rd16(&e->host1),
			      (unsigned int)smem_rd32(&e->offset), ret);
			return ret;
		}

		if (smem_toc_is_common(e) &&
		    (qti_smem_info.common_part_offset == 0U) &&
		    (qti_smem_info.common_part_size == 0U)) {
			qti_smem_info.common_part_offset = smem_rd32(&e->offset);
			qti_smem_info.common_part_size   = smem_rd32(&e->size);
		}
	}

	return 0;
}

/* -----------------------------------------------------------------------
 * Public API
 * -----------------------------------------------------------------------
 */

int qti_smem_host_id(uint16_t proc_id, uint16_t proc_num, uint16_t pd_num,
		     uint16_t chiplet, uint16_t *host)
{
	uint16_t encoded;

	if (host == NULL)
		return -EINVAL;

	/* Range checks: each field must fit in its allocated bit-width. */
	if ((uint32_t)proc_id > HOST_PROC_ID_MASK)
		return -EINVAL;
	if ((uint32_t)proc_num > HOST_PROC_NUM_MASK)
		return -EINVAL;
	if ((uint32_t)pd_num > HOST_PD_NUM_MASK)
		return -EINVAL;
	if ((uint32_t)chiplet > HOST_CHIPLET_MASK)
		return -EINVAL;

	encoded = (uint16_t)(((uint16_t)proc_id << HOST_PROC_ID_SHIFT) |
			     ((uint16_t)proc_num << HOST_PROC_NUM_SHIFT) |
			     ((uint16_t)pd_num << HOST_PD_NUM_SHIFT) |
			     ((uint16_t)chiplet << HOST_CHIPLET_SHIFT));

	/*
	 * Reject any encoding that collides with a reserved/special host.
	 * These checks protect against accidental construction of reserved
	 * values even when the individual field ranges permit it.
	 */
	if (encoded == (uint16_t)QTI_SMEM_HOST_COMMON)
		return -EINVAL;
	if (encoded == (uint16_t)QTI_SMEM_HOST_INVALID)
		return -EINVAL;
	if (encoded == (uint16_t)QTI_SMEM_HOST_MULTIHOST)
		return -EINVAL;

	*host = encoded;
	return 0;
}

/*
 * qti_smem_init() - Initialize the SMEM common core.
 *
 * Return: 0 on success, -EALREADY if already initialized, or a negative
 * errno value on failure.
 */
int qti_smem_init(void)
{
	struct qti_smem_plat_info plat_info;
	const struct qti_smem_static_header *static_hdr;
	const struct qti_smem_toc_header *toc;
	const struct qti_smem_toc_entry *entries;
	void *va;
	uint32_t smem_size;
	uint32_t toc_offset;
	uint32_t num_entries;
	int ret;

	if (qti_smem_info.initialized != 0)
		return -EALREADY;

	ret = qti_smem_plat_init(&plat_info);
	if (ret != 0)
		goto out;

	if (plat_info.local_host == (uint16_t)QTI_SMEM_HOST_INVALID) {
		WARN("smem: invalid local_host\n");
		ret = -EINVAL;
		goto out;
	}

	/*
	 * smem_size must hold at least the BOOT info page and the TOC page
	 * without overlap.  The constant sum cannot overflow size_t.
	 */
	if (plat_info.smem_size <
	    (size_t)(QTI_SMEM_BOOT_INFO_SIZE + QTI_SMEM_TOC_SIZE)) {
		WARN("smem: smem_size too small\n");
		ret = -EINVAL;
		goto out;
	}

	/* smem_size must fit in uint32_t (offsets are uint32_t). */
	if (plat_info.smem_size > (size_t)UINT32_MAX) {
		WARN("smem: smem_size exceeds uint32_t\n");
		ret = -EINVAL;
		goto out;
	}

	if (plat_info.max_items == 0U) {
		WARN("smem: max_items is zero\n");
		ret = -EINVAL;
		goto out;
	}

	smem_size = (uint32_t)plat_info.smem_size;
	toc_offset = smem_size - QTI_SMEM_TOC_SIZE;

	ret = qti_smem_plat_map(0U, QTI_SMEM_BOOT_INFO_SIZE,
				QTI_SMEM_PLAT_MAP_RO);
	if (ret != 0) {
		WARN("smem: failed to map BOOT info: %d\n", ret);
		goto out;
	}

	va = qti_smem_plat_get_addr(0U);
	if (va == NULL) {
		WARN("smem: BOOT info not mapped\n");
		ret = -EIO;
		goto out;
	}

	static_hdr = (const struct qti_smem_static_header *)va;

	ret = smem_validate_boot_version(static_hdr);
	if (ret != 0)
		goto out;

	ret = qti_smem_plat_map(toc_offset, QTI_SMEM_TOC_SIZE,
				QTI_SMEM_PLAT_MAP_RO);
	if (ret != 0) {
		WARN("smem: failed to map TOC: %d\n", ret);
		goto out;
	}

	va = qti_smem_plat_get_addr(toc_offset);
	if (va == NULL) {
		WARN("smem: TOC not mapped\n");
		ret = -EIO;
		goto out;
	}

	toc = (const struct qti_smem_toc_header *)va;
	entries = (const struct qti_smem_toc_entry
			   *)((const uint8_t *)va +
			      sizeof(struct qti_smem_toc_header));

	ret = smem_validate_toc_header(toc, &num_entries);
	if (ret != 0)
		goto out;

	/*
	 * Validate and store the host list for Multi-Host bitmap resolution.
	 * A NULL hosts pointer with num_hosts == 0 is accepted (MULTIHOST
	 * partitions will simply never match).
	 */
	if ((plat_info.hosts == NULL) || (plat_info.num_hosts == 0U)) {
		qti_smem_info.hosts     = NULL;
		qti_smem_info.num_hosts = 0U;
	} else {
		const uint16_t *hl = plat_info.hosts;
		uint16_t        hn = plat_info.num_hosts;
		uint16_t        vi;
		uint16_t        vj;

		if (hn > 64U) {
			WARN("smem: num_hosts %u > 64\n", (unsigned int)hn);
			ret = -EINVAL;
			goto out;
		}

		for (vi = 0U; vi < hn; vi++) {
			uint16_t h = hl[vi];

			if (h == (uint16_t)QTI_SMEM_HOST_COMMON ||
			    h == (uint16_t)QTI_SMEM_HOST_INVALID ||
			    h == (uint16_t)QTI_SMEM_HOST_MULTIHOST) {
				WARN("smem: reserved host 0x%04x at hosts[%u]\n",
				     (unsigned int)h, (unsigned int)vi);
				ret = -EINVAL;
				goto out;
			}

			for (vj = 0U; vj < vi; vj++) {
				if (hl[vj] == h) {
					WARN("smem: duplicate host 0x%04x at hosts[%u]\n",
					     (unsigned int)h, (unsigned int)vi);
					ret = -EINVAL;
					goto out;
				}
			}
		}

		qti_smem_info.hosts     = hl;
		qti_smem_info.num_hosts = hn;
	}

	/*
	 * Populate qti_smem_info fields needed by smem_validate_toc_entry(),
	 * smem_part_involves_local(), and smem_map_partitions() before
	 * calling them.
	 */
	qti_smem_info.local_host = plat_info.local_host;
	qti_smem_info.max_items = plat_info.max_items;
	qti_smem_info.smem_size = smem_size;
	qti_smem_info.toc_offset = toc_offset;
	qti_smem_info.num_toc_entries = num_entries;

	ret = smem_map_partitions(entries, num_entries);
	if (ret != 0) {
		/* Roll back partially populated state. */
		memset(&qti_smem_info, 0, sizeof(qti_smem_info));
		goto out;
	}

	qti_smem_info.initialized = 1;

out:
	if (ret != 0)
		WARN("Smem initialization error\n");
	return ret;
}

/*
 * qti_smem_lookup() - Look up an existing SMEM item.
 *
 * Fast path (QTI_SMEM_HOST_COMMON):
 *   Uses the cached common_part_offset / common_part_size from
 *   qti_smem_info to call smem_search_partition() directly.
 *
 * Slow path (edge-pair or Multi-Host):
 *   Walks the TOC to find a matching partition.
 */
int qti_smem_lookup(uint16_t remote_host, uint16_t item, uint32_t flags,
		    void **item_ptr, size_t *item_size)
{
	const struct qti_smem_toc_entry *entries;
	void *toc_va;
	uint32_t i;
	int rc;

	/* Validate arguments. */
	if (item_ptr == NULL) {
		return -EINVAL;
	}
	if (remote_host == QTI_SMEM_HOST_INVALID) {
		return -EINVAL;
	}
	rc = smem_flags_valid(flags);
	if (rc != 0) {
		return rc;
	}

	if (qti_smem_info.initialized == 0)
		return -ENODEV;

	if ((uint32_t)item >= (uint32_t)qti_smem_info.max_items)
		return -EINVAL;

	/*
	 * Fast path: common partition lookup.
	 *
	 * The common partition offset and size were cached during
	 * qti_smem_init() by smem_map_partitions().  Use them directly
	 * to avoid walking the TOC on every common-partition lookup.
	 *
	 * If no common partition was found during init (common_part_offset
	 * == 0 and common_part_size == 0), continue below to the TOC walk
	 * which will also return -ENOENT.
	 */
	if (remote_host == QTI_SMEM_HOST_COMMON) {
		if ((qti_smem_info.common_part_offset != 0U) ||
		    (qti_smem_info.common_part_size != 0U)) {
			return smem_search_partition(
				qti_smem_info.common_part_offset,
				qti_smem_info.common_part_size,
				item,
				(uint16_t)QTI_SMEM_HOST_INVALID,
				(uint16_t)QTI_SMEM_HOST_INVALID,
				item_ptr, item_size);
		}
		/* No common partition mapped - item cannot exist. */
		return -ENOENT;
	}

	/*
	 * Slow path: edge-pair partition lookup.
	 *
	 * Walk the TOC looking for a partition matching {local_host, host}.
	 * First matching valid partition wins.
	 */
	toc_va = qti_smem_plat_get_addr(qti_smem_info.toc_offset);
	if (toc_va == NULL)
		return -EIO;

	entries = (const struct qti_smem_toc_entry
			   *)((const uint8_t *)toc_va +
			      sizeof(struct qti_smem_toc_header));

	for (i = 0U; i < qti_smem_info.num_toc_entries; i++) {
		const struct qti_smem_toc_entry *e = &entries[i];

		if (smem_validate_toc_entry(e) != 0)
			continue;
		if (smem_toc_entry_matches(e, remote_host) == 0)
			continue;

		if (smem_toc_is_multihost(e)) {
			rc = smem_search_partition(
				smem_rd32(&e->offset),
				smem_rd32(&e->size),
				item,
				qti_smem_info.local_host,
				remote_host,
				item_ptr, item_size);
			if (rc != -ENOENT) {
				return rc;
			}
			continue;
		}

		rc = smem_search_partition(
			smem_rd32(&e->offset),
			smem_rd32(&e->size),
			item,
			(uint16_t)QTI_SMEM_HOST_INVALID,
			(uint16_t)QTI_SMEM_HOST_INVALID,
			item_ptr, item_size);
		if (rc != -ENOENT) {
			return rc;
		}
	}

	return -ENOENT;
}
/*
 * qti_smem_alloc() - Allocate or return an existing SMEM item.
 *
 * See include/drivers/qti/smem/smem.h for the full contract.
 */
int qti_smem_alloc(uint16_t remote_host, uint16_t item, size_t size,
		   void **item_ptr)
{
	const struct qti_smem_toc_entry *entries;
	void    *toc_va;
	uint32_t payload_size;
	uint32_t i;

	if (item_ptr == NULL) {
		return -EINVAL;
	}
	if (remote_host == (uint16_t)QTI_SMEM_HOST_INVALID) {
		return -EINVAL;
	}
	if (size == 0U) {
		return -EINVAL;
	}
	if (size > (size_t)UINT32_MAX) {
		return -EINVAL;
	}

	if (qti_smem_info.initialized == 0) {
		return -ENODEV;
	}

	if ((uint32_t)item >= (uint32_t)qti_smem_info.max_items) {
		return -EINVAL;
	}

	payload_size = (uint32_t)size;

	/* Fast path: common partition. */
	if (remote_host == (uint16_t)QTI_SMEM_HOST_COMMON) {
		if ((qti_smem_info.common_part_offset != 0U) ||
		    (qti_smem_info.common_part_size != 0U)) {
			return smem_alloc_in_partition(
				qti_smem_info.common_part_offset,
				qti_smem_info.common_part_size,
				item, payload_size,
				(uint16_t)QTI_SMEM_HOST_INVALID,
				(uint16_t)QTI_SMEM_HOST_INVALID,
				item_ptr);
		}
		return -ENOENT;
	}

	/* Slow path: walk the TOC. */
	toc_va = qti_smem_plat_get_addr(qti_smem_info.toc_offset);
	if (toc_va == NULL) {
		return -EIO;
	}

	entries = (const struct qti_smem_toc_entry *)(
		(const uint8_t *)toc_va +
		sizeof(struct qti_smem_toc_header));

	for (i = 0U; i < qti_smem_info.num_toc_entries; i++) {
		const struct qti_smem_toc_entry *e = &entries[i];

		if (smem_validate_toc_entry(e) != 0) {
			continue;
		}
		if (smem_toc_entry_matches(e, remote_host) == 0) {
			continue;
		}

		if (smem_toc_is_multihost(e)) {
			return smem_alloc_in_partition(
				smem_rd32(&e->offset),
				smem_rd32(&e->size),
				item, payload_size,
				qti_smem_info.local_host,
				remote_host,
				item_ptr);
		}

		return smem_alloc_in_partition(
			smem_rd32(&e->offset),
			smem_rd32(&e->size),
			item, payload_size,
			(uint16_t)QTI_SMEM_HOST_INVALID,
			(uint16_t)QTI_SMEM_HOST_INVALID,
			item_ptr);
	}

	return -ENOENT;
}
