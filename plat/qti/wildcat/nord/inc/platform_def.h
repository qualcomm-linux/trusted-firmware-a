/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef PLATFORM_DEF_H
#define PLATFORM_DEF_H

/* Enable the dynamic translation tables library. */
#define PLAT_XLAT_TABLES_DYNAMIC 1

#include <common_def.h>
#include <cpucp_hwio.h>

#include <qti_board_def.h>
#include <qti_platform_pm.h>

/*----------------------------------------------------------------------------*/

/*
 * Platform specific page table and MMU setup constants.
 */
#define MAX_MMAP_REGIONS (PLAT_QTI_MMAP_ENTRIES)

/*
 * Platform specific page table and MMU setup constants
 */
#define MAX_XLAT_TABLES 16

#define PLAT_PHY_ADDR_SPACE_SIZE (1ull << 36)
#define PLAT_VIRT_ADDR_SPACE_SIZE (1ull << 36)

#define ARM_CACHE_WRITEBACK_SHIFT 6

/*
 * Some data must be aligned on the biggest cache line size in the platform.
 * This is known only to the platform as it might have a combination of
 * integrated and external caches.
 */
#define CACHE_WRITEBACK_GRANULE (1 << ARM_CACHE_WRITEBACK_SHIFT)

/*
 * One cache line needed for bakery locks on ARM platforms
 */
#define PLAT_PERCPU_BAKERY_LOCK_SIZE (1 * CACHE_WRITEBACK_GRANULE)

/*----------------------------------------------------------------------------*/
/* GIC-700 constants */
/*----------------------------------------------------------------------------*/
#define BASE_GICD_BASE 0x17000000
#define BASE_GICR_BASE 0x17080000
#define BASE_GICC_BASE 0x0
#define BASE_GICH_BASE 0x0
#define BASE_GICV_BASE 0x0

#define QTI_GICD_BASE BASE_GICD_BASE
#define QTI_GICR_BASE BASE_GICR_BASE
#define QTI_GICC_BASE BASE_GICC_BASE

/*----------------------------------------------------------------------------*/
/* UART related constants. */
/*----------------------------------------------------------------------------*/
#define UART_BASE_ADDR 0x00884000 /* QUPV3_2_SE1 */
#define PLAT_QTI_UART_BASE UART_BASE_ADDR
#define QTI_PMIC_ARB_BASE U(0x0C400000)
#define GENI4_CFG 0x0
#define GENI4_IMAGE_REGS 0x100
#define GENI4_DATA 0x600

/* COMMON STATUS/CONFIGURATION REGISTERS AND MASKS */
#define GENI_STATUS_REG (GENI4_CFG + 0x00000040)
#define GENI_STATUS_M_GENI_CMD_ACTIVE_MASK (0x1)
#define UART_TX_TRANS_LEN_REG (GENI4_IMAGE_REGS + 0x00000170)

/* MASTER/TX ENGINE REGISTERS */
#define GENI_M_CMD0_REG (GENI4_DATA + 0x00000000)

/* FIFO, STATUS REGISTERS AND MASKS */
#define GENI_TX_FIFOn_REG (GENI4_DATA + 0x00000100)

#define GENI_M_CMD_TX (0x08000000)

/*----------------------------------------------------------------------------*/
/* Device address space for mapping. Excluding starting 1MB */
/*----------------------------------------------------------------------------*/
#define QTI_DEVICE_BASE 0x100000
#define QTI_DEVICE_SIZE (0x80000000 - QTI_DEVICE_BASE)

/* APSS and AOSS register bases used by the PDC driver. */
#define QTI_APSS_HM_BASE U(0x17000000)
#define QTI_AOSS_BASE U(0x0B000000)

/*----------------------------------------------------------------------------*/
/* Devices for re-mapping as read-only (QTI_DEVICE cover all as RW) */
/*----------------------------------------------------------------------------*/

#define QTI_TME_FUSE_CONTROLLER_BASE    0x360C0000
#define QTI_TME_FUSE_CONTROLLER_LENGTH  0x20000   /* (128 KB) */

#define QTI_SEC_PRNG_BASE            0x010C0000 /* RNG_CM_CM_SOC_QRNG_CM */
#define QTI_PRNG_LENGTH              0x00001000

/*----------------------------------------------------------------------------*/
/* BL31 specific defines. */
/*----------------------------------------------------------------------------*/
#define TFA_SHARED_MEMORY_BASE	ULL(0xBC300000)
/*
 * This region is used for communication between the secure monitor and a
 * specific secure OS component. It is only required when that component is
 * present on the platform; it is not present here, so the size is set to 0.
 */
#define TFA_SHARED_MEMORY_SIZE	0x0
#define BL31_BASE (TFA_SHARED_MEMORY_BASE + TFA_SHARED_MEMORY_SIZE)

/*
 * Maximum BL31 size is 0xFF000 (1020 KB)
 * 
 * 0xBC3F_F000 - 0xBC40_0000 (4 KB) is reserved for FF-A communication
 * between secure OS and QTI TEE LSP.
 */
