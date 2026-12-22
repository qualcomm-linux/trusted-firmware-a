/*
 * Copyright (c) 2026 Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef NCC_TIMER_H
#define NCC_TIMER_H

#include <stdint.h>

/* No interrupt-producing timer. Zero instead means an expired deadline. */
#define NCC_TIMER_UNSET UINT64_MAX

/* Save this CPU's NS timers and return the earliest physical wake deadline. */
uint64_t ncc_timer_save(unsigned int core);
void ncc_timer_restore(unsigned int core);

#endif /* NCC_TIMER_H */
