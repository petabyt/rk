#include <stddef.h>
#include <stdint.h>
#include "fuboot.h"

#define PAGE_SIZE 0x1000
#define IPA_LIMIT (UINT64_C(1) << 39)
#define TABLE_ADDR UINT64_C(0x0000fffffffff000)

#define HCR_VM (UINT64_C(1) << 0)
#define HCR_DC (UINT64_C(1) << 12)
#define HCR_TGE (UINT64_C(1) << 27)
#define HCR_RW (UINT64_C(1) << 31)
#define HCR_E2H (UINT64_C(1) << 34)

#define ESR_IL (UINT64_C(1) << 25)
#define ESR_ISV (UINT64_C(1) << 24)
#define ESR_SSE (UINT64_C(1) << 21)
#define ESR_AR (UINT64_C(1) << 14)
#define ESR_FNV (UINT64_C(1) << 10)
#define ESR_EA (UINT64_C(1) << 9)
#define ESR_CM (UINT64_C(1) << 8)
#define ESR_S1PTW (UINT64_C(1) << 7)
#define ESR_WNR (UINT64_C(1) << 6)

#define UART_THR 0x00
#define UART_LSR 0x14
#define UART_LSR_TX_IDLE 0x60

static uintptr_t uart_base;
static size_t uart_size;

extern char uart_rerouter_vectors[];
extern void uart_rerouter_print_char(unsigned int ch);

// The vector preserves the guest GPRs; the C handler must not use SIMD/FP.
__attribute__((used, noinline, target("general-regs-only")))
static int uart_rerouter_abort(uint64_t regs[31]) {
	uint64_t esr, hpfar, far, elr;
	asm volatile("mrs %0, esr_el2" : "=r"(esr));
	if ((esr >> 26 & 0x3f) != 0x24 || (esr & 0x3f) != 7 ||
	    (esr & (ESR_IL | ESR_ISV)) != (ESR_IL | ESR_ISV) ||
	    (esr & (ESR_SSE | ESR_AR | ESR_FNV | ESR_EA | ESR_CM | ESR_S1PTW)))
		return -1;

	// For a stage-2 translation fault, HPFAR supplies the IPA page and
	// FAR supplies the byte offset, even with the EL1 MMU enabled.
	asm volatile("mrs %0, hpfar_el2" : "=r"(hpfar));
	asm volatile("mrs %0, far_el2" : "=r"(far));
	uint64_t ipa = ((hpfar << 8) & TABLE_ADDR) | (far & (PAGE_SIZE - 1));
	unsigned int width = 1U << (esr >> 22 & 3);
	unsigned int rt = esr >> 16 & 31;
	if ((width != 1 && width != 4) || (ipa & (width - 1)) ||
	    ipa < uart_base || width > uart_size || ipa - uart_base > uart_size - width)
		return -1;

	uintptr_t offset = ipa - uart_base;
	if ((esr & ESR_WNR) && offset == UART_THR) {
		uart_rerouter_print_char(rt == 31 ? 0 : (unsigned char)regs[rt]);
	} else if (!(esr & ESR_WNR) && offset == UART_LSR) {
		if (rt != 31)
			regs[rt] = UART_LSR_TX_IDLE;
	} else {
		return -1;
	}

	asm volatile("mrs %0, elr_el2" : "=r"(elr));
	asm volatile("msr elr_el2, %0" :: "r"(elr + 4));
	return 0;
}

#define STR_IMPL(x) #x
#define STR(x) STR_IMPL(x)
#define GPR_PAIR(op, a, b) #op " x" #a ", x" #b ", [sp, #(8 * " #a ")]\n"
#define GPR_PAIRS(op) \
	GPR_PAIR(op, 0, 1) GPR_PAIR(op, 2, 3) GPR_PAIR(op, 4, 5) \
	GPR_PAIR(op, 6, 7) GPR_PAIR(op, 8, 9) GPR_PAIR(op, 10, 11) \
	GPR_PAIR(op, 12, 13) GPR_PAIR(op, 14, 15) GPR_PAIR(op, 16, 17) \
	GPR_PAIR(op, 18, 19) GPR_PAIR(op, 20, 21) GPR_PAIR(op, 22, 23) \
	GPR_PAIR(op, 24, 25) GPR_PAIR(op, 26, 27) GPR_PAIR(op, 28, 29)