#define BL31_SIZE 0x000A6000	/* 664 KB */

#define BL31_LIMIT (BL31_BASE + BL31_SIZE)

/*----------------------------------------------------------------------------*/
/* SHARED_IMEM address space for mapping */
/*----------------------------------------------------------------------------*/
#define SHARED_IMEM_BASE ULL(0x14680000)
#define SHARED_IMEM_SIZE 0x00001000

/* Shared-IMEM pointer slot for the BL31 ring-buffer console. */
#define TFA_BL31_RING_LOG_BASE (SHARED_IMEM_BASE + ULL(0xCF0))

/*----------------------------------------------------------------------------*/
/* TFA address space for mapping */
/*----------------------------------------------------------------------------*/
#define TFA_IMEM_BASE ULL(0x146A1000)
/* TF-A IMEM allocation. */
#define TFA_IMEM_SIZE 0x00002000

/* BL31 ring buffer resides in the NORD IMEM allocation. */
#define TFA_BL31_RING_BUFFER_IN_TZ_IMEM_BASE (TFA_IMEM_BASE)

/*----------------------------------------------------------------------------*/
/* Shared IMEM space */
/*----------------------------------------------------------------------------*/
/*
 * ==========================
 * 100K starting 0x14694000
 * ==========================
 * Keep the address layout in sync across the relevant firmware images.
 * The first two pages after the reserved area are allocated to TF-A.
 *
 * Start Address    Page Size       Region
 * =======================================
 * 14694000         52K             Reserved
 * 146A1000         4K              TFA ringbuffer
 * 146A2000         4K              TFA Reserved
 * ... other shared data
 */
/*----------------------------------------------------------------------------*/
/* AOP CMD DB  address space for mapping */
/*----------------------------------------------------------------------------*/
#define QTI_AOP_CMD_DB_BASE ULL(0x87148000)
#define QTI_AOP_CMD_DB_SIZE 0x00020000

/*----------------------------------------------------------------------------*/
/* SMEM base address                                                          */
/*----------------------------------------------------------------------------*/
#define QTI_SMEM_BASE ULL(0x89B00000)
#define QTI_SMEM_SIZE ULL(0x00400000)

/*----------------------------------------------------------------------------*/
/* ICB/NoC error register window (drivers/qti/icb)                           */
/*----------------------------------------------------------------------------*/
#define QTI_NOC_ERR_BASE ULL(0x200100000)
#define QTI_NOC_ERR_SIZE ULL(0x24000000)

/*----------------------------------------------------------------------------*/
/* LC PON register offsets */
/*----------------------------------------------------------------------------*/
#define QTI_PS_HOLD_REG 0xC264000
#define PON_PS_HOLD_RESET_CTL 0x852
#define PON_PS_HOLD_RESET_CTL2 0x853
#define PON_SOFT_RB_SPARE 0x7148

/*
 * TCSR reboot-reason scratch register (TCSR_TCSR_REGS_REG_BASE + 0x99000,
 * where TCSR_TCSR_REGS_REG_BASE is CORE_TOP_CSR_BASE-family but at its own
 * offset on Nord).
 */
#define TCSR_BOOT_MISC_DETECT 0x01FD9000

#define SPMI_ARB_APID_MAP_BASE	0x0C402000U
#define SPMI_ARB_CHNL_BASE	0x0C500000U
#define SPMI_ARB_CHNL_STRIDE	0x1000U
#define SPMI_ARB_NUM_APID	1024U

#define SPMI_ARB_HAS_OWNER_CHECK	1
#define SPMI_ARB_OWNER_MAP_BASE	0x0C42D000U
#define SPMI_ARB_OWNER_STRIDE	0x4U
#define SPMI_ARB_OWNER_EE	0U

/*----------------------------------------------------------------------------*/
/* Nord MD to SAIL communication registers and values                          */
/*----------------------------------------------------------------------------*/
#define QTI_TCSR_MAIN2SAIL_GP_NONSEC_STATUS7_REG	U(0x01F7A028)
#define QTI_TCSR_MAIN2SAIL_GP_NONSEC_STATUS8_REG	U(0x01F7A02C)
#define QTI_TCSR_SAIL2MAIN_GP_NONSEC_SHADOW_STATUS4_REG	U(0x01F7B014)

#define QTI_APSS_INTU_TZ_IPC_INTERRUPT			U(0x17824004)
#define QTI_APSS_INTU_TZ_IPC_INTERRUPT_SMSS_TZ_IPC_BMSK	U(0x0080000)

#define QTI_MD_SD_MSG_TYPE_SHIFT	U(16)
#define QTI_MD_SD_MSG_TYPE_MASK		(U(0xFF) << QTI_MD_SD_MSG_TYPE_SHIFT)
#define QTI_MD_SD_SUBSYS_TYPE_SHIFT	U(24)
#define QTI_MD_SD_SUBSYS_TYPE_MASK	(U(0xFF) << QTI_MD_SD_SUBSYS_TYPE_SHIFT)

