/*===========================================================================
  Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
  All rights reserved.
  Confidential and Proprietary - Qualcomm Technologies, Inc.
===========================================================================*/

#ifndef TMECOM_ERRNO_H
#define TMECOM_ERRNO_H

/* Qualcomm-specific error codes. Must be aligned with clients to ensure that
   the correct busy codes are communicated for retry logic. */
typedef enum {
	E_FAILURE = 1,
	E_AGAIN = 9,
	E_IN_PROGRESS = 12,
	E_NO_MEMORY = 15,
	E_INVALID_ARG = 16,
	E_BAD_DATA = 20,
	E_DATA_TOO_LARGE = 23,
	E_NO_DEV = 24,
	E_TIMER_EXP = 30,
} IxErrnoType;

#endif /* TMECOM_ERRNO_H */
