ENTRY(_start)

SECTIONS {
	.text 0xff001000 : {
		KEEP(*(.text.boot))
		*(.text .text.*)
	}
	.rodata : { *(.rodata .rodata.*) }
	.got : { *(.got .got.*) }
	.data : { *(.data .data.*) }
	.bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) }
	.ddr_image ALIGN(0x1000) : { KEEP(*(.ddr_image)) }
	plat_ddr_training = ADDR(.ddr_image) + 4;

	_end_of_image = .;

	/* The v1.16 hook is fixed. Keep the workspace after the hook and retain
	 * its original offset within a page for the vendor's low address bits. */
	.ddr_hook 0xff017000 (NOLOAD) : { KEEP(*(.ddr_hook)) }
	.ddr_work ALIGN(0x1000) + 0x6d8 (NOLOAD) : { KEEP(*(.ddr_work)) }
	.ddr_stack 0xff0ff000 (NOLOAD) : { KEEP(*(.ddr_stack)) }
	.ddr_pmusram 0xff100000 (NOLOAD) : { KEEP(*(.ddr_pmusram)) }

	ASSERT(_start == 0xff001000, "TPL entry must be the first instruction")
	ASSERT(SIZEOF(.ddr_image) == 0x126d8, "unexpected v1.16 DDR image size")
	ASSERT(SIZEOF(.ddr_work) == 0x3928, "unexpected v1.16 DDR workspace size")
	ASSERT(SIZEOF(.ddr_hook) == 0x1000, "unexpected v1.16 DDR hook size")
	ASSERT(SIZEOF(.ddr_stack) == 0x1000, "unexpected v1.16 DDR stack size")
	ASSERT(SIZEOF(.ddr_pmusram) == 0x1000, "unexpected v1.16 PMU SRAM size")
	ASSERT(_end_of_image <= ADDR(.ddr_hook), "TPL overlaps the fixed DDR hook")
	ASSERT(ADDR(.ddr_work) + SIZEOF(.ddr_work) <= 0xff080000, "DDR workspace exceeds the boot SRAM window")
}
