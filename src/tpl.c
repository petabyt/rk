// SRAM-located stage
#include "main.h"

int plat_main(void) {
	plat_setup_init();

	plat_ddr_training();

	char ttbl_buffer[0x2000] __attribute__((aligned(4096)));
	plat_setup_mmu(ttbl_buffer);

	uint8_t buffer[0x400];
	fw_buffer = buffer;

	plat_setup_hardware();

	start_second_stage();

	return 0;
}
