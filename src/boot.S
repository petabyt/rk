#include "main.h"

.extern plat_stack_top

// Bootrom hands off here, on core 0.
.global _start
_start:
	// Setup stack pointer
	ldr x20, plat_stack_top
	mov sp, x20

	.extern c_entry
	bl c_entry

	ret // return to bootrom
