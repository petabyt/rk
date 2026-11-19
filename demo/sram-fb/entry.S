.section .text.entry, "ax"
.global _start
_start:
	mov x0, #0xc0000000
	mov sp, x0
	bl demo_main
1:	wfe
	b 1b
