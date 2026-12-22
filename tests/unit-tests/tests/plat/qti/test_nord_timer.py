#!/usr/bin/env python3
# Copyright (c) 2026 Qualcomm Technologies, Inc. and/or its subsidiaries.
# SPDX-License-Identifier: BSD-3-Clause

"""Host register-model tests of the production Nord timer and QTimer drivers.

Run: python3 tests/unit-tests/tests/plat/qti/test_nord_timer.py
Models register loss, time advancing during programming and pending SPIs.
Does not validate physical counter synchronization or silicon wake delivery.
"""

import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[5]
REGISTERS = [
    "cntp_ctl_el0", "cntp_cval_el0", "cntv_ctl_el0", "cntv_cval_el0",
    "cnthp_ctl_el2", "cnthp_cval_el2", "cnthv_ctl_el2", "cnthv_cval_el2",
    "cnthctl_el2", "cntkctl_el1", "cntvoff_el2", "cntpoff_el2",
    "hcr_el2", "scr_el3", "cntpct_el0", "cntps_ctl_el1", "cntps_cval_el1",
]
MOCKS = {
    "arch_helpers.h": """
#ifndef TEST_ARCH_HELPERS_H
#define TEST_ARCH_HELPERS_H
#include <stdint.h>
typedef uint64_t u_register_t;
#define CNTP_CTL_ENABLE_BIT 1U
#define CNTP_CTL_IMASK_BIT 2U
#define SCR_ECVEN_BIT (1ULL << 28)
#define HCR_E2H_BIT (1ULL << 34)
#define HCR_TGE_BIT (1ULL << 27)
#define BIT_64(n) (1ULL << (n))
#define CNTPCT_LO 0U
#define CNTP_CVAL_LO 0x20U
#define CNTP_CTL 0x2cU
#define DEFINE_SYSREG_RW_FUNCS(name)
void dsbsy(void);
void isb(void);
""" + "\n".join(
        f"uint64_t read_{reg}(void); void write_{reg}(uint64_t value);"
        for reg in REGISTERS
    ) + "\n#endif\n",
    "arch_features.h": "#include <stdbool.h>\nbool is_feat_ecv_v2_present(void);\n",
    "platform_def.h": "#define PLATFORM_CORE_COUNT 18\n",
    "platform.h": """
#include <platform_def.h>
unsigned int plat_my_core_pos(void);
void plat_ic_enable_interrupt(unsigned int id);
void plat_ic_disable_interrupt(unsigned int id);
void plat_ic_clear_interrupt_pending(unsigned int id);
""",
    "qti_plat.h": "",
    "qti_interrupt_svc.h": """
int qti_register_intr_type_el3(unsigned int id, void *(*isr)(void *), void *ctx);
void qti_unregister_intr_type_el3(unsigned int id);
""",
    "lib/utils_def.h": "#include <arch_helpers.h>\n",
    "lib/spinlock.h": """
#include <assert.h>
typedef unsigned int spinlock_t;
static inline void spin_lock(spinlock_t *l) { assert(*l == 0); *l = 1; }
static inline void spin_unlock(spinlock_t *l) { assert(*l == 1); *l = 0; }
""",
    "lib/mmio.h": """
#include <stdint.h>
uint64_t mmio_read_64(uintptr_t addr);
void mmio_write_64(uintptr_t addr, uint64_t value);
void mmio_write_32(uintptr_t addr, uint32_t value);
""",
    "drivers/arm/gicv3.h": """
#include <stdint.h>
#define GICV3_IRM_PE 0U
void gic_set_spi_routing(unsigned int id, unsigned int mode, uint64_t mpidr);
""",
}

