#include <stdint.h>
#include <stddef.h>
#include "main.h"

#define DWC3_DEPCMD_ACTIVE (1u << 10)
#define DWC3_PHY_LOW_POWER ((1u << 6) | (1u << 8))
#define DWC3_RUN_STOP (1u << 31)
#define DWC3_HALTED (1u << 22)
#define DWC3_TRB_HWO 1
#define DWC3_TRB_MAX_SIZE 0xffffff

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
	uint8_t pad2[0x2f4];
	uint32_t dctl;
	uint8_t pad3[4];
	uint32_t dsts;
	uint8_t pad4[0x10];
	uint32_t dalepena;
	uint8_t pad5[0xdc];
	struct Dwc3Endpoint ep[32];
};

_Static_assert(offsetof(struct Dwc3Registers, gusb2phycfg) == 0xc200, "gusb2phycfg");
_Static_assert(offsetof(struct Dwc3Registers, gevntadrlo) == 0xc400, "gevntadrlo");
_Static_assert(offsetof(struct Dwc3Registers, gevntcount) == 0xc40c, "gevntcount");
_Static_assert(offsetof(struct Dwc3Registers, dctl) == 0xc704, "dctl");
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
		     uint32_t bytes, uint32_t cursor) {
	if (!events || !bytes || (bytes & 3) || (cursor & 3) ||
	    cursor >= bytes)
		return -1;
	dwc->events = events;
	dwc->event_bytes = bytes;
	dwc->event_pos = cursor;
	return 0;
}

int dwc3_set_events(struct Dwc3 *dwc, volatile uint32_t *events,
		    uint64_t dma, uint32_t bytes) {
	if ((dma & 3) || bytes > 0xfffc || !(dwc->regs->dsts & DWC3_HALTED))
		return -1;
	if (dwc3_bind_events(dwc, events, bytes, 0))
		return -1;
	dwc->regs->gevntadrlo = (uint32_t)dma;
	dwc->regs->gevntadrhi = (uint32_t)(dma >> 32);
	dwc->regs->gevntsiz = bytes;
	return 0;
}

int dwc3_next_event(struct Dwc3 *dwc, uint32_t *event) {
	uint32_t count;
	volatile uint32_t *slot;

	if (!event || !dwc->events || !dwc->event_bytes)
		return -1;
	count = dwc->regs->gevntcount & 0xfffc;
	if (count > dwc->event_bytes)
		return -1;
	if (!count)
		return 0;
	slot = &dwc->events[dwc->event_pos / 4];
	dcache_invalidate((uintptr_t)slot, (uintptr_t)slot + sizeof(*slot));
	__asm__ volatile("dsb sy" ::: "memory");
	*event = *slot;
	dwc->regs->gevntcount = 4;
	dwc->event_pos += 4;
	if (dwc->event_pos == dwc->event_bytes)
		dwc->event_pos = 0;
	return 1;
}

int dwc3_ep_command(struct Dwc3 *dwc, unsigned ep, uint32_t command,
		    uint32_t param0, uint32_t param1, unsigned polls) {
	volatile struct Dwc3Endpoint *endpoint;
	uint32_t phy = 0, status = DWC3_DEPCMD_ACTIVE;

	if (ep >= 32 || !polls)
		return -1;
	endpoint = &dwc->regs->ep[ep];
	if ((dwc->regs->dsts & 7) < 4) {
		phy = dwc->regs->gusb2phycfg & DWC3_PHY_LOW_POWER;
		if (phy)
			dwc->regs->gusb2phycfg &= ~DWC3_PHY_LOW_POWER;
	}
	endpoint->param2 = 0;
	endpoint->param1 = param1;
	endpoint->param0 = param0;
	endpoint->command = command | DWC3_DEPCMD_ACTIVE;
	while (polls--) {
		status = endpoint->command;
		if (!(status & DWC3_DEPCMD_ACTIVE))
			break;
	}
	if (phy)
		dwc->regs->gusb2phycfg |= phy;
	return (status & 0xf400) ? -1 : 0;
}

int dwc3_start_transfer(struct Dwc3 *dwc, unsigned ep,
			volatile struct Dwc3Trb *trb, uint64_t trb_dma,
			const volatile void *buffer, uint64_t buffer_dma,
			uint32_t length, unsigned type, unsigned polls) {
	if (!trb || (trb_dma & 15) || length > DWC3_TRB_MAX_SIZE ||
	    type > 63 || (length && !buffer))
		return -1;

	trb->buffer_low = (uint32_t)buffer_dma;
	trb->buffer_high = (uint32_t)(buffer_dma >> 32);
	trb->size = length;
	trb->control = (type << 4) | (1 << 11) | (1 << 10) | (1 << 1) | (1 << 0);

	if (length)
		dcache_clean((uintptr_t)buffer, (uintptr_t)buffer + length);
	dcache_clean((uintptr_t)trb, (uintptr_t)trb + sizeof(*trb));
	__asm__ volatile("dsb sy" ::: "memory");

	return dwc3_ep_command(dwc, ep, 6, (uint32_t)(trb_dma >> 32),
			       (uint32_t)trb_dma, polls);
}

int dwc3_transfer_result(volatile struct Dwc3Trb *trb,
			 uint32_t event, uint32_t *residual) {
	uint32_t size, control;

	if (!trb || !residual)
		return -1;
	dcache_invalidate((uintptr_t)trb, (uintptr_t)trb + sizeof(*trb));
	__asm__ volatile("dsb sy" ::: "memory");
	size = trb->size;
	control = trb->control;
	*residual = size & DWC3_TRB_MAX_SIZE;
	return (event & (1u << 12)) || (control & DWC3_TRB_HWO) ||
	       (size & 0x0f000000) ? -1 : 0;
}

void dwc3_request_stop(struct Dwc3 *dwc) {
	dwc->regs->dctl &= ~DWC3_RUN_STOP;
	__asm__ volatile("dsb sy" ::: "memory");
}

int dwc3_is_halted(struct Dwc3 *dwc) {
	return !!(dwc->regs->dsts & DWC3_HALTED);
}
