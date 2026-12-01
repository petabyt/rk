#include <string.h>
#include "main.h"
#include "asm.h"
#include "fuboot.h"

// Memory shared between EL2/EL3
uint8_t *ttbl_buffer;
uint8_t *fw_buffer;
uint8_t *dtb_buffer;

int c_entry(void) {
	plat_setup_init();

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

	char ttbl_buffer[0x2000];
	plat_setup_mmu(ttbl_buffer);

	uint8_t buffer[1000];
	fw_buffer = buffer;

	plat_setup_hardware();

	jump_to_payload();

	return 0;
}

uint64_t smc_handler(uint64_t p1, uint64_t p2, uint64_t p3, uint64_t p4) {
	return process_firmware_call(p1, p2, p3, p4);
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


typedef void entry(uintptr_t call_fn);

void jump_to_payload(void) {
	struct FuPayloadHeader *header = (struct FuPayloadHeader *)_end_of_image;

	if (header->magic != 0x8008135) {
		puts("Bad payload magic");
		bsod();
	}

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
		// Also should icache clean
		dcache_clean(reloc_addr, img_of + reloc_size);
		header = (struct FuPayloadHeader *)header->relocation_addr;
	}

	debug("Calling ", (uintptr_t)header->boot_code);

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

	halt();
}
