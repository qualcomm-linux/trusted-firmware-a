#
# Copyright (c) 2025, Qualcomm Technologies, Inc. and/or its subsidiaries.
#
# SPDX-License-Identifier: BSD-3-Clause
#

# QTI TME (Trust Management Engine) driver. Provides the tmecom transport
# layer (tmecom/inc/tmecom_tfa.h) and the tmeintf passthrough API
# (tmeintf/tme_interfaces.h). Include this from a platform.mk.

TME_DRIVER_PATH := drivers/qti/tme

BL31_SOURCES	+=	${TME_DRIVER_PATH}/tmecom/src/tmecom.c			\
			${TME_DRIVER_PATH}/tmecom/src/tmecom_crc.c		\
			${TME_DRIVER_PATH}/tmeintf/tme_passthrough.c

# TME FF-A handler: the TME service of the LSP that the Secure OS reaches over
# FF-A.
ifeq (${QTI_TME_FFA_HANDLER},1)
BL31_SOURCES	+=	${TME_DRIVER_PATH}/tme_ffa_handler/tme_ffa_handler.c
PLAT_INCLUDES	+=	-I${TME_DRIVER_PATH}/tme_ffa_handler
endif

# include/drivers/qti provides qti_mbox.h.
PLAT_INCLUDES	+=	-I${TME_DRIVER_PATH}/tmecom/inc				\
			-I${TME_DRIVER_PATH}/tmeintf				\
			-I${TME_DRIVER_PATH}/inc
