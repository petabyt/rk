#ifndef DWC3_H
#define DWC3_H

#include <stdint.h>
#include <stddef.h>

#define DWC3_DEPCMD_ACTIVE (1u << 10)
#define DWC3_PHY_LOW_POWER ((1u << 6) | (1u << 8))
#define DWC3_RUN_STOP (1u << 31)
#define DWC3_HALTED (1u << 22)
#define DWC3_TRB_HWO 1
#define DWC3_TRB_MAX_SIZE 0xffffff

enum {
	DWC3_TRB_NORMAL = 1,
	DWC3_TRB_SETUP = 2,
	DWC3_TRB_STATUS2 = 3,
	DWC3_TRB_STATUS3 = 4,
	DWC3_TRB_DATA = 5,
};

#define DWC3_DEPCFG_TYPE(n) ((n) << 1)
#define DWC3_DEPCFG_MAX_PACKET(n) ((n) << 3)
#define DWC3_DEPCFG_FIFO(n) ((n) << 17)
#define DWC3_DEPCFG_XFER_COMPLETE (1u << 8)
#define DWC3_DEPCFG_XFER_NOT_READY (1u << 10)
#define DWC3_DEPCFG_EP_NUMBER(n) ((n) << 25)

#define DWC3_DEVTEN_RESET (1u << 1)
#define DWC3_DEVTEN_CONNECT_DONE (1u << 2)

struct __attribute__((packed)) Dwc3Endpoint {
	uint32_t param2;
	uint32_t param1;
	uint32_t param0;
	uint32_t command;
};

struct __attribute__((packed)) Dwc3Registers {
	uint8_t pad0[0xc200];
	uint32_t gusb2phycfg;
	uint8_t pad1[0x1fc];
	uint32_t gevntadrlo;
	uint32_t gevntadrhi;
	uint32_t gevntsiz;
	uint32_t gevntcount;
	uint8_t pad2[0x2f0];
	uint32_t dcfg;
	uint32_t dctl;
	uint32_t devten;
	uint32_t dsts;
	uint8_t pad4[0x10];
	uint32_t dalepena;
	uint8_t pad5[0xdc];
	struct Dwc3Endpoint ep[32];
};

_Static_assert(offsetof(struct Dwc3Registers, gusb2phycfg) == 0xc200, "gusb2phycfg");
_Static_assert(offsetof(struct Dwc3Registers, gevntadrlo) == 0xc400, "gevntadrlo");
_Static_assert(offsetof(struct Dwc3Registers, gevntcount) == 0xc40c, "gevntcount");
_Static_assert(offsetof(struct Dwc3Registers, dcfg) == 0xc700, "dcfg");
_Static_assert(offsetof(struct Dwc3Registers, dctl) == 0xc704, "dctl");
_Static_assert(offsetof(struct Dwc3Registers, devten) == 0xc708, "devten");
_Static_assert(offsetof(struct Dwc3Registers, dsts) == 0xc70c, "dsts");
_Static_assert(offsetof(struct Dwc3Registers, dalepena) == 0xc720, "dalepena");
_Static_assert(offsetof(struct Dwc3Registers, ep) == 0xc800, "ep");
_Static_assert(sizeof(struct Dwc3Endpoint) == 16, "endpoint register stride");

struct Dwc3Trb {
	uint32_t buffer_low;
	uint32_t buffer_high;
	uint32_t size;
	uint32_t control;
};

struct Dwc3 {
	volatile struct Dwc3Registers *regs;
	volatile uint32_t *events;
	uint32_t event_bytes;
	uint32_t event_pos;
};

int dwc3_bind_events(struct Dwc3 *dwc, volatile uint32_t *events,
		     uint32_t bytes, uint32_t cursor);
int dwc3_set_events(struct Dwc3 *dwc, volatile uint32_t *events,
		    uint64_t dma, uint32_t bytes);
int dwc3_next_event(struct Dwc3 *dwc, uint32_t *event);
int dwc3_begin_ep_config(struct Dwc3 *dwc, unsigned polls);
int dwc3_configure_ep(struct Dwc3 *dwc, unsigned ep, uint32_t param0,
		      uint32_t param1, unsigned polls);
int dwc3_start_transfer(struct Dwc3 *dwc, unsigned ep,
			volatile struct Dwc3Trb *trb, uint64_t trb_dma,
			const volatile void *buffer, uint64_t buffer_dma,
			uint32_t length, unsigned type, unsigned polls);
int dwc3_transfer_result(volatile struct Dwc3Trb *trb,
			 uint32_t event, uint32_t *residual);
int dwc3_stop(struct Dwc3 *dwc, unsigned polls);
void dwc3_set_address(struct Dwc3 *dwc, unsigned address);
void dwc3_enable_endpoints(struct Dwc3 *dwc, uint32_t mask);
void dwc3_enable_device_events(struct Dwc3 *dwc, uint32_t mask);
void dwc3_run(struct Dwc3 *dwc);

#endif
