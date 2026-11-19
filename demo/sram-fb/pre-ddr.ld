ENTRY(_start)
SECTIONS {
	. = 0xff001000;
	.text : { KEEP(*(.text.entry)) *(.text*) }
	.rodata : { *(.rodata*) }
	.data : { *(.data*) }
	.bss : { *(.bss*) *(COMMON) }
	__image_end = .;
	ASSERT(__image_end < 0xff0cff00, "first stage overlaps framebuffer guard")
	ASSERT(SIZEOF(.bss) == 0, "pre-DDR demo cannot rely on initialized BSS")
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
