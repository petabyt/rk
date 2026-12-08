.global _start
_start:
	b shim
	.global plat_ddr_training
	plat_ddr_training: .incbin "../../img/rk3588_ddr_lp4_2112MHz_lp5_2400MHz_v1.24.bin", 4
	.balign 4
	shim:

	.extern c_entry
	b c_entry
