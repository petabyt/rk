#include <main.h>
#include "rk3538.h"

#define BOOT_BROM_DOWNLOAD 0xef08a53c

#define GLOBAL_RESET (CRU + 0xc08)

static void rk3538_global_reset(void) {
	((volatile struct PmuCru *)PMU_CRU)->mode_con00 = 0x000c0000;
	((volatile struct SecurePmuCru *)SPMU_CRU)->mode_con00 = 0x00030000;

	__asm__ volatile("dsb sy" ::: "memory");
	*(volatile uint32_t *)GLOBAL_RESET = 0xfdb9;
	__asm__ volatile("dsb sy" ::: "memory");

	halt();
}

void plat_reset_maskrom(void) {
	volatile struct PmuSgrf *grf = (volatile struct PmuSgrf *)PMU_GRF;

	grf->os_reg[0] = BOOT_BROM_DOWNLOAD;
	__asm__ volatile("dsb sy" ::: "memory");

	rk3538_global_reset();
}

void plat_reset(void) {
	rk3538_global_reset();
}

void plat_shutdown(void) {
	plat_reset();
}
