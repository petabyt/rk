#ifndef GADGET_H
#define GADGET_H

#include <stddef.h>
#include <stdint.h>

enum {
	ROCKUSB_SEND_DDR = 0x471,
	ROCKUSB_SEND_IMAGE = 0x472,
};

enum {
	OPCODE_TEST_UNIT_READY		= 0x00,
	OPCODE_READ_FLASH_ID		= 0x01,
	OPCODE_SET_DEVICE_ID		= 0x02,

	OPCODE_GET_VERSION			= 0x0c,

	OPCODE_READ_SDRAM			= 0x17,
	OPCODE_WRITE_SDRAM			= 0x18,
	OPCODE_EXEC_SDRAM			= 0x19,
	OPCODE_READ_FLASH_INFO		= 0x1a,
	OPCODE_READ_CHIP_INFO		= 0x1b,

	OPCODE_SET_RESET_FLAG		= 0x1e,
	OPCODE_READ_SPI_FLASH		= 0x21,
	OPCODE_WRITE_SPI_FLASH		= 0x22,

	OPCODE_ERASE_LBA			= 0x25,
	OPCODE_WRITE_VENDOR_STORAGE	= 0x26,
	OPCODE_READ_VENDOR_STORAGE	= 0x27,
	OPCODE_READ_COM_LOG			= 0x28,

	OPCODE_DUMP_UART            = 0x99,
	OPCODE_READ_CAPABILITY		= 0xaa,
	OPCODE_SWITCH_USB3			= 0xbb,
	OPCODE_RESET_DEVICE			= 0xff,
};

struct __attribute__((packed)) RockRequest {
	uint8_t signature[4];
	uint32_t tag;
	uint32_t length;
	uint8_t flag;
	uint8_t lun;
	uint8_t cmdlen;
	uint8_t opcode;
	uint8_t subcode;
	uint32_t address;
	uint8_t reserved6;
	uint16_t size;
	uint8_t reserved9;
	uint8_t reserved10;
	uint8_t reserved11;
	uint8_t reserved12[4];
};
_Static_assert(sizeof(struct RockRequest) == 31, "rock request size");
_Static_assert(offsetof(struct RockRequest, length) == 8, "rock length offset");
_Static_assert(offsetof(struct RockRequest, address) == 17, "rock address offset");
_Static_assert(offsetof(struct RockRequest, size) == 22, "rock size offset");

struct __attribute__((packed)) RockResponse {
	uint32_t signature;
	uint32_t tag;
	uint32_t residue;
	uint8_t status;
};
_Static_assert(sizeof(struct RockResponse) == 13, "rock response size");
_Static_assert(offsetof(struct RockResponse, status) == 12, "rock response status offset");

struct __attribute__((packed)) GadgetDeviceDescriptor {
	uint8_t length, type;
	uint16_t usb_version;
	uint8_t device_class, subclass, protocol, max_packet_size;
	uint16_t vendor, product, device_version;
	uint8_t manufacturer, product_string, serial, configurations;
};
_Static_assert(sizeof(struct GadgetDeviceDescriptor) == 18, "device descriptor size");

struct __attribute__((packed)) GadgetConfigDescriptor {
	uint8_t length, type;
	uint16_t total_length;
	uint8_t interfaces, value, string, attributes, max_power;
	struct __attribute__((packed)) {
		uint8_t length, type, number, alternate, endpoints;
		uint8_t interface_class, subclass, protocol, string;
	} interface;
	struct __attribute__((packed)) {
		uint8_t length, type, address, attributes;
		uint16_t max_packet_size;
		uint8_t interval;
	} out, in;
};
_Static_assert(sizeof(struct GadgetConfigDescriptor) == 32, "configuration descriptor size");

// Physical address zero is valid; use this sentinel to disable a stage.
#define GADGET_NO_LOAD_ADDR UINTPTR_MAX

int gadget_start(uintptr_t dwc3_base, uintptr_t ddr_load_addr, uintptr_t main_load_addr);
void gadget_run(void);
int gadget_service(void);

#endif
