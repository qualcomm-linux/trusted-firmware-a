#
# Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
#
# SPDX-License-Identifier: BSD-3-Clause
#

# Nord part of the SDI driver; included from drivers/qti/sysdbg/sysdbg.mk.

SYSDBG_CHIP_SOURCES	:=	${SYSDBG_PATH}/sysdbg_entry.S			\
				${SYSDBG_PATH}/sysdbg_mem_dump.c		\
				${SYSDBG_PATH}/nord/sysdbg_reset_check.c	\
				${SYSDBG_PATH}/nord/sysdbg_target.c
