/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <drivers/qti/sysdbg/sysdbg_crumbs.h>
#include <drivers/qti/sysdbg/sysdbg_mem_dump.h>
#include <drivers/qti/sysdbg/sysdbg_reset.h>
#include <lib/cassert.h>

#include <platform_def.h>
#include <sysdbg_target_config.h>

/* APPS buffers of the HLOS dump table */
static dump_data_type *sysdbg_cpu_dump[PLATFORM_CORE_COUNT];
static dump_data_type *sysdbg_cpu_cache_dump[PLATFORM_CORE_COUNT];
static dump_data_type *sysdbg_cluster_cache_dump[PLAT_CLUSTER_COUNT];
static dump_data_type *sysdbg_tmc_dump[MAX_TMC_TYPES];
static dump_data_type *sysdbg_swao_etb_dump;
static dump_data_type *sysdbg_pmic_dump;
static dump_data_type *sysdbg_rpmh_dump;
static dump_data_type *sysdbg_cpu_context_dump;
static dump_data_type *sysdbg_dcp_dump;

/* Keep the first buffer HLOS registered for a slot */
static void sysdbg_set_buffer(dump_data_type **slot, uint64_t start_addr)
{
	if (*slot == NULL) {
		*slot = (dump_data_type *)(uintptr_t)start_addr;
	}
}

/*
 * Entry format of the HLOS dump table: the 48-byte entry numbers at most 16
 * CPUs, so chips with more cores use the 56-byte entry.
 */
#if PLATFORM_CORE_COUNT > 16
typedef dump_table_wp_type sysdbg_dump_table_t;
typedef dump_entry_wp_type sysdbg_dump_entry_t;
#else
typedef dump_table_type sysdbg_dump_table_t;
typedef dump_entry_type sysdbg_dump_entry_t;
#endif

CASSERT(sizeof(dump_entry_type) == 48U, assert_sysdbg_dump_entry_size);
CASSERT(sizeof(dump_entry_wp_type) == 56U, assert_sysdbg_dump_entry_wp_size);

/* Feature and CPU or block number of an entry */
static void sysdbg_dump_entry_decode(const sysdbg_dump_entry_t *entry,
				     uint32_t *id, uint32_t *block)
{
#if PLATFORM_CORE_COUNT > 16
	*id = (uint32_t)entry->id;
	*block = (uint32_t)entry->instance_num;
#else
	*id = (uint32_t)entry->id & ~0xFU;
	*block = (uint32_t)entry->id & 0xFU;
#endif
}

static void sysdbg_save_apps_dump_entry(const sysdbg_dump_entry_t *entry)
{
	uint32_t id, block;

	if ((entry->start_addr == 0U) || (entry->type != MSM_DUMP_TYPE_DATA)) {
		return;
	}

	sysdbg_dump_entry_decode(entry, &id, &block);

	switch (id) {
	case MSM_CPU_REGS_DUMP:
	case MSM_CPU_REGS_DUMP2:
		if (block < PLATFORM_CORE_COUNT) {
			sysdbg_set_buffer(&sysdbg_cpu_dump[block], entry->start_addr);
		}
		break;
	case ALL_CPU_CACHES:
		if (block < PLATFORM_CORE_COUNT) {
			sysdbg_set_buffer(&sysdbg_cpu_cache_dump[block], entry->start_addr);
		}
		break;
	case ALL_CLUSTER_CACHES:
		if (block < PLAT_CLUSTER_COUNT) {
			sysdbg_set_buffer(&sysdbg_cluster_cache_dump[block],
					  entry->start_addr);
		}
		break;
	case MSM_TMC_DUMP:
		if (block < MAX_TMC_TYPES) {
			sysdbg_set_buffer(&sysdbg_tmc_dump[block], entry->start_addr);
		}
		break;
	case MSM_CPU_CONTEXT_DUMP:
		sysdbg_cpu_context_dump = (dump_data_type *)(uintptr_t)entry->start_addr;
		break;
	case MSM_DCP_IMG_BACKUP:
		sysdbg_set_buffer(&sysdbg_dcp_dump, entry->start_addr);
		break;
	default:
		/*
		 * Ids that do not follow the multiple instances rule (low
		 * nibble not 0)
		 */
		switch ((uint32_t)entry->id & 0x1FFU) {
		case MSM_PMIC_DUMP:
			sysdbg_set_buffer(&sysdbg_pmic_dump, entry->start_addr);
			break;
		case MSM_DATA_RPMH_DUMP:
			sysdbg_set_buffer(&sysdbg_rpmh_dump, entry->start_addr);
			break;
		case MSM_SWAOETB_DUMP:
			sysdbg_set_buffer(&sysdbg_swao_etb_dump, entry->start_addr);
			break;
		default:
			break;
		}
		break;
	}
}

/*
 * Parse the dump table HLOS registered in shared IMEM and record the buffers
 * of its APPS table. Returns false if HLOS has not registered a table.
 */
