/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef SYSDBG_MEM_DUMP_H
#define SYSDBG_MEM_DUMP_H

#include <stdbool.h>
#include <stdint.h>

/*
 * HLOS dump table, as registered by HLOS in shared IMEM. HLOS uses one of two
 * entry formats:
 * - 48-byte entries (dump_entry_type): the low nibble of the id is the CPU or
 *   block number of features with several instances, so at most 16.
 * - 56-byte entries (dump_entry_wp_type), on chips with more than 16 cores:
 *   the id is the feature only and instance_num is the CPU or block number.
 *
 * The chipset provides the buffer minimum sizes (*_BUF_MIN_SIZE),
 * SYSTEM_SHAREDIMEM_BASE and SYSDBG_IMEM_SIZE in sysdbg_target_config.h, and
 * the platform PLATFORM_CORE_COUNT and PLAT_CLUSTER_COUNT.
 */

/* Value of the dump table pointer and of a written dump buffer header */
#define DUMP_MAGIC_NUMBER		0x42445953U

typedef enum {
	MSM_DUMP_TYPE_DATA = 0x0,
	MSM_DUMP_TYPE_TABLE = 0x1,
} msm_dump_entry_type;

typedef enum {
	MSM_CPU_REGS_DUMP = 0x00,
	MSM_CPU_REGS_DUMP2 = 0x10,
	CPU_L1_INST_TLB_DUMP = 0x20,
	CPU_L1_INST_TLB_DUMP2 = 0x30,
	CPU_L1_DATA_TLB_DUMP = 0x40,
	CPU_L1_DATA_TLB_DUMP2 = 0x50,
	CPU_L1_ICACHE_DUMP = 0x60,
	CPU_L1_ICACHE_DUMP2 = 0x70,
	CPU_L1_DCACHE_DUMP = 0x80,
	CPU_L1_DCACHE_DUMP2 = 0x90,
	MSM_PMIC_DUMP = 0xE4,
	MSM_DATA_RPMH_DUMP = 0xEC,
	MSM_SWAOETB_DUMP = 0xF1,
	MSM_TMC_DUMP = 0x100,
	MSM_DATA_APPS_SCANDUMP = 0x130,
	ALL_CPU_CACHES = 0x230,
	ALL_CLUSTER_CACHES = 0x240,
	MSM_CPU_CONTEXT_DUMP = 0x250,
	MSM_DCP_IMG_BACKUP = 0x290,
	MSM_MAX_DUMP = 0x800,
	MAX_DUMP_TYPES = 0x7FFFFFFF,
} dump_type;

/* Dump table client that owns the APPS entries */
#define MSM_DUMP_CLIENT_APPS		0U

/* Trace memory controller instances of MSM_TMC_DUMP */
typedef enum {
	TMC_ETR_TYPE = 0,
	TMC_ETB_TYPE,
	TMC_SWAO_ETB_TYPE,
	TMC_SSC_ETB_TYPE,
	TMC_LPASS_ETB_TYPE,
	MAX_TMC_TYPES,
} tmc_type;

/* Header of a dump buffer */
typedef struct {
	uint32_t version;
	uint32_t magic;
	char name[32];
	uint64_t start_addr;
	uint64_t len;
} dump_data_type;

/*
 * Format of an MSM_CPU_REGS_DUMP buffer. Written by the fatal error CPU context
 * capture (plat/qti/common/src/qti_fatal_context.c), with
 * CPU_DUMP_FORMAT_VERSION in the buffer header.
 */
#define CPU_DUMP_FORMAT_VERSION		0x14U

typedef struct {
	uint64_t x0, x1, x2, x3, x4, x5, x6, x7, x8, x9;
	uint64_t x10, x11, x12, x13, x14, x15, x16, x17, x18, x19;
	uint64_t x20, x21, x22, x23, x24, x25, x26, x27, x28, x29, x30;
	uint64_t pc;
	uint64_t currentEL;
	uint64_t sp_el3, elr_el3, spsr_el3;
	uint64_t sp_el2, elr_el2, spsr_el2;
	uint64_t sp_el1, elr_el1, spsr_el1;
	uint64_t sp_el0;
	uint64_t reserved[8];
} sysdbg_cpu64_ctxt_regs_type;

/* Dump table entry, 48 bytes */
typedef struct {
	dump_type id;
	char name[32];
	uint32_t type;
	uint64_t start_addr;
} dump_entry_type;

typedef struct {
	uint32_t version;
	uint32_t num_entries;
	dump_entry_type entries[MSM_MAX_DUMP >> 4];
} dump_table_type;

/* Dump table entry, 56 bytes, for chips with more than 16 cores */
typedef struct {
	dump_type id;
	char name[32];
	uint32_t type;
	uint64_t start_addr;
	uint64_t instance_num;
} dump_entry_wp_type;

typedef struct {
	uint32_t version;
	uint32_t num_entries;
	dump_entry_wp_type entries[MSM_MAX_DUMP >> 4];
} dump_table_wp_type;

/* Pass 1: record the APPS buffers of the dump table HLOS registered */
bool sysdbg_memory_dump_init(void);

/*
 * Buffer of a dump entry; block is the CPU or block number. Returns NULL if
 * HLOS has not registered a dump table or the buffer is not valid.
 */
dump_data_type *sysdbg_get_buffer(dump_type name, uint32_t block);

#endif /* SYSDBG_MEM_DUMP_H */
