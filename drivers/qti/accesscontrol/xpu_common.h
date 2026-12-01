/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef XPU_COMMON_H
#define XPU_COMMON_H

#include <stdbool.h>
#include <stdint.h>

#include <drivers/qti/accesscontrol/accesscontrol.h>
#include <lib/utils_def.h>

/*
 * Interface shared by the XPU hardware revisions. Exactly one revision is
 * linked into a build, selected by XPU_VERSION in access_control.mk, so the
 * symbols below are defined by either xpu3/xpu3.c or xpu4/xpu4.c.
 *
 * The entry points deliberately take no configuration arguments. XPU3 reads
 * compiled-in tables from cfg/${CHIPSET}, whereas XPU4 has no build-time
 * configuration at all and fetches every structure from a config image
 * supplied at runtime. Keeping the tables out of the interface lets
 * access_control.c stay revision-agnostic.
 */

/*
 * Defines shared across every cfg/<soc> — hoist here so per-SoC headers only
 * carry what actually differs (ACC_XPU_ERR_INT_REG_NUM, GCR0 offsets, policy
 * tables). TCSR_TCSR_REGS_REG_BASE uses QTI_CORE_TOP_CSR_BASE which is
 * SoC-specific but the expression is identical; it is resolved lazily at the
 * point of use, after the per-SoC def header has been included.
 */
#define XPU_ADDR_TYPE(hwiosym)		HWIO_##hwiosym##_ADDR
#define ACC_XPU_ERR_NUM_PER_REG		32
#define TCSR_TCSR_REGS_REG_BASE		(QTI_CORE_TOP_CSR_BASE + 0x000c0000)

/*
 * Interface implemented by the XPU3 driver (xpu3/xpu3.c). The entry points
 * take no configuration arguments; the driver reads compiled-in tables from
 * cfg/${CHIPSET}, keeping access_control.c revision-agnostic.
 */

/* Interrupt context identifiers passed to xpu_print_log(). */
#define XPU_ERR_SEC_CTX		0
#define XPU_ERR_NON_SEC_CTX	1

/*
 * Bit position marking a region as secure. The permission values below match
 * the XPU3 RGn_CR1/CR3 register encoding directly; the XPU4 driver translates
 * them into QAD vectors internally.
 */
#define XPU_DOMAIN_SEC_SHIFT	8

/*
 * Unified VMID/domain permission bitmask constants for vm_to_perm_mask().
 * These are the TZBSP_DOMAIN_* / TZBSP_VMID_* values used by the XPU4 path.
 * XPU3 uses domain_type values (MSA_DOMAIN etc.) from the enum below instead.
 */
#define AC_VMID_VMID_0_BIT	(1U << 0)   /* default NS VMID (HLOS/HYP) */
#define AC_DOMAIN_AOP_BIT	(1U << 27)  /* AOP / RPM domain */
#define AC_DOMAIN_TZ_BIT	(1U << 28)  /* TZ / EL3 domain */
#define AC_DOMAIN_MSA_BIT	(1U << 31)  /* MSA / Modem domain */

enum domain_type {
	NO_DOMAIN = 0,
	APPS_NS_DOMAIN = BIT(0),
	APPS_S_DOMAIN = BIT(0) | BIT(XPU_DOMAIN_SEC_SHIFT),
	QAD0_NS_DOMAIN = BIT(1),
	QAD1_NS_DOMAIN = BIT(2),
};

#define MSA_DOMAIN	QAD0_NS_DOMAIN
#define SPU_DOMAIN	QAD1_NS_DOMAIN

enum device_type {
	DEVICE_MODEM = 30,
	DEVICE_MSS_NAV = 35,
};

/* One XPU error interrupt status or enable register. */
struct xpu_intr_reg_dtls {
	uintptr_t xpu_intr_reg_addr;
	uintptr_t xpu_intr_reg_mask;
};

/* Maps a bit in an error status register back to the XPU that raised it. */
struct xpu_err_pos_to_hal_map {
	uint32_t bit_mask;
	uint8_t xpu;
};

