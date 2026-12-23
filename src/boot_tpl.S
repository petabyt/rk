.global _start
_start:
	.extern c_entry
	bl c_entry
	ret // return to bootrom, if applicable