TEST = r"""
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <arch_helpers.h>
#include <ncc_timer.h>
#include <drivers/qti/qtimer/qtimer_ncc.h>

static uint64_t regs[REG_COUNT];
static bool ecv;
static unsigned int nr_writes;
static struct { unsigned int reg; uint64_t value; } writes[512];

static uint64_t read_reg(unsigned int reg)
{
    if (reg == R_cntpoff_el2) assert(ecv);
    return regs[reg];
}
static void write_reg(unsigned int reg, uint64_t value)
{
    if (reg == R_cntpoff_el2) assert(ecv);
    assert(nr_writes < 512);
    writes[nr_writes].reg = reg;
    writes[nr_writes++].value = value;
    regs[reg] = value;
}
/* GENERATED_ACCESSORS */

void dsbsy(void) {}
void isb(void) {}
bool is_feat_ecv_v2_present(void) { return ecv; }

static void reset_regs(void)
{
    memset(regs, 0, sizeof(regs));
    regs[R_cntpct_el0] = 1000;
    nr_writes = 0;
    ecv = false;
}

static void check_deadlines(void)
{
    reset_regs();
    assert(ncc_timer_save(0) == NCC_TIMER_UNSET);
    regs[R_cntp_ctl_el0] = 3; regs[R_cntp_cval_el0] = 1;
    regs[R_cntv_ctl_el0] = 1; regs[R_cntv_cval_el0] = 1500;
    assert(ncc_timer_save(0) == 1500); /* Ignore a masked expired timer. */
    regs[R_cntp_ctl_el0] = 1;
    assert(ncc_timer_save(0) == 0); /* Pending wake beats a future timer. */
    regs[R_cntp_cval_el0] = 1000;
    assert(ncc_timer_save(0) == 0); /* Equality is already expired. */
    regs[R_cntp_ctl_el0] = 0;
    regs[R_cntv_cval_el0] = 500;
    regs[R_cntvoff_el2] = 800;
    assert(ncc_timer_save(0) == 1300); /* Raw virtual CVAL looks expired. */
    regs[R_cnthp_ctl_el2] = 1; regs[R_cnthp_cval_el2] = 1250;
    assert(ncc_timer_save(0) == 1250);
    regs[R_cnthv_ctl_el2] = 1; regs[R_cnthv_cval_el2] = 1100;
    assert(ncc_timer_save(0) == 1100); /* CNTHV has no CNTVOFF adjustment. */
    regs[R_cnthv_cval_el2] = 100;
    assert(ncc_timer_save(0) == 0);

    reset_regs();
    regs[R_cntp_ctl_el0] = 1; regs[R_cntp_cval_el0] = 500;
    regs[R_cntpoff_el2] = 800; regs[R_cnthctl_el2] = 1U << 12;
    regs[R_scr_el3] = SCR_ECVEN_BIT;
    assert(ncc_timer_save(0) == 0); /* No access to absent CNTPOFF. */
    ecv = true;
    assert(ncc_timer_save(0) == 1300);
    regs[R_hcr_el2] = HCR_E2H_BIT;
    assert(ncc_timer_save(0) == 1300);
    regs[R_hcr_el2] |= HCR_TGE_BIT;
    assert(ncc_timer_save(0) == 0); /* VHE host does not use CNTPOFF. */
    regs[R_hcr_el2] = HCR_TGE_BIT;
    assert(ncc_timer_save(0) == 1300);
    regs[R_scr_el3] = 0;
    assert(ncc_timer_save(0) == 0);
    regs[R_scr_el3] = SCR_ECVEN_BIT; regs[R_cnthctl_el2] = 0;
    assert(ncc_timer_save(0) == 0);

    reset_regs();
    regs[R_cntv_ctl_el0] = 1;
    regs[R_cntv_cval_el0] = UINT64_MAX - 99;
    regs[R_cntvoff_el2] = 1400;
    assert(ncc_timer_save(0) == 1300); /* Modulo offset addition. */
    regs[R_cntv_cval_el0] = 100;
    assert(ncc_timer_save(0) == 0); /* Wrapped virtual count is already > CVAL. */
    regs[R_cntv_ctl_el0] = 0;
    regs[R_cntp_ctl_el0] = 1;
    regs[R_cntp_cval_el0] = UINT64_C(0x8000000000000500);
    assert(ncc_timer_save(0) == UINT64_C(0x8000000000000500)); /* Unsigned CVAL. */
    regs[R_cntp_cval_el0] = UINT64_MAX;
    assert(ncc_timer_save(0) == 0); /* Never treat a live timer as unset. */
}

static void check_restore(void)
{
    uint64_t saved[REG_COUNT];
    const unsigned int ctls[] = {R_cntp_ctl_el0, R_cntv_ctl_el0,
                                R_cnthp_ctl_el2, R_cnthv_ctl_el2};
    reset_regs(); ecv = true;
    for (unsigned int i = 0; i <= R_cntpoff_el2; i++) regs[i] = 0x100 + i;
    for (unsigned int i = 0; i < 4; i++) regs[ctls[i]] = i | 4;
    memcpy(saved, regs, sizeof(saved));
    (void)ncc_timer_save(0);
    regs[R_cntp_cval_el0] = 4321;
    (void)ncc_timer_save(1); /* Independent core snapshot. */
    memset(regs, 0, sizeof(regs)); /* Simulate timer register loss. */
    ncc_timer_restore(0);
    for (unsigned int i = 0; i < 4; i++) saved[ctls[i]] &= 3;
    for (unsigned int i = 0; i <= R_cntpoff_el2; i++) assert(regs[i] == saved[i]);
    assert(nr_writes == 16);
    for (unsigned int i = 0; i < 4; i++) {
        assert(writes[i].reg == ctls[i] && writes[i].value == 0);
        assert(writes[12 + i].reg == ctls[i] && writes[12 + i].value == i);
    }
    /* Offset/control restoration precedes all CVALs and timer enables. */
    assert(writes[4].reg == R_cnthctl_el2);
    assert(writes[7].reg == R_cntpoff_el2);
    assert(writes[8].reg == R_cntp_cval_el0);
    ncc_timer_restore(0); assert(nr_writes == 16);
    ncc_timer_restore(1); assert(regs[R_cntp_cval_el0] == 4321);
    reset_regs();
    (void)ncc_timer_save(0); ncc_timer_restore(0);
    assert(nr_writes == 15); /* No CNTPOFF access without ECV_POFF. */
}

static uint64_t now, expire_on_enable;
static unsigned int frame_writes;
static struct {
    uint64_t cval, route;
    uint32_t ctl;
    bool irq_enabled, pending;
} frames[3];

static unsigned int frame_index(uintptr_t addr)
{
    assert(addr >= 0x17817000U && addr < 0x1781c000U);
    return (addr - 0x17817000U) / 0x2000U;
}
uint64_t mmio_read_64(uintptr_t addr)
{
    (void)frame_index(addr);
    assert((addr & 0xfff) == 0);
    return now;
}
void mmio_write_64(uintptr_t addr, uint64_t value)
{
    unsigned int f = frame_index(addr);
    assert((addr & 0xfff) == 0x20 && frames[f].ctl == 0);
    frames[f].cval = value; frame_writes++;
}
void mmio_write_32(uintptr_t addr, uint32_t value)
{
    if (addr < 0x17810100U) return; /* NCC access/offset configuration. */
    unsigned int f = frame_index(addr);
    assert((addr & 0xfff) == 0x2c);
    frames[f].ctl = value; frame_writes++;
    if (value == 1 && expire_on_enable) {
        now = expire_on_enable; frames[f].pending = true;
    }
}
unsigned int plat_my_core_pos(void) { return 0; }
void plat_ic_enable_interrupt(unsigned int id)
{
    assert(id >= 73 && id <= 75);
    assert(frames[id - 73].ctl == 1);
    assert(!frames[id - 73].pending); /* No stale pending SPI at enable. */
    frames[id - 73].irq_enabled = true;
}
void plat_ic_disable_interrupt(unsigned int id)
{ assert(id >= 73 && id <= 75); frames[id - 73].irq_enabled = false; }
void plat_ic_clear_interrupt_pending(unsigned int id)
{
    assert(id >= 73 && id <= 75);
    assert(frames[id - 73].ctl == 0);
    assert(!frames[id - 73].irq_enabled);
    frames[id - 73].pending = false;
}
void gic_set_spi_routing(unsigned int id, unsigned int mode, uint64_t mpidr)
{
    assert(id >= 73 && id <= 75 && mode == 0);
    assert(!frames[id - 73].irq_enabled);
    frames[id - 73].route = mpidr;
}
int qti_register_intr_type_el3(unsigned int id, void *(*isr)(void *), void *ctx)
{ (void)id; (void)isr; (void)ctx; return 0; }
void qti_unregister_intr_type_el3(unsigned int id) { (void)id; }
int qti_qtimer_platform_init(void) { return 0; }

static void check_migration(void)
{
    assert(qti_qtimer_ncc_cl_sleep_timer_start_at(QTI_TID_QTMR_FR3, 1200, 0) == -EPERM);
    assert(qti_qtimer_ncc_init() == 0);
    assert(qti_qtimer_ncc_cl_sleep_timer_init() == 0);
    now = 1000;
    for (unsigned int f = 0; f < 3; f++) {
        qti_qtimer_id_t tid = QTI_TID_QTMR_FR3 + f;
        frames[f].ctl = 1; frames[f].pending = true; /* Previous cycle. */
        assert(qti_qtimer_ncc_cl_sleep_timer_start_at(tid, 1234, 0x20500) == 0);
        assert(frames[f].cval == 1234 && frames[f].ctl == 1);
        assert(frames[f].route == 0x20500 && frames[f].irq_enabled);
        assert(qti_qtimer_ncc_cl_sleep_timer_start_at(tid, 2000, 0) == -EALREADY);
        assert(frames[f].cval == 1234);
        frames[f].pending = true;
        assert(qti_qtimer_ncc_cl_sleep_timer_cancel(tid) == 0);
        assert(!frames[f].pending && !frames[f].irq_enabled && frames[f].ctl == 0);
        for (unsigned int deadline = 999; deadline <= 1000; deadline++) {
            assert(qti_qtimer_ncc_cl_sleep_timer_start_at(tid, deadline, 0) == -ETIMEDOUT);
            assert(frames[f].cval == 1234 && frames[f].ctl == 0);
            assert(!frames[f].irq_enabled);
        }
    }
    expire_on_enable = 1100;
    assert(qti_qtimer_ncc_cl_sleep_timer_start_at(QTI_TID_QTMR_FR3, 1100, 0) == -ETIMEDOUT);
    assert(frames[0].ctl == 0 && !frames[0].pending && !frames[0].irq_enabled);
    expire_on_enable = 0;
    assert(qti_qtimer_ncc_cl_sleep_timer_start_at(QTI_TID_QTMR_FR3, 1300, 0) == 0);
    assert(qti_qtimer_ncc_cl_sleep_timer_cancel(QTI_TID_QTMR_FR3) == 0);
    /* Keep existing relative API's units and conversion intact. */
    assert(qti_qtimer_ncc_cl_sleep_timer_start(QTI_TID_QTMR_FR3, 10, 0) == 0);
    assert(frames[0].cval == 1292);
    assert(qti_qtimer_ncc_cl_sleep_timer_cancel(QTI_TID_QTMR_FR3) == 0);
    unsigned int before = frame_writes;
    assert(qti_qtimer_one_shot_start_at(QTI_TID_MAX, 1500) == -EINVAL);
    assert(qti_qtimer_ncc_cl_sleep_timer_start_at(QTI_TID_CP15, 1500, 0) == -EINVAL);
    assert(frame_writes == before);
}

int main(void)
{
    check_deadlines(); check_restore(); check_migration();
    puts("PASS: Nord timer masks/offsets/expiry, context restoration, absolute QTimer migration and stale SPI cleanup");
    return 0;
}
"""


