/*
 * Copyright (c) 2026 Qualcomm Technologies, Inc. and/or its subsidiaries.
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <arch_features.h>
#include <arch_helpers.h>
#include <assert.h>
#include <stdbool.h>
#include <platform_def.h>

#include <ncc_timer.h>

#define NCC_TIMER_CTL_MASK (CNTP_CTL_ENABLE_BIT | CNTP_CTL_IMASK_BIT)
#define NCC_CNTHCTL_ECV BIT_64(12)

DEFINE_SYSREG_RW_FUNCS(cnthv_ctl_el2)
DEFINE_SYSREG_RW_FUNCS(cnthv_cval_el2)

struct ncc_timer {
	uint64_t cval;
	u_register_t ctl;
};

static struct ncc_timer_context {
	struct ncc_timer cntp, cntv, cnthp, cnthv;
	u_register_t cnthctl, cntkctl;
	uint64_t cntvoff, cntpoff;
	bool has_cntpoff;
	bool valid;
} ncc_timers[PLATFORM_CORE_COUNT];

static uint64_t ncc_timer_deadline(const struct ncc_timer *timer,
				 uint64_t offset, uint64_t now)
{
	uint64_t deadline;

	/* A masked stale CVAL must not replace an actual wake source. */
	if (timer->ctl != CNTP_CTL_ENABLE_BIT) {
		return NCC_TIMER_UNSET;
	}

	/*
	 * Compare in the timer's own counter domain before adding its offset.
	 * The counter subtraction wraps to 64 bits; CVAL comparison is unsigned.
	 * An expired timer blocks collapse; do not select a later timer instead.
	 */
	if (timer->cval <= (now - offset)) {
		return 0U;
	}
	deadline = timer->cval + offset;
	/*
	 * Conservatively decline migration across physical-counter wrap or for
	 * the reserved sentinel, which the system wake timer cannot represent.
	 */
	if ((deadline <= now) || (deadline == NCC_TIMER_UNSET)) {
		return 0U;
	}
	return deadline;
}

uint64_t ncc_timer_save(unsigned int core)
{
	struct ncc_timer_context *ctx;
	uint64_t deadline, candidate, now;
	uint64_t physical_offset = 0U;
	u_register_t hcr;

	assert(core < PLATFORM_CORE_COUNT);
	ctx = &ncc_timers[core];
	ctx->cnthctl = read_cnthctl_el2();
	ctx->cntkctl = read_cntkctl_el1();
	ctx->cntvoff = read_cntvoff_el2();
	ctx->has_cntpoff = is_feat_ecv_v2_present();
	ctx->cntpoff = ctx->has_cntpoff ? read_cntpoff_el2() : 0U;

	ctx->cntp.ctl = read_cntp_ctl_el0() & NCC_TIMER_CTL_MASK;
	ctx->cntp.cval = read_cntp_cval_el0();
	ctx->cntv.ctl = read_cntv_ctl_el0() & NCC_TIMER_CTL_MASK;
	ctx->cntv.cval = read_cntv_cval_el0();
	ctx->cnthp.ctl = read_cnthp_ctl_el2() & NCC_TIMER_CTL_MASK;
	ctx->cnthp.cval = read_cnthp_cval_el2();
	ctx->cnthv.ctl = read_cnthv_ctl_el2() & NCC_TIMER_CTL_MASK;
	ctx->cnthv.cval = read_cnthv_cval_el2();
	ctx->valid = true;

	/* Nord has AArch64 NS EL2. ECV's offset excludes the VHE host. */
	hcr = read_hcr_el2();
	if (ctx->has_cntpoff && ((read_scr_el3() & SCR_ECVEN_BIT) != 0U) &&
	    ((ctx->cnthctl & NCC_CNTHCTL_ECV) != 0U) &&
	    ((hcr & (HCR_E2H_BIT | HCR_TGE_BIT)) != (HCR_E2H_BIT | HCR_TGE_BIT))) {
		physical_offset = ctx->cntpoff;
	}

	isb();
	now = read_cntpct_el0();
	deadline = ncc_timer_deadline(&ctx->cntp, physical_offset, now);
	candidate = ncc_timer_deadline(&ctx->cntv, ctx->cntvoff, now);
	if (candidate < deadline) {
		deadline = candidate;
	}
	/* Both EL2 timers compare against the unoffset physical counter. */
	candidate = ncc_timer_deadline(&ctx->cnthp, 0U, now);
	if (candidate < deadline) {
		deadline = candidate;
	}
	candidate = ncc_timer_deadline(&ctx->cnthv, 0U, now);
	return candidate < deadline ? candidate : deadline;
}

void ncc_timer_restore(unsigned int core)
{
	struct ncc_timer_context *ctx;

	assert(core < PLATFORM_CORE_COUNT);
	ctx = &ncc_timers[core];
	if (!ctx->valid) {
		return;
	}

	/* NCCHAM-785: restore offsets/control before enabling restored timers. */
	write_cntp_ctl_el0(0U);
	write_cntv_ctl_el0(0U);
	write_cnthp_ctl_el2(0U);
	write_cnthv_ctl_el2(0U);
	isb();
	write_cnthctl_el2(ctx->cnthctl);
	write_cntkctl_el1(ctx->cntkctl);
	write_cntvoff_el2(ctx->cntvoff);
	if (ctx->has_cntpoff) {
		write_cntpoff_el2(ctx->cntpoff);
	}
	write_cntp_cval_el0(ctx->cntp.cval);
	write_cntv_cval_el0(ctx->cntv.cval);
	write_cnthp_cval_el2(ctx->cnthp.cval);
	write_cnthv_cval_el2(ctx->cnthv.cval);
	isb();
	/* Preserve ENABLE/IMASK, including disabled timers; ISTATUS is read-only. */
	write_cntp_ctl_el0(ctx->cntp.ctl);
	write_cntv_ctl_el0(ctx->cntv.ctl);
	write_cnthp_ctl_el2(ctx->cnthp.ctl);
	write_cnthv_ctl_el2(ctx->cnthv.ctl);
	isb();
	ctx->valid = false;
}