/*
 * Prepare the configuration source, before anything reads a configuration
 * structure from it. Returns 0 on success.
 *
 * XPU3 has nothing to do: its tables are compiled in. XPU4 parses and validates
 * the access-control config image here, which both the XPU and the VMIDMT
 * driver then read from, so this must run before either is configured.
 */
int acc_cfg_init(void);

/*
 * Report whether this execution environment may write the given address under
 * the XPU protection policy. Returns 0 on success, with *can_write set.
 *
 * Needed because some registers share a 4 KB page with assets another
 * environment owns, leaving TZ read-only on them; writing anyway would fault or
 * be silently dropped.
 */
int xpu_can_write(uintptr_t addr, bool *can_write);

/*
 * Apply the complete static protection policy: prepare the master-side MPU
 * regions that xpu_mem_assign() later hands out, program every XPU instance,
 * cover TZ's own assets, then enable the error interrupts in the aggregator.
 * The ordering between those steps is revision-specific and kept internal.
 */
void xpu_do_static_config(void);

/*
 * Register the XPU error interrupt handlers. Returns 0 on success. The
 * interrupt numbers are revision-specific: XPU3 uses compile-time ids while
 * XPU4 reads them from the config image.
 */
int xpu_register_interrupts(void);

/*
 * Decode and report a pending XPU violation. Called from interrupt context;
 * ctx is one of the XPU_ERR_*_CTX identifiers above.
 */
void xpu_print_log(void *ctx);

/*
 * Grant the given device read and write access to [start, end], expressed as
 * domain_type permission masks. Returns 0 on success.
 */
/*
 * Map an AC_VM_* identifier to the perm_r/perm_w bitmask for xpu_mem_assign().
 * Returns 0 for VMs not handled on this XPU revision (caller skips them).
 *
 * XPU4: returns AC_DOMAIN_* or AC_VMID_* values that
 *        xpu4_domain_mask_to_qad_vector() converts to QAD vectors.
 * XPU3: returns domain_type bitmask values written directly to CR1/CR3
 *        (MSA_DOMAIN=BIT(1), SPU_DOMAIN=BIT(2), etc.).
 *        HLOS/TZ/RPM return 0 -- slave-side DDR on XPU3 is handled
 *        via UMR permissions set at static config time.
 */
static inline uint32_t vm_to_perm_mask(uint32_t vm_id)
{
	switch (vm_id) {
#if XPU_VERSION == 4
	case AC_VM_MSS_MSA:
	case AC_VM_MSS_NAV:
		return AC_DOMAIN_MSA_BIT;
	case AC_VM_TZ:
		return AC_DOMAIN_TZ_BIT;
	case AC_VM_RPM:
		return AC_DOMAIN_AOP_BIT;
	case AC_VM_HLOS:
		return AC_VMID_VMID_0_BIT;
#elif XPU_VERSION == 3
	case AC_VM_HLOS:
		return APPS_NS_DOMAIN;
	case AC_VM_TZ:
		return APPS_S_DOMAIN;
	case AC_VM_MSS_MSA:
	case AC_VM_MSS_NAV:
		return (uint32_t)MSA_DOMAIN;  /* BIT(1) -> CR1/CR3 field */
#endif
	default:
		return 0U;
	}
}

int xpu_mem_assign(enum device_type device, enum domain_type domain,
		   uintptr_t start, uintptr_t end,
		   uint32_t perm_r, uint32_t perm_w);

/*
 * Map an AC_VM_* identifier to its master-side device (DEVICE_MODEM,
 * DEVICE_MSS_NAV, …). Returns -1 for VMs that have no master-side MPU on this
 * XPU revision. Implemented per-revision in xpu3/xpu3.c and xpu4/xpu4.c.
 */
int xpu_vm_to_device(uint32_t vm_id);

/*
 * Program the DDR slave-side XPU for every region in mem_regions[0..count-1].
 * Called after all master-side MPU work is done. Implemented per-revision:
 * XPU3 calls xpu3_ddr_assign(); XPU4 is a no-op (DDR is handled by
 * xpu_mem_assign() directly on that revision).
 */
int xpu_assign_ddr_regions(const qti_accesscontrol_mem_t *mem_regions,
			    uint32_t count, enum domain_type domain,
			    uint32_t perm_r, uint32_t perm_w);

#endif /* XPU_COMMON_H */
