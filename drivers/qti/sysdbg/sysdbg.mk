#
# Copyright (c) 2026, Qualcomm Innovation Center, Inc. All rights reserved.
#
# SPDX-License-Identifier: BSD-3-Clause
#

# System Debug Image (SDI) reset-path driver.
#
# A platform enables SDI by including this file, normally under
# QTI_SDI_BUILD=1; it defines QTI_SDI_BUILD for the code.
#
# Options:
#   SYSDBG_DCC      1: build the DCC support (default set per chipset)
#
# CHIPSET selects drivers/qti/sysdbg/${CHIPSET}/ and its sysdbg_chip.mk, which
# lists the chipset sources and its option defaults.

SYSDBG_PATH		:=	drivers/qti/sysdbg

PLAT_INCLUDES		+=	-Iinclude/drivers/qti/sysdbg			\
				-Iinclude/drivers/qti/sysdbg/${CHIPSET}

QTI_SDI_BUILD		:=	1
$(eval $(call add_define,QTI_SDI_BUILD))

include ${SYSDBG_PATH}/${CHIPSET}/sysdbg_chip.mk

BL31_SOURCES		+=	${SYSDBG_PATH}/sysdbg_main.c			\
				${SYSDBG_PATH}/sysdbg_log.c			\
				${SYSDBG_PATH}/asm/sysdbg_save_ctxt_armv8.S	\
				${SYSDBG_CHIP_SOURCES}

ifeq (${SYSDBG_DCC},1)
$(eval $(call add_define,SYSDBG_DCC))
BL31_SOURCES		+=	${SYSDBG_PATH}/sysdbg_dcc.c			\
				${SYSDBG_PATH}/sysdbg_dcc_hal.c
endif
