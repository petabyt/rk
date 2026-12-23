#ifndef RK3538_IO_H
#define RK3538_IO_H

#define CRU 0xfd000000
#define VO_CRU (CRU + 0x60000)
#define PMU_CRU (CRU + 0x70000)
#define SPMU_CRU 0xfd310000

#define VO_GRF 0xfd170000
#define PMU_GRF 0xfd180000
#define IOC_GRF 0xfd1b0000

#define GPIO0 0xfc300000

#define UART0 0xfdc50000

#define USB_OTG 0xfc000000

#define HDMI_TX 0xfdb00000
#define HDMI_PHY 0xfdb80000
#define VOP 0xfdbe0000

#define SRAM 0xfafd0000
#define PMU_SRAM 0xfaff0000

#ifndef __ASM__
#include <stdint.h>
#include <stddef.h>

struct __attribute__((packed)) Rk3538BootData {
	uint8_t unknown_00[0x09];
	uint8_t boot_dev_id;
	uint8_t unknown_0a[0x0e];
	uint64_t security_info;
	uint64_t usb_context;
	uint64_t image_info;
};

_Static_assert(offsetof(struct Rk3538BootData, boot_dev_id) == 0x09, "Rk3538BootData boot_dev_id");
_Static_assert(offsetof(struct Rk3538BootData, security_info) == 0x18, "Rk3538BootData security_info");
_Static_assert(offsetof(struct Rk3538BootData, usb_context) == 0x20, "Rk3538BootData usb_context");
_Static_assert(offsetof(struct Rk3538BootData, image_info) == 0x28, "Rk3538BootData image_info");
_Static_assert(sizeof(struct Rk3538BootData) == 0x30, "Rk3538BootData size");

struct __attribute__((packed)) PmuSgrf {
	uint32_t soc_con[7];
	uint32_t reserved001c[73];
	uint32_t men_con0;
	uint32_t reserved0144[3];
	uint32_t soc_special0;
	uint32_t reserved0154[7];
	uint32_t soc_status0;
	uint32_t reserved0174[47];
	uint32_t reset_function_status;
	uint32_t reset_function_clr;
	uint32_t reserved0238[82];
	uint32_t sig_detect_con;
	uint32_t reserved0384[3];
	uint32_t sig_detect_status;
	uint32_t reserved0394[3];
	uint32_t sig_detect_status_clear;
	uint32_t reserved03a4[23];
	uint32_t hdmi_hpd_int_con;
	uint32_t hdmi_hpd_con;
	uint32_t hdmi_hpd_st;
	uint32_t reserved040c[765];
	uint32_t os_reg[24];
	uint32_t reserved1060[103];
	uint32_t os_tag_reg;
};

_Static_assert(offsetof(struct PmuSgrf, soc_con) == 0x0000, "PmuSgrf soc_con");
_Static_assert(offsetof(struct PmuSgrf, men_con0) == 0x0140, "PmuSgrf men_con0");
_Static_assert(offsetof(struct PmuSgrf, soc_special0) == 0x0150, "PmuSgrf soc_special0");
_Static_assert(offsetof(struct PmuSgrf, soc_status0) == 0x0170, "PmuSgrf soc_status0");
_Static_assert(offsetof(struct PmuSgrf, reset_function_status) == 0x0230, "PmuSgrf reset_function_status");
_Static_assert(offsetof(struct PmuSgrf, sig_detect_con) == 0x0380, "PmuSgrf sig_detect_con");
_Static_assert(offsetof(struct PmuSgrf, hdmi_hpd_int_con) == 0x0400, "PmuSgrf hdmi_hpd_int_con");
_Static_assert(offsetof(struct PmuSgrf, os_reg) == 0x1000, "PmuSgrf os_reg");
_Static_assert(offsetof(struct PmuSgrf, os_tag_reg) == 0x11fc, "PmuSgrf os_tag_reg");

struct __attribute__((packed)) Pll {
	uint32_t con0;
	uint32_t con1;
	uint32_t con2;
	uint32_t con3;
	uint32_t con4;
	uint32_t reserved0[3];
};

struct __attribute__((packed)) PmuCru {
	struct Pll cpll;
	uint32_t reserved0020[8];
	struct Pll gpll;
	uint32_t reserved0080[136];
	uint32_t mode_con00;
	uint32_t reserved0284[31];
	uint32_t pmuclksel_con[5];
	uint32_t reserved0314[315];
	uint32_t pmugate_con[3];
	uint32_t reserved080c[125];
	uint32_t pmusoftrst_con[2];
};

struct __attribute__((packed)) SecurePmuCru {
	uint32_t reserved0000[160];
	uint32_t mode_con00;
};

_Static_assert(sizeof(struct Pll) == 0x20, "Pll size");
_Static_assert(offsetof(struct PmuCru, cpll) == 0x0000, "PmuCru cpll");
_Static_assert(offsetof(struct PmuCru, gpll) == 0x0040, "PmuCru gpll");
_Static_assert(offsetof(struct PmuCru, mode_con00) == 0x0280, "PmuCru mode_con00");
_Static_assert(offsetof(struct PmuCru, pmuclksel_con) == 0x0300, "PmuCru pmuclksel_con");
_Static_assert(offsetof(struct PmuCru, pmugate_con) == 0x0800, "PmuCru pmugate_con");
_Static_assert(offsetof(struct PmuCru, pmusoftrst_con) == 0x0a00, "PmuCru pmusoftrst_con");
_Static_assert(offsetof(struct SecurePmuCru, mode_con00) == 0x0280, "SecurePmuCru mode_con00");

#endif

#endif
