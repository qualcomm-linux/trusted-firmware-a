#
# Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
#
# SPDX-License-Identifier: BSD-3-Clause
#

$(eval $(call add_define,QTI_SMP2P_ENABLED))

SMP2P_DRV_PATH	:=	drivers/qti/smp2p

PLAT_INCLUDES	+=	-I$(SMP2P_DRV_PATH)			\
			-Iinclude/drivers/qti/smp2p

BL31_SOURCES	+=	$(SMP2P_DRV_PATH)/smp2p.c		\
			$(SMP2P_DRV_PATH)/smp2p_plat.c
