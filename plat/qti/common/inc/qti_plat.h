/*
 * Copyright (c) 2018, ARM Limited and Contributors. All rights reserved.
 * Copyright (c) 2018-2020, The Linux Foundation. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef QTI_PLAT_H
#define QTI_PLAT_H

#include <stdint.h>

#include <common/bl_common.h>
#include <drivers/arm/gicv3.h>
#include <lib/cassert.h>
#include <lib/el3_runtime/cpu_data.h>
#include <lib/xlat_tables/xlat_tables_v2.h>

int qti_mmap_add_dynamic_region(uintptr_t base_pa, size_t size,
				unsigned int attr);
int qti_mmap_remove_dynamic_region(uintptr_t base_va, size_t size);
void qti_setup_page_tables(uintptr_t total_base, size_t total_size,
			   uintptr_t code_start, uintptr_t code_limit,
			   uintptr_t rodata_start, uintptr_t rodata_limit,
			   uintptr_t coherent_ram_start,
			   uintptr_t coherent_ram_limit);
int qti_io_setup(void);
struct image_info *qti_get_image_info(unsigned int image_id);

void plat_qti_gic_driver_init(void);
void plat_qti_gic_init(void);
void plat_qti_gic_cpuif_enable(void);
void plat_qti_gic_cpuif_disable(void);
void plat_qti_gic_pcpu_init(void);
const interrupt_prop_t *plat_qti_get_interrupt_props(unsigned int *num_props);

void plat_cpuss_config(void);
void configure_irq_type(uintptr_t clr_edge_base, uintptr_t set_level_base,
			const uint32_t *cfg_arr, unsigned int num_words);
void configure_irq_array(uintptr_t base, const uint32_t *cfg_arr,
			 unsigned int num_words);

int qti_ncc_cpu_reset_sync(uint64_t mpidr);
void plat_qti_set_cpupwrctlr_val(void);
unsigned int plat_qti_core_pos_by_mpidr(u_register_t mpidr);
unsigned int plat_qti_my_cluster_pos(void);

void gic_set_spi_routing(unsigned int id, unsigned int irm, u_register_t mpidr);

void qti_pmic_prepare_reset(void);
void qti_pmic_prepare_shutdown(void);
int qti_pmic_prepare_reset2(uint32_t reset_type, uint64_t cookie);

/*
 * Vendor SYSTEM_RESET2 sub-types, selected by the low bits of the PSCI
 * reset_type argument. Mirrors the sub-types of downstream TZ's
 * pm_app_pon_reset_cfg_type enum that the PMIC PON config actually
 * distinguishes; any other value is rejected as unsupported.
 */
#define QTI_RESET2_TYPE_MASK		0x7fU
#define QTI_PON_CFG_WARM_RESET		0
#define QTI_PON_CFG_HARD_RESET		1

int plat_qti_pwr_domain_on(u_register_t mpidr, int core_pos);
void plat_qti_pwr_domain_on_finish(int core_pos, const uint8_t *states);
void plat_qti_pwr_domain_off(const uint8_t *states);
void plat_qti_pwr_domain_suspend(const uint8_t *states);
void plat_qti_pwr_domain_suspend_finish(const uint8_t *states);
int  plat_qti_pwr_psci_init(uintptr_t warmboot_entry);

void plat_qti_bl31_setup_pre(void);
void plat_qti_bl31_setup_post(void);
void plat_qti_invoke_unhandled_isr(uint32_t id, void *handle);

/* CPUSS platform functions */
void plat_cpuss_early_config(void);
void plat_cpuss_late_config(void);
void plat_cluster_init_wrapper(void);

/*
 * Composite PSCI power-state encoding helpers, shared by the common PSCI layer
 * and the per-platform PM backends that define plat_qti_pm_idle_states(). The
 * users of these macros must include <lib/psci/psci.h> for the PSTATE_* shifts.
 */
#define QTI_LOCAL_PSTATE_WIDTH		4

/* Make composite power state parameter till level 0 */
#define qti_make_pwrstate_lvl0(lvl0_state, type) \
		(((lvl0_state) << PSTATE_ID_SHIFT) | ((type) << PSTATE_TYPE_SHIFT))

/* Make composite power state parameter till level 1 */
#define qti_make_pwrstate_lvl1(lvl1_state, lvl0_state, type) \
		(((lvl1_state) << QTI_LOCAL_PSTATE_WIDTH) | \
		qti_make_pwrstate_lvl0(lvl0_state, type))

/* Make composite power state parameter till level 2 */
#define qti_make_pwrstate_lvl2(lvl2_state, lvl1_state, lvl0_state, type) \
		(((lvl2_state) << (QTI_LOCAL_PSTATE_WIDTH * 2)) | \
		qti_make_pwrstate_lvl1(lvl1_state, lvl0_state, type))

/* Make composite power state parameter till level 3 */
#define qti_make_pwrstate_lvl3(lvl3_state, lvl2_state, lvl1_state, lvl0_state, type) \
		(((lvl3_state) << (QTI_LOCAL_PSTATE_WIDTH * 3)) | \
		qti_make_pwrstate_lvl2(lvl2_state, lvl1_state, lvl0_state, type))

/*
 * Backend-provided, 0-terminated array of the composite idle power states this
 * platform supports (deepest state last, immediately before the terminator).
 * Defined by the platform PM backend: e.g. hoya_pm.c advertises WFI-based CPU
 * standby only, while qtiseclib_pm.c advertises the firmware power-down ladder.
 */
const unsigned int *plat_qti_pm_idle_states(void);

/* Translate an HLOS StateID field to the platform's PSCI local state. */
uint8_t plat_qti_map_pstate_state(unsigned int level, uint8_t state_id);

typedef struct chip_id_info {
	uint16_t jtag_id;
	uint16_t chipinfo_id;
} chip_id_info_t;

/* Assign or de-assign the system dump table region. */
int qti_assign_dump_table_region(uintptr_t is_assign, uintptr_t addr,
				 size_t size);

#endif /* QTI_PLAT_H */
