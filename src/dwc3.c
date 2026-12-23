#include <stdint.h>
#include <stddef.h>
#include "main.h"
#include "dwc3.h"

enum {
	DEPCMD_SETEPCONFIG = 1,
	DEPCMD_SETTRANSFRESOURCE = 2,
	DEPCMD_STARTTRANSFER = 6,
	DEPCMD_DEPSTARTCFG = 9,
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
	for (uint32_t i = 0; i < bytes / 4; i++)
		events[i] = 0;
	dcache_clean((uintptr_t)events, (uintptr_t)events + bytes);
	__asm__ volatile("dsb sy" ::: "memory");
	dwc->regs->gevntcount = dwc->regs->gevntcount & 0xfffc;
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

static int dwc3_ep_command(struct Dwc3 *dwc, unsigned ep, uint32_t command,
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

int dwc3_begin_ep_config(struct Dwc3 *dwc, unsigned polls) {
	return dwc3_ep_command(dwc, 0, DEPCMD_DEPSTARTCFG, 0, 0, polls);
}

int dwc3_configure_ep(struct Dwc3 *dwc, unsigned ep, uint32_t param0,
		      uint32_t param1, unsigned polls) {
	if (dwc3_ep_command(dwc, ep, DEPCMD_SETEPCONFIG, param0, param1, polls))
		return -1;
	return dwc3_ep_command(dwc, ep, DEPCMD_SETTRANSFRESOURCE, 1, 0, polls);
}

int dwc3_start_transfer(struct Dwc3 *dwc, unsigned ep,
			volatile struct Dwc3Trb *trb, uint64_t trb_dma,
			const volatile void *buffer, uint64_t buffer_dma,
			uint32_t length, unsigned type, unsigned polls) {
	// Address zero can be a valid DMA buffer in firmware.
	if (!trb || (trb_dma & 15) || length > DWC3_TRB_MAX_SIZE || type > 63)
		return -1;

	trb->buffer_low = (uint32_t)buffer_dma;
	trb->buffer_high = (uint32_t)(buffer_dma >> 32);
	trb->size = length;
	trb->control = (type << 4) | (1 << 11) | (1 << 10) | (1 << 1) | (1 << 0);

	if (length)
		dcache_clean((uintptr_t)buffer, (uintptr_t)buffer + length);
	dcache_clean((uintptr_t)trb, (uintptr_t)trb + sizeof(*trb));
	__asm__ volatile("dsb sy" ::: "memory");

	return dwc3_ep_command(dwc, ep, DEPCMD_STARTTRANSFER,
			       (uint32_t)(trb_dma >> 32), (uint32_t)trb_dma, polls);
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

int dwc3_stop(struct Dwc3 *dwc, unsigned polls) {
	dwc->regs->dctl &= ~DWC3_RUN_STOP;
	__asm__ volatile("dsb sy" ::: "memory");
	while (polls--) {
		uint32_t pending = dwc->regs->gevntcount & 0xfffc;
		if (pending)
			dwc->regs->gevntcount = pending;
		if (dwc->regs->dsts & DWC3_HALTED)
			return 0;
	}
	return -1;
}

void dwc3_set_address(struct Dwc3 *dwc, unsigned address) {
	dwc->regs->dcfg = (dwc->regs->dcfg & ~(0x7fu << 3)) | ((address & 0x7f) << 3);
}

void dwc3_enable_endpoints(struct Dwc3 *dwc, uint32_t mask) {
	dwc->regs->dalepena = mask;
}

void dwc3_enable_device_events(struct Dwc3 *dwc, uint32_t mask) {
	dwc->regs->devten = mask;
}

void dwc3_run(struct Dwc3 *dwc) {
	dwc->regs->dctl |= DWC3_RUN_STOP;
}
