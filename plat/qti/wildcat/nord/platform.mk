# Copyright (c) 2026 Qualcomm Technologies, Inc. and/or its subsidiaries.
# SPDX-License-Identifier: BSD-3-Clause
#
# Make for Nord QTI platform.

PLAT_QTI_ROOT		:=	plat/qti
QTI_PLAT_PATH		:=	plat/qti/wildcat
QTI_COMMON_PATH		:=	plat/qti/common
CHIPSET			:=	nord
PLATFORM		:=	nord

ARM_ARCH_MAJOR := 9

QTI_NCC_CPU		:= 1

# Build the PSCI CPU topology from the per-SKU disabled-core fuse info that
# XBL publishes in socinfo SMEM (e.g. IQ10 SKUs with 17 of 18 cores).
QTI_CPU_TOPOLOGY_FROM_FUSES	:= 1
$(eval $(call add_define,QTI_CPU_TOPOLOGY_FROM_FUSES))
$(eval $(call add_define,QTI_NORD_LPM))
$(eval $(call add_define,QTI_SAIL_COMM))

# Turn On Separate code & data.
SEPARATE_CODE_AND_RODATA	:=	1
USE_COHERENT_MEM		:=	1
WARMBOOT_ENABLE_DCACHE_EARLY	:=	1
HW_ASSISTED_COHERENCY		:=	0

# Disable console crash reporting
CRASH_REPORTING			:= 	0

BRANCH_PROTECTION := 1

ENABLE_FEATURE_PAUTH := 1
FEATURE_DETECTION := 1

# Disable the PSCI platform compatibility layer
ENABLE_PLAT_COMPAT		:=	0

# Enable PSCI v1.0 extended state ID format
PSCI_EXTENDED_STATE_ID	:=  1
ARM_RECOM_STATE_ID_ENC  :=  1
PSCI_OS_INIT_MODE	:=  1

COLD_BOOT_SINGLE_CPU		:=	1
PROGRAMMABLE_RESET_ADDRESS	:=	1

RESET_TO_BL31			:=	0

MULTI_CONSOLE_API		:=	1

# Support for TRNG SVC
TRNG_SUPPORT := 1

# Use the SoC QRNG for early boot entropy.
$(eval $(call add_define, QTI_USE_SEC_PRNG))

# Enable RNDR RNG feature
ENABLE_FEAT_RNG := 0

# Enabled HCX
ENABLE_FEAT_HCX := 1
# Enabled AMU
ENABLE_FEAT_AMU := 1
# Enable FGT
ENABLE_FEAT_FGT := 1
# Enable ECV
ENABLE_FEAT_ECV := 1
# Disable TRF access for NS
ENABLE_TRF_FOR_NS := 0

# Overriding default value, so that EL1 context registers are initialized
SPMD_SPM_AT_SEL2 := 0
ENABLE_FEAT_SEL2 := 0

# HWTRACE Support
QTI_HWTRACE_SUPPORT := 0

QTI_SDI_BUILD := 1

QTI_UART_CONSOLE := ${DEBUG}

CTX_INCLUDE_AARCH32_REGS		:=	0

# Disable WORKAROUND_CVE_2017_5715
WORKAROUND_CVE_2017_5715		:=	0
# Enable WORKAROUND_CVE_2018_3639
WORKAROUND_CVE_2018_3639		:=	1
# Enable DYNAMIC_WORKAROUND_CVE_2018_3639
DYNAMIC_WORKAROUND_CVE_2018_3639	:=	1
# Disable WORKAROUND_CVE_2022_23960
WORKAROUND_CVE_2022_23960		:=	0
# Disable WORKAROUND_CVE_2024_5660
WORKAROUND_CVE_2024_5660		:=	0

# Disable Widewine
CROS_WIDEVINE_SMC 			:=	0

# Enable runtime debug configuration (allows platform to control debug
# settings at runtime)
PLAT_RUNTIME_DEBUG_CFG		:= 1

# Enable stack protector.
ENABLE_STACK_PROTECTOR := strong

# Enable assertions.
ENABLE_ASSERTIONS		:=	1

# Enable backtrace dumps.
ENABLE_BACKTRACE		:=	1

QTI_EXTERNAL_INCLUDES	:=	-I${QTI_PLAT_PATH}/${CHIPSET}/inc			\
				-I${QTI_PLAT_PATH}/common/inc/$(ARCH)			\
				-I${QTI_COMMON_PATH}/inc/$(ARCH)			\
				-I${QTI_COMMON_PATH}/inc				\
				-I${QTI_PLAT_PATH}/common/inc				\
				-I${PLAT_QTI_ROOT}/common/inc/$(ARCH)			\
				-I${PLAT_QTI_ROOT}/cpu/ncc/include			\
				-I${PLAT_QTI_ROOT}/common/inc				\
				-Iinclude/drivers/qti/sec_core/${CHIPSET}		\

