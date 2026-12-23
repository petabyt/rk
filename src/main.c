#include <string.h>
#include "main.h"
#include "asm.h"
#include "fuboot.h"

// Memory shared between EL2/EL3
uint8_t *ttbl_buffer;
uint8_t *fw_buffer;
uint8_t *dtb_buffer;

uintptr_t saved_boot_x0;
uintptr_t saved_boot_x1;

_Bool ddr_training_is_finished = 0;

__attribute__((weak)) enum RockStorageType plat_get_boot_source(void) {
	return STORAGE_TYPE_UNKNOWN;
}

__attribute__((weak)) int plat_start_gadget(void) {
	return -1;
}

__attribute__((weak))
void int_handler(void) {
	puts("handle interrupt");
}

__attribute__((weak))
uint64_t smc_handler(uint64_t p1, uint64_t p2, uint64_t p3, uint64_t p4) {
	puts("handle smc");
	return 0;
}

uint64_t exception_handler(uint64_t p1, uint64_t sp) {
	uint64_t esr_el3, elr_el3;
	asm volatile("mrs %0, esr_el3" : "=r" (esr_el3));
	asm volatile("mrs %0, elr_el3" : "=r" (elr_el3));

	uint64_t *registers = ((uint64_t *)((uintptr_t)sp));

	if (esr_el3 == 0x5E000000) {
		return smc_handler(registers[1], registers[2], registers[3], registers[4]);
	}

	puts("! Exception !");
	debug("we are in EL", get_el() >> 2);
	debug("esr_el3: ", esr_el3);
	debug("elr_el3: ", elr_el3);
	debug("x0: ", registers[1]);
	debug("x1: ", registers[2]);
	debug("lr: ", registers[31]);
	debug("instr: ", ((uint32_t *)elr_el3)[0]);
	puts("Please reset the board");
	halt();
	return 0;
}

static void bsod(void) {
	// No font is included in this minimal binary, so just fill the screen with blue
	uint32_t *fb = (void *)plat_framebuffer_base;
	if (fb != NULL) {
		for (int i = 0; i < (1080 * 1920); i++) {
			fb[i] = 0x0000FF;
		}
	}
	halt();
}

uint64_t process_firmware_call(uint64_t p1, uint64_t p2, uint64_t p3, uint64_t p4) {
	switch (p1) {
	case PSCI_VERSION:
		return 0 | (1 << 16); // PSCIv1.0
	case PSCI_SYSTEM_OFF:
		plat_shutdown();
		return 0;
	case PSCI_SYSTEM_RESET:
		plat_reset();
		return 0;
	case FU_RESET_TO_MASKROM:
		plat_reset_maskrom();
		return 0;
	case PSCI_FEATURES:
		return -1; // NOT_SUPPORTED
	case FU_PRINT_CHAR:
		putchar((char)p2);
		return 0;
	case FU_PRINT_STR: {
		char *s = (char *)(uintptr_t)p2;
		while (*s != '\0') {
			putchar(*s);
			s++;
		}
		} return 0;
	case FU_GET_CHAR:
	case FU_POLL_CHAR:
		return 0;
	}

	uint64_t rc = plat_process_firmware_call(p1, p2, p3, p4);
	if (rc == FU_ERROR) {
		debug("Unknown command: ", p1);
	}

	// Flush cache between calls
	dcache_flush(plat_stack_top - plat_stack_size, plat_stack_top);

	return rc;
}

static _Bool try_fuboot(void *payload_addr) {
	struct FuPayloadHeader *header = (struct FuPayloadHeader *)payload_addr;
	if (header->magic == 0x8008135) {
		uintptr_t reloc_addr = header->relocation_addr;
		uintptr_t img_of = 0x50;
		uint32_t reloc_size = 0;
		if (header->flags & FUBOOT_FLAG_RELOCATE_IMAGE) {
			if ((uintptr_t)header != (uintptr_t)header->relocation_addr) {
				img_of = (uintptr_t)header;
				reloc_size = header->img_size;
			}
		} else if (header->flags & FUBOOT_FLAG_RELOCATE_PAYLOAD) {
			if ((uintptr_t)header->payload != (uintptr_t)header->relocation_addr) {
				img_of = (uintptr_t)header->payload;
				reloc_size = header->img_size - sizeof(struct FuPayloadHeader);
			}
		}
		if (header->flags & FUBOOT_FLAG_CUSTOM_PAYLOAD_OFFSET) {
			img_of = (uintptr_t)header + header->payload_offset;
			reloc_size = header->img_size - header->payload_offset;
		}
		if (header->flags & 0b11) {
			memcpy((void *)reloc_addr, (void *)img_of, reloc_size);
			dcache_clean(reloc_addr, reloc_addr + reloc_size);
			__asm__ volatile("ic iallu\n\tdsb sy\n\tisb" ::: "memory");
			header = (struct FuPayloadHeader *)header->relocation_addr;
		}

		debug("Calling ", (uintptr_t)header->boot_code);

		typedef void entry(uintptr_t call_fn);
		entry *fn = (entry *)header->boot_code;
		// Memory below 0xa00000 on RK3588 is accessible from EL3 only
		if ((uintptr_t)header->boot_code >= 0xa00000) {
			puts("Dropping down into EL2");
			start_in_el2((uintptr_t)header->boot_code, STACK2_TOP);
		} else {
			puts("Jumping to payload in EL3");
			fn((uintptr_t)process_firmware_call);
		}

		puts("Returned from payload");
		return 1;
	}
	return 0;
}

int start_second_stage(void) {

	// 1. try fuboot end of image
	// 2. if rockchip init image is not encoded into rockchip header (?)
	//   1. load boot sector, try fuboot offset 0x0 of boot medium
	//   2. Look for 0xFA primary partition
 	//   3. accept fuboot binary over otg
 	// 3. else
 	//   1. load and execute init image over spi/emmc/sd with standard header
 	//   2. start otg gadget for getting init image


	if (try_fuboot(_end_of_image)) {
		return 0;
	} else if (plat_get_boot_source() == STORAGE_TYPE_USB) {
		// Start USB Gadget
		// - Accept 0x472 init image
		//   - start in el3
		// - use write sdram commands
		// - in the future add a command to start fuboot payload in el2
		if (plat_start_gadget()) {
			puts("USB gadget startup failed");
			halt();
		}
	} else {
		// If rk.init_boot_size == 0 or rkns.n_images == 1
		//   1. Load boot sector from drive
		//   2. Check for FuBoot header at 0x0
		//   3. Check for FuBoot partition (type 0xFA)
		// Else, Load standard rockchip image
		// TODO: emmc and spi drivers
	}
	return 0;
}

int c_entry(uintptr_t x0, uintptr_t x1) {
	saved_boot_x0 = x0;
	saved_boot_x1 = x1;

	set_vbar_el3((uintptr_t)exception_table);

	clear_daifclr();

	// Allow ICH_* register access
	enable_icc_sre_el3(1);

	// enable timer
	set_cntv_clt(1);

	// Allow floating point registers
	set_cptr_el3(0);

	set_scr_el3((1 << 11) // ST
		| (1 << 10) // We will be in arm64
		| (1 << 8) // Enable hypervisor call
		| (1 << 0) // EL0 and EL1 in non secure state
	);

	set_sctlr_el3(0x30C50838);

	return 0;
}
