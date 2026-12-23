#include <stdint.h>
#include <string.h>
#include "main.h"

// Rockchip register design: in order to write bit x, bit x + 16 must be 1.
// If bit x is 1 but x + 16 is 0, the write will be denied.
// In this func: rk_clr_set_bits(&a, 5, 0, 0x0); == sets bits [5:0] of ptr a
static inline void rk_clr_set_bits(volatile void *d, int bit_end, int bit_start, int v) {
	uint32_t temp = 0;

	// Write the requested bits at their location
	temp |= (v << (bit_start));

	// Write the corrosponding bits in the write_bit field (31:16)
	// So we generate a mask of 1s, and shift it over to the corrosponding bits
	temp |= ((1 << (bit_end - bit_start + 1)) - 1) << (16 + bit_start);

	volatile uint32_t *d2 = (uint32_t *)d;
	d2[0] = temp;
}

static inline void msleep(unsigned int ms) {
	usleep(1000 * ms);
}

// Generate aarch64 branch instruction - fairly similar to aarch32
static inline void generate_arm64_branch(void *base, void *to, void *buffer) {
	((uint32_t *)buffer)[0] = (((to - base - 8) >> 2) & 0x00ffffff) + 2;
	((uint8_t *)buffer)[3] = 0x17;
}

static inline void generate_arm64_call(void *base, void *to, void *buffer) {
	generate_branch(base, to, buffer);
	((uint8_t *)buffer)[3] = 0x97;
}

static inline void cheap_memdump(const uint8_t *addr, int n) {
	char buffer[16];

	for (int i = 0; i < n; i++) {
		itoa(addr[i], buffer, 16);
		for (int x = 0; buffer[x] != '\0'; x++) putchar(buffer[x]);
		putchar(' ');
	}
}