bool sysdbg_memory_dump_init(void)
{
	static bool initialized;
	const sysdbg_dump_table_t *dump_table;
	uint32_t i, j;

	if (initialized) {
		return true;
	}

	dump_table = *(sysdbg_dump_table_t **)(sysdbg_get_shared_imem_base() +
						SYSDBG_DUMPTABLE_OFFSET);

	/* The pointer is 0 or the magic number until HLOS registers the table */
	if ((dump_table == NULL) ||
	    ((uintptr_t)dump_table == (uintptr_t)DUMP_MAGIC_NUMBER)) {
		return false;
	}

	for (i = 0U; i < dump_table->num_entries; i++) {
		const sysdbg_dump_entry_t *top_entry = &dump_table->entries[i];
		const sysdbg_dump_table_t *apps_table;

		if ((top_entry->type != MSM_DUMP_TYPE_TABLE) ||
		    ((uint32_t)top_entry->id != MSM_DUMP_CLIENT_APPS)) {
			continue;
		}

		apps_table = (const sysdbg_dump_table_t *)(uintptr_t)top_entry->start_addr;
		for (j = 0U; j < apps_table->num_entries; j++) {
			sysdbg_save_apps_dump_entry(&apps_table->entries[j]);
		}
	}

	initialized = true;

	return true;
}

static uint64_t sysdbg_buffer_min_len(dump_type name)
{
	switch (name) {
	case MSM_CPU_REGS_DUMP:
	case MSM_CPU_REGS_DUMP2:
		return CPU_BUF_MIN_SIZE;
	case CPU_L1_ICACHE_DUMP:
	case CPU_L1_ICACHE_DUMP2:
	case CPU_L1_DCACHE_DUMP:
	case CPU_L1_DCACHE_DUMP2:
		return CACHE_L1_BUF_MIN_SIZE;
	case CPU_L1_INST_TLB_DUMP:
	case CPU_L1_INST_TLB_DUMP2:
	case CPU_L1_DATA_TLB_DUMP:
	case CPU_L1_DATA_TLB_DUMP2:
		return TLB_L1_BUF_MIN_SIZE;
	case MSM_DATA_APPS_SCANDUMP:
		return SCANDUMP_BUF_MIN_SIZE;
	case MSM_DATA_RPMH_DUMP:
		return RPMHDUMP_BUF_MIN_SIZE;
	default:
		return BUF_MIN_SIZE;
	}
}

/* True if [start1, end1] and [start2, end2] are valid and do not overlap */
static bool sysdbg_regions_no_overlap(uintptr_t start1, uintptr_t end1,
				      uintptr_t start2, uintptr_t end2)
{
	return (start1 <= end1) && (start2 <= end2) &&
	       ((start1 > end2) || (start2 > end1));
}

/*
 * A buffer must be large enough for its entry and must not overlap BL31 or
 * the system IMEM.
 */
static bool sysdbg_buffer_is_valid(const dump_data_type *buffer, dump_type name)
{
	uintptr_t start, end;

	if ((buffer == NULL) || (buffer->len < sysdbg_buffer_min_len(name))) {
		return false;
	}

	start = (uintptr_t)buffer->start_addr;
	end = (uintptr_t)(buffer->start_addr + buffer->len);

	return sysdbg_regions_no_overlap(start, end, BL31_BASE,
					 BL31_BASE + BL31_SIZE) &&
	       sysdbg_regions_no_overlap(start, end, SYSTEM_SHAREDIMEM_BASE,
					 SYSTEM_SHAREDIMEM_BASE + SYSDBG_IMEM_SIZE);
}

dump_data_type *sysdbg_get_buffer(dump_type name, uint32_t block)
{
	dump_data_type *buffer = NULL;

	if (!sysdbg_memory_dump_init()) {
		return NULL;
	}

	switch (name) {
	case MSM_CPU_REGS_DUMP:
	case MSM_CPU_REGS_DUMP2:
		if (block < PLATFORM_CORE_COUNT) {
			buffer = sysdbg_cpu_dump[block];
		}
		break;
	case ALL_CPU_CACHES:
		if (block < PLATFORM_CORE_COUNT) {
			buffer = sysdbg_cpu_cache_dump[block];
		}
		break;
	case ALL_CLUSTER_CACHES:
		if (block < PLAT_CLUSTER_COUNT) {
			buffer = sysdbg_cluster_cache_dump[block];
		}
		break;
	case MSM_TMC_DUMP:
		if (block < MAX_TMC_TYPES) {
			buffer = sysdbg_tmc_dump[block];
		}
		break;
	case MSM_SWAOETB_DUMP:
		buffer = sysdbg_swao_etb_dump;
		break;
	case MSM_PMIC_DUMP:
		buffer = sysdbg_pmic_dump;
		break;
	case MSM_DATA_RPMH_DUMP:
		buffer = sysdbg_rpmh_dump;
		break;
	case MSM_CPU_CONTEXT_DUMP:
		buffer = sysdbg_cpu_context_dump;
		break;
	case MSM_DCP_IMG_BACKUP:
		buffer = sysdbg_dcp_dump;
		break;
	default:
		break;
	}

	return sysdbg_buffer_is_valid(buffer, name) ? buffer : NULL;
}
