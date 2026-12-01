#include <string.h>
#include <stdint.h>
#include <rk3399.h>
#include "../main.h"
#include "../fuboot.h"
#include "../asm.h"

extern const char dtb_data[];
extern unsigned int dtb_data_len;

static void blink_loop(void) {
	gpio_set_pin(0, RK_PIN_B3, 0);
	gpio_set_dir(0, RK_PIN_A2, 1);
	while (1) {
		gpio_set_dir(0, RK_PIN_A2, 1);
		gpio_set_pin(0, RK_PIN_A2, 1);
		nop_sleep();
		gpio_set_pin(0, RK_PIN_A2, 0);
		nop_sleep();
	}
}

uint64_t plat_process_firmware_call(uint64_t p1, uint64_t p2, uint64_t p3, uint64_t p4) {
	uint8_t *buf = fw_buffer;
	struct FuScreenList *screens = (void *)(buf); buf += 0x40;
	struct FuDeviceInfo *info = (void *)(buf); buf += 0x40;
	struct FuMemoryMap *map = (void *)(buf);
	switch (p1) {
	case FU_GET_SCREEN_LIST:
		screens->length = 1;
		screens->screens[0].framebuffer_addr = plat_framebuffer_base;
		screens->screens[0].width = 1920;
		screens->screens[0].height = 1080;
		screens->screens[0].stride = 1920 * 4;
		screens->screens[0].id = 0;
		return (uintptr_t)screens;
	case FU_GET_MEM_CHUNK:
		plat_get_mem_map(map);
		return (uintptr_t)&map->items[2];
	case FU_GET_MEM_MAP:
		plat_get_mem_map(map);
		return (uintptr_t)map;
	case FU_GET_DEVICE_INFO:
		strcpy(info->vendor, "PINE64");
		strcpy(info->product, "Pinebook Pro");
		return (uintptr_t)info;
	case FU_GET_DTB:
		return (uintptr_t)dtb_data;
	}

	return FU_ERROR;
}

void plat_setup_init(void) {
	set_cnt_freq(24000000); // 24mhz

	enable_uart();
	uart_init(1500000);

	puts("RK3399 bootloader - Copyright FUTO 2023");

	// USB5v
	gpio_set_dir(1, RK_PIN_B5, 1);
	gpio_set_pin(1, RK_PIN_B5, 1);

	// OTG/USB3 5v
	gpio_set_dir(4, RK_PIN_D2, 1);
	gpio_set_pin(4, RK_PIN_D2, 1);

	// LCDVCC
	gpio_set_dir(1, RK_PIN_C6, 1);
	gpio_set_pin(1, RK_PIN_C6, 1);

	// LCD_EN
	gpio_set_dir(1, RK_PIN_A0, 1);
	gpio_set_pin(1, RK_PIN_A0, 1);

	// LCD_BL_PWM
	gpio_set_dir(4, RK_PIN_C2, 1);
	gpio_set_pin(4, RK_PIN_C2, 1);

	// SDMMC0_PWR_H
	gpio_set_dir(0, RK_PIN_A1, 1);
	gpio_set_pin(0, RK_PIN_A1, 1);
	// gpio4b5_sel = sdmmc_cmd
	// gpio4b4_sel = sdmmc_clkout
	// gpio4b3_sel = sdmmc_data3
	// gpio4b2_sel = sdmmc_data2
	// gpio4b1_sel = sdmmc_data1
	// gpio4b0_sel = sdmmc_data0
	grf_gpio_iomux_set(IOMUX_4B, 11, 0, 0b10101010101);

	// cw2015 battery
	pmugrf_gpio_iomux_set(5, 7, 6, 1); // gpio1b3_sel = i2c4sensor_sda
	pmugrf_gpio_iomux_set(5, 9, 8, 1); // gpio1b4_sel = i2c4sensor_scl
}

void plat_setup_hardware(void) {
	reset_timer0();
	setup_cru();
	rk3399_cpu_clock_start();

	sys_soc_setup();

	// edp_ref_clk_sel = 1 (select clock)
	rk_clr_set_bits((uint32_t *)(GRF_BASE + GRF_SOC_CON25), 11, 11, 1);

	// Set edp_lcdc_sel = vop little
	rk_clr_set_bits((uint32_t *)(GRF_BASE + GRF_SOC_CON20), 5, 5, 1);

	edp_init(EDP_BASE);
	rk3399_init_vop(VOP_LIT_BASE, plat_framebuffer_base);
	edp_enable(EDP_BASE, 10, 2);

	memcpy(dtb_buffer, dtb_data, dtb_data_len);	
}
