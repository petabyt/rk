#include <main.h>
#include <fuboot.h>
#include "rk3588.h"
#include "../asm.h"
#include "../gadget.h"

const uintptr_t plat_uart_base = UART2;
const uintptr_t plat_framebuffer_base = 0xd0000000;
const uintptr_t plat_stack_top = 0xc0000000;
const uintptr_t plat_stack_size = 0xc0000000;

// TPL snapshots this on ROM entry. SPL has no boot-source handoff yet.
uint32_t rk3588_boot_method = UINT32_MAX;

enum RockStorageType plat_get_boot_source(void) {
	switch (rk3588_boot_method) {
	case 2: return STORAGE_TYPE_EMMC;
	case 5: return STORAGE_TYPE_SD;
	case 10: return STORAGE_TYPE_USB;
	default: return STORAGE_TYPE_UNKNOWN;
	}
}

int plat_start_gadget(void) {
	const uintptr_t otg_base = 0xfc000000;
	const uintptr_t ddr_load_addr = GADGET_NO_LOAD_ADDR;
	const uintptr_t main_load_addr = 0; // BootROM's 0x472 load and entry address.

	// Restart the BootROM's USB0 controller without changing its clocks or PHY.
	// This is the post-DDR receiver; 0x471 is not accepted here.
	if (gadget_start(otg_base, ddr_load_addr, main_load_addr))
		return -1;
	gadget_run();
	return -1;
}

void plat_setup_mmu(void *buffer) {
	buffer = (void *)align_to_4kb((uintptr_t)buffer);

	// 4kb, 36bit
	uint64_t tcr = 0x351c | (1 << 0x10);
	// attr0: ngnrne device memory
	// attr1: ngnre device memory
	// attr2: NonCacheable
	// attr3: WriteBack_NonTransient_ReadWriteAlloc
	// attr4: WriteBack_NonTransient_ReadAlloc
	uint64_t mair = 0xeeff440400;

	uint8_t *tbl = buffer;
	tbl += ttbl_block_1gb(tbl, 0x00000000, 3);
	tbl += ttbl_block_1gb(tbl, 0x40000000, 3);
	tbl += ttbl_block_1gb(tbl, 0x80000000, 3);
	if (ddr_training_is_finished) {
		// TPL remains in SRAM; map it as Normal memory, not MMIO.
		uint8_t *l2 = (uint8_t *)buffer + 0x1000;
		tbl += ttbl_table_entry(tbl, (uintptr_t)l2);
		for (uintptr_t addr = 0xc0000000; addr < 0x100000000; addr += 0x200000)
			l2 += ttbl_block_2mb(l2, addr, addr == 0xff000000 ? 3 : 0);
	} else {
		tbl += ttbl_block_1gb(tbl, 0xc0000000, 0);
	}
	tbl += ttbl_block_1gb(tbl, 0x100000000, 0);
	tbl += ttbl_block_1gb(tbl, 0x140000000, 3);
	tbl += ttbl_block_1gb(tbl, 0x180000000, 3);
	tbl += ttbl_block_1gb(tbl, 0x1c0000000, 3);

	setup_tt_el3(tcr, mair, (uintptr_t)buffer);
	set_mmu_el3_enabled(1);
}

void plat_get_mem_map(void *buffer) {
	struct FuMemoryMap *map = buffer;
	map->length = 4;
	map->items[0].flags = FU_MEM_ATTR_RESERVED;
	map->items[0].start_addr = 0x0;
	map->items[0].end_addr = (uintptr_t)_end_of_image;
	map->items[1].flags = FU_MEM_ATTR_PAYLOAD;
	map->items[1].start_addr = (uintptr_t)_end_of_image;
	map->items[1].end_addr = 0x10000000;
	map->items[2].flags = FU_MEM_ATTR_UNUSED;
	map->items[2].start_addr = 0x10000000;
	map->items[2].end_addr = 0xc0000000 - plat_stack_top;
	map->items[3].flags = FU_MEM_ATTR_MMIO;
	// TODO: section for stack
	map->items[3].start_addr = 0xc0000000;
	map->items[3].end_addr = 0x100000000;
}

void plat_reset(void) {
	((volatile uint32_t *)0xfd588080)[0] = 0xef08a53c; // force boot into otg maskrom
	((volatile uint32_t *)0xfd58a004)[0] = 0xffff0000; // reboot
	((volatile uint32_t *)0xfd7c0c08)[0] = 0xfdb9; // ???

	halt();
}

void plat_shutdown(void) {
	plat_reset();
}

void plat_reset_maskrom(void) {
	plat_reset();
}
