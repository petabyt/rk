.section .text.entry, "ax"
.global _start
_start:
	b shim
vendor_entry:
	.incbin "../../img/rk3588_ddr_lp4_2112MHz_lp5_2400MHz_v1.16.bin", 4
.balign 16
shim:
	/* Match the existing wrapper's incoming register/stack discipline. */
	stp x0, x1, [sp, #-16]!
	stp x2, x3, [sp, #-16]!
	stp x4, x5, [sp, #-16]!
	stp x6, x7, [sp, #-16]!
	stp x8, x9, [sp, #-16]!
	stp x10, x11, [sp, #-16]!
	stp x12, x13, [sp, #-16]!
	stp x14, x15, [sp, #-16]!
	stp x16, x17, [sp, #-16]!
	stp x18, x30, [sp, #-16]!
	bl demo_main
	ldp x18, x30, [sp], #16
	ldp x16, x17, [sp], #16
	ldp x14, x15, [sp], #16
	ldp x12, x13, [sp], #16
	ldp x10, x11, [sp], #16
	ldp x8, x9, [sp], #16
	ldp x6, x7, [sp], #16
	ldp x4, x5, [sp], #16
	ldp x2, x3, [sp], #16
	ldp x0, x1, [sp], #16
	/* Normally unreachable: demo requests reset rather than DDR training. */
	b vendor_entry