#define QTI_SAIL_RESET_READY		U(0xA0300100)
#define QTI_PSCI_GRACEFUL_SHUTDOWN_CMD	U(0x5AF00004)
#define QTI_PSCI_HARD_RESET_CMD		U(0x5AF00005)
#define QTI_MD_GRACEFUL_SHUTDOWN	U(0xB2200430)
#define QTI_MD_SOC_HR			U(0xB2200510)
#define QTI_MD_SD_TZ_SRC		U(0xB2)
#define QTI_MD_SD_NO_ACK		U(0x10)
#define QTI_MD_SD_WAIT_FOR_ACK		U(0x20)

/*
 * The Qualcomm QGIC2 implementation seems to have PIDR0-4 and PIDR4-7
 * erroneously swapped for some reason. PIDR2 is actually at 0xFD8.
 * Override the address in <drivers/arm/gicv2.h> to avoid a failing assert().
 */
#define GICD_PIDR2_GICV2 U(0xFFE8)


/* Boot IMEM region */
#define BOOT_IMEM_BASE ULL(0x14800000)
#define BOOT_IMEM_SIZE 0x00400000

/* Number of boot image entries supported for the platform */
#define BOOT_IMAGES_NUM_ENTRIES 25

/*
 * TZ AC config and HYP AC config SW ids, base addresses and sizes.
 */
#define TZ_AC_CONFIG_SW_TYPE		0x96
#define HYP_AC_CONFIG_SW_TYPE		0x97
#define TZ_TZ_AC_CONFIG_BASE_ADDR	UL(0xBC000000)
#define TZ_TZ_AC_CONFIG_SIZE		0x10000		/* 64 KB */
#define TZ_HYP_AC_CONFIG_BASE_ADDR	UL(0x83DE7000)
#define TZ_HYP_AC_CONFIG_SIZE		0x10000		/* 64 KB */

/* SCMI channel parameters for CPUCP communication.                          */
/*                                                                            */
/* Mailbox:  CPUCP DTIM0 + 0x3000 = 0x18b33000 (AP Secure to CPUCP buffer)  */
/* Doorbell: APSS_INTU TZ_IPC_INTERRUPT (0x17824004), OSM_IPC bit 28         */
/*----------------------------------------------------------------------------*/

/* SCMI shared-memory mailbox: AP Secure to CPUCP IPC buffer in CPUCP DTIM0. */
#define QTI_SCMI_MBX_MEM_BASE		APSEC_CPUCP_SCMI_IPC_BASE
#define QTI_SCMI_MBX_MEM_SIZE		APSEC_CPUCP_SCMI_IPC_SIZE

/* AP to CPUCP doorbell: write OSM_IPC bit to APSS_INTU TZ_IPC_INTERRUPT. */
#define QTI_SCMI_DB_REG_ADDR		APSS_SHARED_TZ_IPC_INTERRUPT_ADDR
#define QTI_SCMI_DB_MODIFY_MASK		APSS_SHARED_TZ_IPC_INTERRUPT_BIT
#define QTI_SCMI_DB_PRESERVE_MASK	(0xFFFFFFFeU)

/* Poll delay (us) and timeout (us) for SCMI command completion. */
#define QTI_SCMI_POLL_DELAY_US		(0U)
#define QTI_SCMI_TIMEOUT_US		(500000U)

#if SPMC_AT_EL3

/*
 * Number of Secure Partitions supported.
 * SPMC at EL3, uses this count to configure the maximum number of supported
 * secure partitions.
 */
#define SECURE_PARTITION_COUNT		1

/*
 * Number of Normal World Partitions supported.
 * SPMC at EL3, uses this count to configure the maximum number of supported
 * NWd partitions.
 */
#define NS_PARTITION_COUNT		1

/*
 * Number of Logical Partitions supported.
 * SPMC at EL3, uses this count to configure the maximum number of supported
 * logical partitions.
 */
#define MAX_EL3_LP_DESCS_COUNT		1

/*
 * Secure memory region reserved for the SPMC to store transaction
 * descriptors while memory is shared/lent between OP-TEE and TF-A.
 */
#define PLAT_SPMC_SHMEM_DATASTORE_SIZE	(4 * 1024)

#endif /* SPMC_AT_EL3 */

/*----------------------------------------------------------------------------*/
/* TME shared mailbox RAM                                                     */
/*----------------------------------------------------------------------------*/
#define QTI_TME_MBOX_RAM_HIGH		0x3623e800
#define QTI_TME_MBOX_RAM_HIGH_SIZE	0x00001000

/*----------------------------------------------------------------------------*/
/* TFA MBOX interrupt-set register used to signal the TME                     */
/*----------------------------------------------------------------------------*/
#define QTI_TFA_TME_MBOX_INTERRUPT	0x17824010
#define QTI_TFA_TME_MBOX_INTERRUPT_MSK	0x1

#endif /* PLATFORM_DEF_H */