QTI_BL31_SOURCES	:=	$(QTI_PLAT_PATH)/common/src/$(ARCH)/wildcat_helpers.S	\
				$(PLAT_QTI_ROOT)/common/src/$(ARCH)/qti_uart_console.S	\
				$(PLAT_QTI_ROOT)/common/src/$(ARCH)/qti_ringbuf_console.S	\
				$(PLAT_QTI_ROOT)/common/src/qti_ringbuf_console_helper.c	\
				$(QTI_PLAT_PATH)/common/src/$(ARCH)/wildcat_pauth.c     \
				$(QTI_COMMON_PATH)/src/pm_ps_hold.c			\
				$(QTI_PLAT_PATH)/common/src/$(ARCH)/wildcat_unhandled_exception_asm.S \
				$(PLAT_QTI_ROOT)/common/src/qti_stack_protector.c	\
				$(QTI_COMMON_PATH)/src/qti_bl31_setup.c		\
				$(QTI_COMMON_PATH)/src/qti_common.c			\
				$(QTI_COMMON_PATH)/src/qti_interrupt_svc_el3.c	\
				$(PLAT_QTI_ROOT)/common/src/qti_gic_v3.c		\
				$(PLAT_QTI_ROOT)/common/src/qti_interrupt_svc.c		\
				$(QTI_COMMON_PATH)/src/qti_syscall.c			\
				$(QTI_COMMON_PATH)/src/qti_sip_platform.c	\
				$(QTI_PLAT_PATH)/common/src/wildcat_topology.c	\
				$(QTI_PLAT_PATH)/common/src/wildcat_rng.c		\
				$(QTI_COMMON_PATH)/src/spmi_arb.c			\
				$(QTI_PLAT_PATH)/common/src/wildcat_plat_helpers.c \
				$(QTI_PLAT_PATH)/common/src/wildcat_bl31_setup.c \
				$(QTI_PLAT_PATH)/${CHIPSET}/src/plat_cpuss_config.c \
				drivers/qti/sec_core/sec_core.c 			\
				drivers/qti/sec_core/${CHIPSET}/sec_core_cfg.c 		\
				drivers/qti/crypto/rng.c
#
# PSCI ops wrapper: use the common qti_pm.c which calls plat_qti_pwr_*
# hooks implemented in plat/qti/cpu/ncc/src/qcom_ncc_psci.c.
# (plat/qti/wildcat/common/src/qti_pm.c uses bl31qtilib_* and is NOT
# used for NCC targets.)
#
QTI_BL31_SOURCES	+=	$(PLAT_QTI_ROOT)/common/src/qti_pm.c		\
				$(PLAT_QTI_ROOT)/common/src/pm_ps_hold.c


PLAT_INCLUDES		:=	-Iinclude/plat/common/					\

PLAT_INCLUDES		+=	${QTI_EXTERNAL_INCLUDES}
PLAT_INCLUDES		+=	-I${QTI_COMMON_PATH}/inc/$(ARCH)

include lib/xlat_tables_v2/xlat_tables.mk
include drivers/qti/smem/smem.mk
include drivers/qti/chipinfo/chipinfo.mk
include drivers/qti/smmu/smmu.mk
# nord programs the GPU SMMU HSR from clocked_boot_init(); gate that path on.
QTI_SMMU_GPU_CLOCKED	:=	1
$(eval $(call add_define,QTI_SMMU_GPU_CLOCKED))
PLAT_INCLUDES += -Iinclude/drivers/qti/qtimer/${CHIPSET}

QTI_USE_NCC_QTIMER	:=	1
$(eval $(call add_define,QTI_USE_NCC_QTIMER))
include drivers/qti/cpucp/cpucp.mk
include drivers/qti/hwmutex/hwmutex.mk
include drivers/qti/pdc/pdc.mk

PLAT_BL_COMMON_SOURCES	+=	${XLAT_TABLES_LIB_SRCS}					\
				plat/common/aarch64/crash_console_helpers.S    \
				common/desc_image_load.c			\
				lib/bl_aux_params/bl_aux_params.c		\

include lib/coreboot/coreboot.mk

ifeq (${SPMC_AT_EL3},1)
include lib/libfdt/libfdt.mk
include common/fdt_wrappers.mk
BL31_SOURCES	+=	${FDT_WRAPPERS_SOURCES}					\
			common/uuid.c						\
			$(QTI_COMMON_PATH)/src/qti_el3_spmc.c

TOS_FW_CONFIG_DTS	:=	$(QTI_PLAT_PATH)/nord/fdts/nord_tos_fw_manifest.dts
FDT_SOURCES		+=	${TOS_FW_CONFIG_DTS}
endif

# Logical partition (EL3 LSP) used by OP-TEE to
# reach services in EL3 over FF-A.
QTI_TEE_LSP	?=	$(if $(filter 1,${SPMC_AT_EL3}),1,0)
$(eval $(call assert_boolean,QTI_TEE_LSP))
$(eval $(call add_define,QTI_TEE_LSP))
ifeq (${QTI_TEE_LSP},1)
ifneq (${SPMC_AT_EL3},1)
$(error QTI_TEE_LSP=1 requires SPMC_AT_EL3=1)
endif
BL31_SOURCES	+=	${PLAT_QTI_ROOT}/common/src/qti_el3_spmc_tee_lsp.c
endif

