.global _start
_start:
	.int 0x33334b52 // rk33
	b shim // second u32 is blank, so jump elsewhere
	.global plat_ddr_training
	plat_ddr_training: .incbin "../../img/rk3399_ddr_933MHz_v1.30.bin", 8
	.balign 4

	.extern c_entry
	b c_entry
