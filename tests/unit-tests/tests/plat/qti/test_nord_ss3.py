#!/usr/bin/env python3
# Copyright (c) 2026 Qualcomm Technologies, Inc. and/or its subsidiaries.
# SPDX-License-Identifier: BSD-3-Clause

"""Run Nord SS3 register-model tests against production C using a host compiler.

Usage: python3 tests/unit-tests/tests/plat/qti/test_nord_ss3.py
No hardware or downloaded test framework is needed. This verifies programming
and rollback contracts, not physical power collapse or wake delivery.
"""

import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[5]
MOCKS = {
    "platform_def.h": """
#define QTI_AOSS_BASE 0x0b000000U
#define QTI_APSS_HM_BASE 0x17000000U
""",
    "arch_helpers.h": """
#include <stdint.h>
static inline void dsbsy(void) {}
static inline void isb(void) {}
uint64_t read_cntpct_el0(void);
""",
    "common/debug.h": """
#include <stdlib.h>
#define ERROR(...) ((void)0)
#define WARN(...) ((void)0)
#define panic() abort()
""",
    "lib/utils_def.h": """
#define U(x) x##U
#define BIT(x) (1U << (x))
""",
    "drivers/delay_timer.h": """
#include <stdbool.h>
#include <stdint.h>
uint64_t timeout_init_us(uint32_t usec);
bool timeout_elapsed(uint64_t timeout);
""",
    "lib/mmio.h": """
#ifndef TEST_MMIO_H
#define TEST_MMIO_H
#include <stdint.h>
uint32_t mmio_read_32(uintptr_t addr);
void mmio_write_32(uintptr_t addr, uint32_t val);
static inline void mmio_clrbits_32(uintptr_t a, uint32_t m)
{ mmio_write_32(a, mmio_read_32(a) & ~m); }
static inline void mmio_setbits_32(uintptr_t a, uint32_t m)
{ mmio_write_32(a, mmio_read_32(a) | m); }
static inline void mmio_clrsetbits_32(uintptr_t a, uint32_t m, uint32_t v)
{ mmio_write_32(a, (mmio_read_32(a) & ~m) | v); }
#endif
""",
}

TEST = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <drivers/qti/pdc/pdc_seq.h>
#include <ncc_system_pm.h>
#include <qti_platform_pm.h>

/* Literal reference addresses/values deliberately independent of driver macros. */
#define RSC 0x18900000U
#define SS 0x18878400U
#define LLCC_CTRL 0x21401000U
#define LLCC_STATUS 0x21401004U
#define VALID 0x80000000U

struct reg { uintptr_t addr; uint32_t value; };
static struct reg regs[128], writes[4096];
static unsigned int nr, nw, polls;
static bool stall_deactivate;
static uint64_t now, expire_during_llcc;

uint64_t read_cntpct_el0(void) { return now; }

static void put(uintptr_t addr, uint32_t value)
{
    for (unsigned int i = 0; i < nr; i++) {
        if (regs[i].addr == addr) { regs[i].value = value; return; }
    }
    assert(nr < 128);
    regs[nr++] = (struct reg){addr, value};
}

uint32_t mmio_read_32(uintptr_t addr)
{
    for (unsigned int i = 0; i < nr; i++)
        if (regs[i].addr == addr) return regs[i].value;
    return 0;
}

void mmio_write_32(uintptr_t addr, uint32_t value)
{
    assert(nw < 4096);
    writes[nw++] = (struct reg){addr, value};
    put(addr, value);
    if (addr == LLCC_CTRL) {
        if (value == 5 && !stall_deactivate) {
            put(LLCC_STATUS, 2);
            if (expire_during_llcc) now = expire_during_llcc;
        }
        if (value == 3) put(LLCC_STATUS, 1);
    }
}

uint64_t timeout_init_us(uint32_t usec)
{ assert(usec > 0); polls = 0; return 1; }
bool timeout_elapsed(uint64_t timeout)
{ assert(timeout == 1); return ++polls >= 3; }

static unsigned int write_index(uintptr_t addr)
{
    for (unsigned int i = 0; i < nw; i++)
        if (writes[i].addr == addr) return i;
    return nw;
}