def main():
    register_enum = "enum { " + ", ".join(f"R_{r}" for r in REGISTERS) + ", REG_COUNT };\n"
    accessors = "\n".join(
        f"uint64_t read_{r}(void) {{ return read_reg(R_{r}); }}\n"
        f"void write_{r}(uint64_t v) {{ write_reg(R_{r}, v); }}"
        for r in REGISTERS
    )
    with tempfile.TemporaryDirectory(prefix="nord-timer-test-") as directory:
        temporary = Path(directory)
        for name, contents in MOCKS.items():
            path = temporary / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(contents)
        source = temporary / "test.c"
        source.write_text(register_enum + TEST.replace("/* GENERATED_ACCESSORS */", accessors))
        binary = temporary / "test"
        subprocess.run([
            os.environ.get("HOSTCC", "cc"), "-std=c99", "-Wall", "-Wextra", "-Werror",
            "-g", "-DQTI_USE_NCC_QTIMER=1", f"-I{temporary}",
            f"-I{ROOT / 'include'}", f"-I{ROOT / 'plat/qti/cpu/ncc/include'}",
            f"-I{ROOT / 'include/drivers/qti/qtimer/nord'}", str(source),
            str(ROOT / "plat/qti/cpu/ncc/src/ncc_timer.c"),
            str(ROOT / "drivers/qti/qtimer/qtimer.c"),
            str(ROOT / "drivers/qti/qtimer/qtimer_ncc.c"), "-o", str(binary),
        ], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