#### GIC related configuration ####
# GIC-700 is based on GICv4.1
GIC_ENABLE_V4_EXTN	:=	1
# GIC support extended PPI and SPI interrupt ranges
GIC_EXT_INTID		:=	1
# GIC-700 uses the GIC-600 driver with extended INTID support
GICV3_SUPPORT_GIC600	:=	1
# Include GICv3 driver files
include drivers/arm/gic/v3/gicv3.mk

#GIC sources.
GIC_SOURCES		:=	plat/common/plat_gicv3.c			\
				${GICV3_SOURCES}
#### End GIC related configuration ####

#Timer sources
TIMER_SOURCES		:=	drivers/delay_timer/generic_delay_timer.c	\
				drivers/delay_timer/delay_timer.c		\

#Disable SMCCC_ARCH_SOC_ID support to ensure legacy Linux kernel socinfo
#driver can expose older soc_id format
$(eval $(call add_define, QTI_NO_SMCC_ARCH_SOC_ID))

CPU_SOURCES		:=	$(QTI_PLAT_PATH)/common/src/aarch64/qcom_oryon_v1.S

#
# CPU-specific BL31 setup: select NCC (Oryon).
#
QTI_CPU_PATH		:=	plat/qti/cpu

BL31_CPU_SETUP_SRC	:=	$(QTI_CPU_PATH)/ncc/src/bl31_cpu_setup.c
# NCC PSCI platform hooks (plat_qti_pwr_* back-end for qti_pm.c)
BL31_SOURCES		+=	$(QTI_CPU_PATH)/ncc/src/qcom_ncc_psci.c	\
				drivers/qti/rsc/rsc.c			\
				drivers/qti/rsc/nord/rsc_target.c

#
# SCMI driver sources: ARM CSS SCMI stack.
#
# CPUCP on Nord implements only the Reset Domain protocol (0x16).
# The Power Domain (0x11) and System Power (0x12) protocols are not
# supported; skip the System Power version check in scmi_init() to
# prevent a timeout panic during channel initialisation.
#
SCMI_SKIP_SYS_PWR_PROTO_CHECK	:= 1
$(eval $(call add_define,SCMI_SKIP_SYS_PWR_PROTO_CHECK))

SCMI_SOURCES		:=	drivers/arm/css/scmi/scmi_common.c		\
				drivers/arm/css/scmi/scmi_pwr_dmn_proto.c	\
				drivers/arm/css/scmi/scmi_reset_domain_proto.c	\
				$(QTI_CPU_PATH)/ncc/src/ncc_cpu_power.c

BL31_SOURCES		+=	${QTI_BL31_SOURCES}				\
				${GIC_SOURCES}					\
				${TIMER_SOURCES}				\
				${CPU_SOURCES}					\
				${BL31_CPU_SETUP_SRC}				\
				${SCMI_SOURCES}

XPU_VERSION		:= 4
include drivers/qti/accesscontrol/access_control.mk
BL31_SOURCES		+=	$(QTI_PLAT_PATH)/${CHIPSET}/src/plat_ac_cfg.c
BL31_SOURCES += drivers/qti/qtimer/qtimer.c \
			drivers/qti/qtimer/qtimer_ncc.c \
			$(PLAT_QTI_ROOT)/common/src/qti_qtimer_platform.c


QTI_WATCHDOG_ENABLE := 1
QTI_WDOG_DEFS := nord
QTI_WDOG_VARIANT ?= windowed
QTI_WDOG_PLATFORM_SRC := $(QTI_PLAT_PATH)/common/src/qti_watchdog_platform.c

# TME service of the QTI TEE LSP: forwards the requests of OP-TEE to the TME.
# It needs QTI_TEE_LSP and the TME driver.
QTI_TME_FFA_HANDLER	?=	$(if $(filter 1,${QTI_TEE_LSP}),1,0)
$(eval $(call assert_boolean,QTI_TME_FFA_HANDLER))
$(eval $(call add_define,QTI_TME_FFA_HANDLER))

# Tmecom
include drivers/qti/tme/tme.mk

# Mailbox
QTI_MBOX		:=	1
QTI_MBOX_QMP		:=	1

include drivers/qti/mbox/mbox.mk

BL31_SOURCES		+=	$(QTI_PLAT_PATH)/common/src/qti_mbox_plat.c

include $(QTI_PLAT_PATH)/common/wildcat_common.mk

include drivers/qti/watchdog/watchdog.mk
PLAT_INCLUDES	+=	-Iinclude/drivers/qti/cpucp/${CHIPSET}

include drivers/qti/sail_comm/sail_comm.mk
include drivers/qti/cmd_db/cmd_db.mk
include drivers/qti/pwr_utils/pwr_utils.mk
include drivers/qti/rpmh/rpmh.mk

QTI_CLOCK_RAIL_VOTE := 1
include drivers/qti/clock/clock.mk
