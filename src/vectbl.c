#include <stdint.h>
#include <string.h>
#include "main.h"
#include "asm.h"

static void generate_branch(void *base, void *to, void *buffer) {
	((uint32_t *)buffer)[0] = (((to - base - 8) >> 2) & 0x00ffffff) + 2;
	((uint8_t *)buffer)[3] = 0x17;
}

static void generate_call(void *base, void *to, void *buffer) {
	generate_branch(base, to, buffer);
	((uint8_t *)buffer)[3] = 0x97;
}

static int build_handler(uint8_t *buf, int of, uintptr_t target_func) {
	// our code will never clobber x19-x29 so they don't need to be saved

	// sub     sp, sp, #0xa0
	// stp     x0,  x1,  [sp, #0x00]
	// stp     x2,  x3,  [sp, #0x10]
	// stp     x4,  x5,  [sp, #0x20]
	// stp     x6,  x7,  [sp, #0x30]
	// stp     x8,  x9,  [sp, #0x40]
	// stp     x10, x11, [sp, #0x50]
	// stp     x12, x13, [sp, #0x60]
	// stp     x14, x15, [sp, #0x70]
	// stp     x16, x17, [sp, #0x80]
	// str     x18,      [sp, #0x90]
	// str     x30,      [sp, #0x98]
	uint32_t preamble[] = {
		0xd10283ff,
		0xa90007e0,
		0xa9010fe2,
		0xa90217e4,
		0xa9031fe6,
		0xa90427e8,
		0xa9052fea,
		0xa90637ec,
		0xa9073fee,
		0xa90847f0,
		0xf9004bf2,
		0xf9004ffe,
	};
	// ldr     x30,      [sp, #0x98]
	// ldr     x18,      [sp, #0x90]
	// ldp     x16, x17, [sp, #0x80]
	// ldp     x14, x15, [sp, #0x70]
	// ldp     x12, x13, [sp, #0x60]
	// ldp     x10, x11, [sp, #0x50]
	// ldp     x8,  x9,  [sp, #0x40]
	// ldp     x6,  x7,  [sp, #0x30]
	// ldp     x4,  x5,  [sp, #0x20]
	// ldp     x2,  x3,  [sp, #0x10]
	// ldp     x0,  x1,  [sp, #0x00]
	// add     sp, sp, #0xa0
	uint32_t postamble[] = {
		0xf9404ffe,
		0xf9404bf2,
		0xa94847f0,
		0xa9473fee,
		0xa94637ec,
		0xa9452fea,
		0xa94427e8,
		0xa9431fe6,
		0xa94217e4,
		0xa9410fe2,
		0xa94007e0,
		0x910283ff,
	};

	// TODO: Maybe use adr to determine handler's offset in tbl
	memcpy(buf + of, preamble, sizeof(preamble)); of += sizeof(preamble);
	// TODO: If above max branch, use mov/movk
	generate_call(buf + of, (void *)target_func, buf + of); of += 4;
	memcpy(buf + of, postamble, sizeof(postamble)); of += sizeof(postamble);
	((uint32_t *)(buf + of))[0] = 0xd69f03e0; // eret

	return of;
}

// Pass in buffer size >= 0x800 and aligned to 0x800
int build_vectbl(uint8_t *buf, void (*int_handler)(void)) {
	for (int i = 0; i < 16; i++) {
		switch (i) {
		case 5:
		case 6:
			build_handler(buf, i * 0x80, (uintptr_t)int_handler);
			break;
		// TODO: More handlers etc
		default:
			((uint32_t *)(buf + (i * 0x80)))[0] = 0xd69f03e0; // eret
			break;
		}
	}
	return 0;
}