static void check_states(void)
{
    const uint8_t ids[] = {0x13,0x23,0x33,0x43,0x93,0xa3,0xb3,0xc3};
    uint8_t states[3];
    for (unsigned int i = 0; i < 8; i++) {
        assert(ncc_system_lpm_state(ids[i]) == QTI_NORD_LOCAL_STATE_SS3_BASE + i);
        assert(ncc_system_lpm_state(ids[i]) <= PLAT_MAX_RET_STATE);
        assert(ncc_system_lpm_state(ids[i]) <= QTI_NORD_LOCAL_STATE_CL5);
        for (unsigned int j = 0; j < 8; j++) {
            states[0] = ncc_system_lpm_state(ids[i]);
            states[1] = ncc_system_lpm_state(ids[j]);
            states[2] = QTI_LOCAL_STATE_DEEPOFF;
            /* Only common permissions may survive mixed subsystem votes. */
            assert(ncc_system_lpm_coordinate(states, 3) ==
                   QTI_NORD_LOCAL_STATE_SS3_BASE + (i & j));
        }
    }
    states[0] = ncc_system_lpm_state(0xc3);
    states[1] = QTI_NORD_LOCAL_STATE_SS1;
    assert(ncc_system_lpm_coordinate(states, 2) == QTI_NORD_LOCAL_STATE_SS1);
    states[1] = QTI_LOCAL_STATE_RUN;
    assert(ncc_system_lpm_coordinate(states, 2) == QTI_LOCAL_STATE_RUN);
    states[0] = QTI_LOCAL_STATE_OFF; states[1] = QTI_LOCAL_STATE_DEEPOFF;
    assert(ncc_system_lpm_coordinate(states, 2) == QTI_LOCAL_STATE_OFF);
    assert(ncc_system_lpm_state(1) == QTI_NORD_LOCAL_STATE_SS1);
    assert(ncc_system_lpm_state(0x53) == QTI_LOCAL_STATE_RUN);
    assert(ncc_system_lpm_state(0x03) == QTI_LOCAL_STATE_RUN);
    assert(ncc_system_lpm_state(0x82) == QTI_LOCAL_STATE_RUN);
}