asm(
	".pushsection .text.uart_rerouter_vectors, \"ax\"\n"
	".balign 2048\n"
	"uart_rerouter_vectors:\n"
	".rept 8\n"
	"b .Luart_unhandled\n"
	".balign 128\n"
	".endr\n"
	"b .Luart_abort\n" // Synchronous exception from lower AArch64 EL.
	".balign 128\n"
	".rept 7\n"
	"b .Luart_unhandled\n"
	".balign 128\n"
	".endr\n"
	".Luart_abort:\n"
	"sub sp, sp, #256\n"
	GPR_PAIRS(stp)
	"str x30, [sp, #240]\n"
	"mov x0, sp\n"
	"bl uart_rerouter_abort\n"
	"cbnz w0, .Luart_unhandled\n"
	GPR_PAIRS(ldp)
	"ldr x30, [sp, #240]\n"
	"add sp, sp, #256\n"
	"eret\n"
	".Luart_unhandled:\n"
	"msr daifset, #15\n"
	"1: wfe\n"
	"b 1b\n"
	"uart_rerouter_print_char:\n"
	"mov w1, w0\n"
	"mov w0, #" STR(FU_PRINT_CHAR) "\n"
	"mov x2, xzr\n"
	"mov x3, xzr\n"
	"smc #0\n"
	"ret\n"
	".popsection\n"
);

// One-shot, single-CPU polling console. Call at non-VHE EL2 with a valid
// SP_EL2 and IRQ/FIQ/SError routed away from EL2 or masked during setup.
// The caller supplies inactive stage-2 tables in VTCR_EL2/VTTBR_EL2:
// 4 KiB granule, 39-bit IPA, L1 root, <=48-bit PA, accessible at their
// physical addresses from EL2. Map the UART as a non-contiguous L3 page;
// the entire page must be dedicated to the UART. Keep the EL2 code, stack,
// state and tables reserved from EL1. This installs and owns VBAR_EL2.
// Only THR and LSR are emulated, with DLAB fixed clear (no driver init).
int uart_rerouter_setup(uintptr_t address, size_t size) {
	uint64_t el, hcr, vtcr, vttbr;
	asm volatile("mrs %0, CurrentEL" : "=r"(el));
	if (el != 8 || (address & 3) || address >= IPA_LIMIT ||
	    size < UART_LSR + 4 || size > PAGE_SIZE - (address & (PAGE_SIZE - 1)))
		return -1;

	asm volatile("mrs %0, hcr_el2" : "=r"(hcr));
	asm volatile("mrs %0, vtcr_el2" : "=r"(vtcr));
	asm volatile("mrs %0, vttbr_el2" : "=r"(vttbr));
	if ((hcr & (HCR_VM | HCR_DC | HCR_TGE | HCR_E2H)) ||
	    (vtcr & 0xff) != (1U << 6 | 25) || (vtcr >> 14 & 3) ||
	    (vtcr >> 16 & 7) > 5 || (vtcr >> 32 & 3) || (vttbr & 0xfff))
		return -1;

	uint64_t *table = (uint64_t *)(uintptr_t)(vttbr & TABLE_ADDR);
	if (!table)
		return -1;
	for (unsigned int shift = 30; shift > 12; shift -= 9) {
		uint64_t desc = table[address >> shift & 0x1ff];
		if ((desc & 3) != 3 || !(desc & TABLE_ADDR))
			return -1;
		table = (uint64_t *)(uintptr_t)(desc & TABLE_ADDR);
	}
	uint64_t *pte = &table[address >> 12 & 0x1ff];
	if ((*pte & 3) != 3 || (*pte & (UINT64_C(1) << 52)))
		return -1;

	uart_base = address;
	uart_size = size;
	*pte = 0;
	asm volatile("dc cvac, %0\n\t"
	             "dsb sy\n\t"
	             "tlbi vmalls12e1\n\t"
	             "dsb sy\n\t"
	             "msr vbar_el2, %1\n\t"
	             "msr hcr_el2, %2\n\t"
	             "isb"
	             :: "r"(pte), "r"(uart_rerouter_vectors), "r"(hcr | HCR_VM | HCR_RW)
	             : "memory");
	return 0;
}
