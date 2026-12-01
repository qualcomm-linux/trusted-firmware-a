/*
 * Copyright (c) 2026, Qualcomm Technologies, Inc. and/or its subsidiaries.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef QTI_XPU_FFA_HANDLER_H
#define QTI_XPU_FFA_HANDLER_H

#include <stddef.h>
#include <stdint.h>

/*
 * XPU service of the QTI TEE LSP.
 *
 * OP-TEE uses FFA_MSG_SEND_DIRECT_REQ2 with XPU_FFA_UUID to request dynamic
 * XPU protection. VM lists are serialized in the shared page; TF-A
 * deserializes them and calls qti_accesscontrol_mem_assign().
 *
 * UUID: 3c4d2e1f-5a6b-7c8d-9e0f-1a2b3c4d5e6f
 *
 *   ASSIGN (1) - lock, update, or release (determined by src/dst content)
 *     x6  = 1
 *     x7  = mem_addr
 *     x8  = mem_size
 *     x5  = payload size in shared page  (LSP framing field)
 *     shared page:
 *       uint32_t src_count
 *       uint32_t dst_count
 *       uint32_t src_vms[src_count]
 *       { uint32_t vm, uint32_t perm, uint64_t ctx, uint32_t ctx_size }
 *                                              dst_vms[dst_count]
 *     out: x6 = 0 on success, non-zero on failure
 *
 *   IO_ASSIGN (2)
 *     x6  = 2
 *     x7  = start address (IO region)
 *     x8  = end address (IO region, exclusive)
 *     x9  = (dst_vm << 32) | src_vm
 *     x10 = dst_vm_perm
 *     out: x6 = 0 on success, non-zero on failure
 *
 *   VMIDMT_MAP (3)
 *     x6  = 3
 *     x7  = VMIDMT master instance (enum hal_vmidmt_instance)
 *     x8  = stream / context index
 *     x9  = VMID value
 *     x10 = secure (0 = non-secure, 1 = secure)
 *     out: x6 = 0 on success, non-zero on failure
 */

/*
 * UUID: 3c4d2e1f-5a6b-7c8d-9e0f-1a2b3c4d5e6f
 * tee_uuid_to_octets() -> [3c 4d 2e 1f 5a 6b 7c 8d | 9e 0f 1a 2b 3c 4d 5e 6f]
 * get_le64() gives the two 64-bit values below.
 */
#define XPU_FFA_UUID_X2		0x8d7c6b5a1f2e4d3cULL
#define XPU_FFA_UUID_X3		0x6f5e4d3c2b1a0f9eULL

#define XPU_FFA_CMD_ASSIGN	0x1
#define XPU_FFA_CMD_IO_ASSIGN	0x2
#define XPU_FFA_CMD_VMIDMT_MAP	0x3

/*
 * QAD vector constants used in the FF-A wire format for IO_ASSIGN.
 * Values match xpu4.h QAD_VECTOR_* defines exactly.
 */
#define XPU_FFA_QAD_AP_SEC	((1UL << 0) | (1UL << 31))
#define XPU_FFA_QAD_AP_NS	((1UL << 0) | (1UL << 30))
#define XPU_FFA_QAD_AOP		(1UL << 4)
#define XPU_FFA_QAD_MODEM	(1UL << 5)
#define XPU_FFA_QAD_SP		(1UL << 6)

/*
 * Handler registered in lsp_services[]. Same prototype as lsp_service_handler_t.
 */
uint64_t xpu_ffa_handler(void *handle, void *buf, size_t buf_size,
			 size_t in_size, size_t *out_size, uint64_t *rsp_regs);

#endif /* QTI_XPU_FFA_HANDLER_H */