int main(void)
{
    const uint32_t masks[] = {0x14, 0x11, 0x04, 0x01, 0x02};
    struct pdc_seq *seq;
    uint64_t deadline = UINT64_C(0x123456789abcdef);
    check_states();
    assert(pdc_seq_get(PDC_SEQ_APPS) == NULL);
    assert(!ncc_system_lpm_init());
    assert(mmio_read_32(0x188a0088U) == 0);
    nw = 0;
    assert(pdc_seq_set_lpm(NULL, 1) == PDC_SEQ_INVALID_HANDLE);
    assert(pdc_seq_set_wakeup_time(NULL, deadline) == PDC_SEQ_INVALID_HANDLE);
    assert(pdc_seq_clear_wakeup_time(NULL) == PDC_SEQ_INVALID_HANDLE);
    assert(!ncc_system_lpm_enter(QTI_NORD_LOCAL_STATE_SS3_BASE, deadline));
    assert(nw == 0);
    pdc_seq_sys_init(); /* Incorrect profiling-unit count: must not publish handle. */
    assert(pdc_seq_get(PDC_SEQ_APPS) == NULL);
    put(0x0b201004U, 5U << 12);
    nw = 0;
    pdc_seq_sys_init();
    seq = pdc_seq_get(PDC_SEQ_APPS);
    assert(seq != NULL);
    assert(write_index(RSC + 0x48U) == nw); /* No aggregate mode mask at init. */
    nw = 0;
    pdc_seq_sys_init();
    assert(nw == 0); /* Repeated init must not disturb runtime state. */
    for (unsigned int mode = 1; mode <= 5; mode++) {
        assert(pdc_seq_set_lpm(seq, mode) == PDC_SEQ_SUCCESS);
        assert(mmio_read_32(RSC + 0x48U) == (VALID | masks[mode - 1]));
    }
    nw = 0;
    assert(pdc_seq_set_lpm(seq, 6) == PDC_SEQ_INVALID_PARAM);
    assert(pdc_seq_set_lpm((struct pdc_seq *)(uintptr_t)1, 1) == PDC_SEQ_INVALID_HANDLE);
    assert(nw == 0);
    for (unsigned int owner = 0; owner < 4; owner++) {
        uintptr_t bank = RSC + owner * 0x10000U;
        put(RSC + 0x1cU, owner);
        nw = 0;
        assert(pdc_seq_set_wakeup_time(seq, deadline) == PDC_SEQ_SUCCESS);
        assert(nw == 2);
        assert(writes[0].addr == bank + 0x40U && writes[0].value == 0x89abcdefU);
        assert(writes[1].addr == bank + 0x38U && writes[1].value == 0x81234567U);
        assert(pdc_seq_clear_wakeup_time(seq) == PDC_SEQ_SUCCESS);
        assert(mmio_read_32(bank + 0x38U) == 0x01234567U);
    }
    put(RSC + 0x1cU, 2);
    put(0x17750800U, 0xa5); put(0x188a0088U, 0x80);
    assert(ncc_system_lpm_init());
    assert(mmio_read_32(0x17750800U) == 0xa1);
    assert(mmio_read_32(0x188a0088U) == 0x81);
    for (unsigned int i = 0; i < 8; i++) {
        put(SS, 0x80); put(LLCC_STATUS, 1);
        nw = 0;
        assert(ncc_system_lpm_enter(QTI_NORD_LOCAL_STATE_SS3_BASE + i, deadline));
        assert(mmio_read_32(SS) == 0x87);
        assert(mmio_read_32(RSC + 0x48U) == (VALID | masks[i % 4]));
        assert(write_index(RSC + 0x48U) < write_index(RSC + 0x20040U));
        assert(write_index(RSC + 0x20040U) < write_index(RSC + 0x20038U));
        assert(write_index(RSC + 0x20038U) < write_index(SS));
        if (i >= 4) {
            unsigned int c = write_index(LLCC_CTRL);
            assert(writes[c].value == 5 && writes[c + 1].value == 4);
            assert(c < write_index(SS));
            assert(mmio_read_32(LLCC_STATUS) == 2);
        } else {
            assert(write_index(LLCC_CTRL) == nw);
        }
        /* Re-entry must not overwrite the saved LLCC state. */
        assert(!ncc_system_lpm_enter(QTI_NORD_LOCAL_STATE_SS3_BASE, deadline));
        nw = 0;
        ncc_system_lpm_exit();
        assert(writes[0].addr == SS && writes[0].value == 0x80);
        assert(mmio_read_32(LLCC_STATUS) == 1);
        assert(!(mmio_read_32(RSC + 0x20038U) & VALID));
        nw = 0; ncc_system_lpm_exit(); assert(nw == 0);
    }
    put(LLCC_STATUS, 2); nw = 0;
    assert(ncc_system_lpm_enter(ncc_system_lpm_state(0xc3), UINT64_MAX));
    assert(!(mmio_read_32(RSC + 0x20038U) & VALID));
    assert(write_index(RSC + 0x20040U) == nw); /* No timer to migrate. */
    ncc_system_lpm_exit();
    assert(write_index(LLCC_CTRL) == nw); /* Originally inactive stays inactive. */
    put(LLCC_STATUS, 1); stall_deactivate = true; nw = 0;
    assert(!ncc_system_lpm_enter(ncc_system_lpm_state(0xc3), deadline));
    assert(mmio_read_32(SS) == 0x80);
    assert(mmio_read_32(LLCC_STATUS) == 1);
    assert(!(mmio_read_32(RSC + 0x20038U) & VALID));
    for (unsigned int i = 0; i < nw; i++)
        assert(writes[i].addr != SS || (writes[i].value & 7) == 0);
    stall_deactivate = false;
    /* Expired/equal deadlines must not program a timer or enable SS1/SS3. */
    now = 1000;
    for (uint64_t expired = 999; expired <= 1000; expired++) {
        nw = 0;
        assert(!ncc_system_lpm_enter(ncc_system_lpm_state(0xc3), expired));
        assert(!ncc_system_lpm_enter(QTI_NORD_LOCAL_STATE_SS1, expired));
        assert(nw == 0);
    }
    /* LLCC preparation can consume the remaining time: undo all setup. */
    expire_during_llcc = 1100; nw = 0;
    assert(!ncc_system_lpm_enter(ncc_system_lpm_state(0xc3), 1100));
    assert(mmio_read_32(LLCC_STATUS) == 1);
    assert(!(mmio_read_32(RSC + 0x20038U) & VALID));
    for (unsigned int i = 0; i < nw; i++)
        assert(writes[i].addr != SS || (writes[i].value & 7) == 0);
    expire_during_llcc = 0;
    assert(ncc_system_lpm_enter(ncc_system_lpm_state(0xc3), 1200));
    ncc_system_lpm_exit();
    nw = 0;
    assert(ncc_system_lpm_enter(QTI_NORD_LOCAL_STATE_SS1, deadline));
    assert(mmio_read_32(SS) == 0x81);
    ncc_system_lpm_exit();
    assert(nw == 2); /* SS1 touches neither LLCC nor PDC. */
    puts("PASS: SS3 decode/coordination, PDC modes/timer owners, GIC init, LLCC rollback and wake cleanup");
    return 0;
}
"""


def main():
    with tempfile.TemporaryDirectory(prefix="nord-ss3-test-") as directory:
        temporary = Path(directory)
        for name, contents in MOCKS.items():
            path = temporary / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(contents)
        source = temporary / "test.c"
        source.write_text(TEST)
        binary = temporary / "test"
        subprocess.run([
            os.environ.get("HOSTCC", "cc"), "-std=c99", "-Wall", "-Wextra",
            "-Werror", "-Wno-missing-field-initializers", "-g",
            f"-I{temporary}", f"-I{ROOT / 'include'}",
            f"-I{ROOT / 'plat/qti/cpu/ncc/include'}",
            f"-I{ROOT / 'plat/qti/wildcat/nord/inc'}",
            f"-I{ROOT / 'drivers/qti/pdc/nord'}",
            str(source), str(ROOT / "drivers/qti/pdc/pdc_seq.c"),
            str(ROOT / "drivers/qti/pdc/nord/pdc_seq_cfg.c"),
            str(ROOT / "plat/qti/cpu/ncc/src/ncc_system_pm.c"),
            "-o", str(binary),
        ], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
