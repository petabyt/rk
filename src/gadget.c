#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "main.h"
#include "dwc3.h"
#include "gadget.h"
#include "usb.h"

#define GADGET_POLLS 200000
#define GADGET_EP0_MAXP 64
#define GADGET_BULK_MAXP 512
#define GADGET_VID 0x2207
#define GADGET_PID 0x350b
#define GADGET_BCD_DEVICE 0x0200
#define GADGET_EVENT_BYTES 256

#define ROCK_CHUNK 4096

enum {
	PHASE_SETUP,
	PHASE_DATA,
	PHASE_STATUS,
};

enum {
	BULK_REQ,
	BULK_DATA_OUT,
	BULK_CONSUME,
	BULK_DATA_IN,
	BULK_RESP,
};

enum {
	DISPATCH_NONE,
	DISPATCH_EXEC,
	DISPATCH_RESET,
	DISPATCH_MASKROM,
	DISPATCH_SHUTDOWN,
};

struct Gadget {
	struct Dwc3 dwc;
	uintptr_t ddr_load_addr;
	uintptr_t main_load_addr;

	struct GadgetDeviceDescriptor dev_desc;
	struct GadgetConfigDescriptor cfg_desc;

	struct RockRequest req;
	struct RockResponse resp;
	uint8_t scratch[0x1000];
	uint8_t setup[8] __attribute__((aligned(8)));
	uint8_t zero16[16];
	uint8_t status2[2];
	uint8_t config1[1];
	uint8_t interface1[1];

	uint8_t phase;
	uint8_t data_in;
	uint8_t data_stage;
	uint8_t has_data;
	const volatile void *data_buf;
	uint32_t data_len;
	uint32_t chunk_len;

	uint8_t stage_id;
	uint8_t stage_bad;
	uint8_t stage_done;
	uint32_t stage_received;
	uint8_t pending_ddr;
	uint8_t pending_main;

	uint8_t bulk_phase;
	uint8_t bulk_ok;
	uint8_t bulk_dispatch;
	uint32_t bulk_addr;
	uint32_t bulk_len;
	uint32_t bulk_residue;
	uint32_t bulk_remaining;
	uint32_t bulk_chunk;
	uint64_t exec_entry;
	uint64_t exec_dtb;
};

static struct Gadget gadget;
static volatile uint32_t gadget_events[GADGET_EVENT_BYTES / sizeof(uint32_t)]
	__attribute__((aligned(64)));
static volatile struct Dwc3Trb gadget_trbs[5] __attribute__((aligned(64)));

static const uint8_t gadget_lang[4] = { 4, 3, 0x09, 0x04 };
static const uint8_t gadget_string1[10] = { 10, 3, 'F', 0, 'U', 0, 'T', 0, 'O', 0 };
static const uint8_t gadget_string2[10] = { 10, 3, 'r', 0, 'k', 0, '2', 0, ' ', 0 };
static const uint8_t gadget_qual[10] = { 10, 6, 0x00, 0x02, 0, 0, 0, 64, 1, 0 };

static int gadget_reset_eps(struct Gadget *g);
static void gadget_bulk_event(struct Gadget *g, unsigned ep, uint32_t event);

static volatile struct Dwc3Trb *gadget_trb(unsigned ep) {
	return &gadget_trbs[ep];
}

static uint16_t gadget_crc16(uint16_t crc, const volatile uint8_t *data,
			     uint32_t len) {
	while (len--) {
		crc ^= (uint16_t)*data++ << 8;
		for (unsigned i = 0; i < 8; i++)
			crc = (uint16_t)((crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0));
	}
	return crc;
}

static int gadget_ep0_arm_setup(struct Gadget *g) {
	volatile struct Dwc3Trb *trb = gadget_trb(0);
	return dwc3_start_transfer(&g->dwc, 0, trb, (uintptr_t)trb, g->setup,
				   (uintptr_t)g->setup, 8, DWC3_TRB_SETUP,
				   GADGET_POLLS);
}

static int gadget_ep0_arm_data(struct Gadget *g) {
	unsigned ep = g->data_in ? 1 : 0;
	volatile struct Dwc3Trb *trb = gadget_trb(ep);
	return dwc3_start_transfer(&g->dwc, ep, trb, (uintptr_t)trb,
				   g->data_buf, (uintptr_t)g->data_buf,
				   g->data_len, DWC3_TRB_DATA, GADGET_POLLS);
}

static int gadget_ep0_arm_status(struct Gadget *g) {
	unsigned ep = g->data_in ? 0 : 1;
	volatile struct Dwc3Trb *trb = gadget_trb(ep);
	return dwc3_start_transfer(&g->dwc, ep, trb, (uintptr_t)trb, g->setup,
				   (uintptr_t)g->setup, 0,
				   g->has_data ? DWC3_TRB_STATUS3 : DWC3_TRB_STATUS2,
				   GADGET_POLLS);
}

static int gadget_bulk_arm_in(struct Gadget *g, const volatile void *buf,
			      uint32_t len) {
	volatile struct Dwc3Trb *trb = gadget_trb(3);
	return dwc3_start_transfer(&g->dwc, 3, trb, (uintptr_t)trb, buf,
				   (uintptr_t)buf, len, DWC3_TRB_NORMAL,
				   GADGET_POLLS);
}

static int gadget_bulk_arm_out(struct Gadget *g, const volatile void *buf,
			       uint32_t len) {
	volatile struct Dwc3Trb *trb = gadget_trb(4);
	return dwc3_start_transfer(&g->dwc, 4, trb, (uintptr_t)trb, buf,
				   (uintptr_t)buf, len, DWC3_TRB_NORMAL,
				   GADGET_POLLS);
}

static int gadget_bulk_arm_request(struct Gadget *g) {
	return gadget_bulk_arm_out(g, &g->req, sizeof(g->req));
}

static void gadget_call_entry(uintptr_t addr, uintptr_t x0, uintptr_t x1)
	__attribute__((noreturn));

static void gadget_call_entry(uintptr_t addr, uintptr_t x0, uintptr_t x1) {
	__asm__ volatile("ic iallu" ::: "memory");
	__asm__ volatile("dsb sy" ::: "memory");
	__asm__ volatile("isb" ::: "memory");
	((void (*)(uintptr_t, uintptr_t))addr)(x0, x1);
	halt();
	__builtin_unreachable();
}

static uintptr_t gadget_load_addr(const struct Gadget *g, unsigned id) {
	return id == 1 ? g->ddr_load_addr : g->main_load_addr;
}

static void gadget_dispatch_stage(struct Gadget *g, unsigned id) {
	uintptr_t addr = gadget_load_addr(g, id);
	if (id == 1)
		gadget_call_entry(addr, 0, 0);
	if (dwc3_stop(&g->dwc, GADGET_POLLS)) {
		puts("USB gadget could not stop for image handoff");
		halt();
		return;
	}
	gadget_call_entry(addr, saved_boot_x0, saved_boot_x1);
}

static void gadget_request_done(struct Gadget *g) {
	uint8_t ddr = g->pending_ddr;
	uint8_t main = g->pending_main;

	g->phase = PHASE_SETUP;
	g->pending_ddr = 0;
	g->pending_main = 0;
	if (!main)
		gadget_ep0_arm_setup(g);
	if (ddr)
		gadget_dispatch_stage(g, 1);
	if (main)
		gadget_dispatch_stage(g, 2);
}

static void gadget_stage_fail(struct Gadget *g) {
	g->stage_bad = 1;
}

static void gadget_stage_chunk(struct Gadget *g) {
	uint32_t total = g->stage_received + g->chunk_len;
	uint32_t odd = total % ROCK_CHUNK;
	uint32_t pad = odd == 1;
	uintptr_t base = gadget_load_addr(g, g->stage_id);
	const volatile uint8_t *raw = (const volatile uint8_t *)base;
	uint32_t data;
	uint16_t crc, want;

	if (g->stage_bad || base == GADGET_NO_LOAD_ADDR)
		return;
	if (!odd) {
		g->stage_received = total;
		return;
	}
	if (total < 2 + pad) {
		gadget_stage_fail(g);
		return;
	}
	data = total - 2 - pad;
	crc = gadget_crc16(0xffff, raw, data);
	want = (raw[data] << 8) | raw[data + 1];
	g->stage_received = total;
	if (want != crc)
		return;
	g->stage_done = 1;
	if (g->stage_id == 1)
		g->pending_ddr = 1;
	else
		g->pending_main = 1;
}

static void gadget_ep0_data_done(struct Gadget *g, uint32_t event) {
	volatile struct Dwc3Trb *trb = gadget_trb(0);
	uint32_t residual = 0;
	uint32_t received;

	if (dwc3_transfer_result(trb, event, &residual) || residual) {
		if (g->data_stage)
			gadget_stage_fail(g);
		return;
	}
	received = g->data_len > residual ? g->data_len - residual : 0;
	if (!received)
		return;
	dcache_invalidate((uintptr_t)g->data_buf, (uintptr_t)g->data_buf + received);
	if (g->data_stage)
		gadget_stage_chunk(g);
}

static void gadget_stage_arm(struct Gadget *g, unsigned id, uint16_t length) {
	uintptr_t load_addr = gadget_load_addr(g, id);

	if (g->stage_id != id || g->stage_done || g->stage_bad) {
		g->stage_id = id;
		g->stage_done = 0;
		g->stage_bad = 0;
		g->stage_received = 0;
	}
	if (load_addr == GADGET_NO_LOAD_ADDR) {
		gadget_stage_fail(g);
		g->data_buf = g->scratch;
		g->data_len = length < sizeof(g->scratch) ? length : sizeof(g->scratch);
		return;
	}
	g->data_stage = 1;
	g->chunk_len = length;
	g->data_buf = (const volatile void *)(load_addr + g->stage_received);
	g->data_len = length;
}

static void gadget_ep0_generic_data(struct Gadget *g, uint16_t length) {
	if (!length || g->data_in)
		return;
	g->data_buf = g->scratch;
	g->data_len = length < sizeof(g->scratch) ? length : sizeof(g->scratch);
}

static void gadget_ep0_setup(struct Gadget *g) {
	uint8_t rt, rq;
	uint16_t value, index, length;

	dcache_invalidate((uintptr_t)g->setup, (uintptr_t)g->setup + 8);
	rt = g->setup[0];
	rq = g->setup[1];
	value = g->setup[2] | (g->setup[3] << 8);
	index = g->setup[4] | (g->setup[5] << 8);
	length = g->setup[6] | (g->setup[7] << 8);
	g->data_in = !!(rt & 0x80);
	g->has_data = !!length;
	g->data_stage = 0;
	g->data_buf = NULL;
	g->data_len = 0;
	g->chunk_len = 0;
	g->phase = PHASE_SETUP;

	if ((rt & 0x60) == 0x40 && rq == 0x0c && !g->data_in &&
	    (index == ROCKUSB_SEND_DDR || index == ROCKUSB_SEND_IMAGE)) {
		gadget_stage_arm(g, index == ROCKUSB_SEND_DDR ? 1 : 2, length);
		return;
	}

	if ((rt & 0x60) != 0) {
		gadget_ep0_generic_data(g, length);
		return;
	}

	switch (rq) {
	case USB_REQ_SET_ADDRESS:
		if (!rt && !index && !length && value <= 127)
			dwc3_set_address(&g->dwc, value);
		break;
	case USB_REQ_GET_STATUS:
		g->data_buf = g->status2;
		g->data_len = length < 2 ? length : 2;
		break;
	case USB_REQ_GET_DESCRIPTOR: {
		uint8_t dt = value >> 8;
		uint8_t di = value & 0xff;
		if (dt == 1) {
			g->data_buf = &g->dev_desc;
			g->data_len = length < 18 ? length : 18;
		} else if (dt == 2) {
			g->data_buf = &g->cfg_desc;
			g->data_len = length < 32 ? length : 32;
		} else if (dt == 3) {
			if (di == 0) {
				g->data_buf = gadget_lang;
				g->data_len = length < 4 ? length : 4;
			} else if (di == 1) {
				g->data_buf = gadget_string1;
				g->data_len = length < sizeof(gadget_string1) ? length : sizeof(gadget_string1);
			} else if (di == 2) {
				g->data_buf = gadget_string2;
				g->data_len = length < sizeof(gadget_string2) ? length : sizeof(gadget_string2);
			}
		} else if (dt == 6) {
			g->data_buf = gadget_qual;
			g->data_len = length < 10 ? length : 10;
		}
		break;
	}
	case USB_REQ_GET_CONFIGURATION:
		g->data_buf = g->config1;
		g->data_len = length < 1 ? length : 1;
		break;
	case USB_REQ_GET_INTERFACE:
		g->data_buf = g->interface1;
		g->data_len = length < 1 ? length : 1;
		break;
	default:
		break;
	}
}

static void gadget_ep0_notready(struct Gadget *g, unsigned ep, unsigned status) {
	if (status == 1 && g->phase == PHASE_SETUP) {
		if (ep != (g->data_in ? 1u : 0u))
			return;
		g->phase = PHASE_DATA;
		gadget_ep0_arm_data(g);
	} else if (status == 2 && g->phase != PHASE_STATUS) {
		g->phase = PHASE_STATUS;
		gadget_ep0_arm_status(g);
	}
}

static void gadget_ep0_complete(struct Gadget *g, unsigned ep, uint32_t event) {
	if (g->phase == PHASE_SETUP) {
		gadget_ep0_setup(g);
	} else if (g->phase == PHASE_DATA) {
		if (!g->data_in)
			gadget_ep0_data_done(g, event);
	} else if (g->phase == PHASE_STATUS) {
		uint32_t residual;
		if (dwc3_transfer_result(gadget_trb(ep), event, &residual) || residual) {
			g->pending_ddr = 0;
			g->pending_main = 0;
		}
		gadget_request_done(g);
	}
}

static void gadget_usb_reset(struct Gadget *g) {
	dwc3_set_address(&g->dwc, 0);
	g->pending_ddr = 0;
	g->pending_main = 0;
	g->stage_id = 0;
	g->stage_bad = 0;
	g->stage_done = 0;
	g->stage_received = 0;
	gadget_reset_eps(g);
}

static void gadget_event_word(struct Gadget *g, uint32_t ev) {
	if (ev & 1) {
		if (((ev >> 8) & 0x1f) == 1)
			gadget_usb_reset(g);
		return;
	}
	unsigned ep = (ev >> 1) & 0x1f;
	unsigned type = (ev >> 6) & 0xf;
	unsigned status = (ev >> 12) & 0xf;

	if (type == 1) {
		if (ep < 2)
			gadget_ep0_complete(g, ep, ev);
		else
			gadget_bulk_event(g, ep, ev);
	} else if (type == 3 && ep < 2) {
		gadget_ep0_notready(g, ep, status);
	}
}

static void gadget_bulk_consume_arm(struct Gadget *g) {
	uint32_t chunk = g->bulk_remaining < sizeof(g->scratch)
			     ? g->bulk_remaining : sizeof(g->scratch);

	g->bulk_chunk = chunk;
	gadget_bulk_arm_out(g, g->scratch, chunk);
}

static void gadget_bulk_respond(struct Gadget *g) {
	g->resp.signature = 0x53425355; // "USBS"
	g->resp.tag = g->req.tag;
	g->resp.residue = g->bulk_residue;
	g->resp.status = g->bulk_ok ? 0 : 1;
	g->bulk_phase = BULK_RESP;
	gadget_bulk_arm_in(g, &g->resp, sizeof(g->resp));
}

static void gadget_bulk_dispatch(struct Gadget *g) {
	if (g->bulk_dispatch == DISPATCH_EXEC) {
		g->bulk_dispatch = DISPATCH_NONE;
		gadget_call_entry((uintptr_t)g->exec_entry, g->exec_dtb, 0);
	}
	if (g->bulk_dispatch == DISPATCH_RESET) {
		g->bulk_dispatch = DISPATCH_NONE;
		msleep(20);
		plat_reset();
	}
	if (g->bulk_dispatch == DISPATCH_MASKROM) {
		g->bulk_dispatch = DISPATCH_NONE;
		msleep(20);
		plat_reset_maskrom();
	}
	if (g->bulk_dispatch == DISPATCH_SHUTDOWN) {
		g->bulk_dispatch = DISPATCH_NONE;
		msleep(20);
		plat_shutdown();
	}
}

static void gadget_bulk_request(struct Gadget *g) {
	uint32_t length, size, addr;

	dcache_invalidate((uintptr_t)&g->req, (uintptr_t)&g->req + sizeof(g->req));
	length = g->req.length;
	size = __builtin_bswap16(g->req.size);
	addr = __builtin_bswap32(g->req.address);

	g->bulk_addr = addr;
	g->bulk_len = length ? length : size;
	g->bulk_residue = 0;
	g->bulk_ok = 1;
	g->bulk_dispatch = DISPATCH_NONE;

	if (g->req.signature[0] != 'U' || g->req.signature[1] != 'S' ||
	    g->req.signature[2] != 'B' || g->req.signature[3] != 'C' ||
	    g->req.cmdlen < 6) {
		g->bulk_ok = 0;
		gadget_bulk_respond(g);
		return;
	}

	switch (g->req.opcode) {
	case OPCODE_TEST_UNIT_READY:
		break;
	case OPCODE_READ_CAPABILITY:
		g->bulk_phase = BULK_DATA_IN;
		gadget_bulk_arm_in(g, g->zero16, 8);
		return;
	case OPCODE_READ_CHIP_INFO:
		g->bulk_phase = BULK_DATA_IN;
		gadget_bulk_arm_in(g, g->zero16, 16);
		return;
	case OPCODE_READ_SDRAM:
		g->bulk_phase = BULK_DATA_IN;
		gadget_bulk_arm_in(g, (const volatile void *)(uintptr_t)addr,
				   g->bulk_len);
		return;
	case OPCODE_WRITE_SDRAM:
		if (g->bulk_len) {
			g->bulk_phase = BULK_DATA_OUT;
			gadget_bulk_arm_out(g,
					    (const volatile void *)(uintptr_t)addr,
					    g->bulk_len);
		} else {
			gadget_bulk_respond(g);
		}
		return;
	case OPCODE_EXEC_SDRAM: {
		uint32_t dtb;
		memcpy(&dtb, (const uint8_t *)&g->req +
		       offsetof(struct RockRequest, size), sizeof(dtb));
		dtb = __builtin_bswap32(dtb);
		g->exec_entry = addr;
		g->exec_dtb = dtb;
		g->bulk_dispatch = DISPATCH_EXEC;
		gadget_bulk_respond(g);
		return;
	}
	case OPCODE_RESET_DEVICE:
		if (g->req.subcode == 0)
			g->bulk_dispatch = DISPATCH_RESET;
		else if (g->req.subcode == 2)
			g->bulk_dispatch = DISPATCH_SHUTDOWN;
		else if (g->req.subcode == 3)
			g->bulk_dispatch = DISPATCH_MASKROM;
		else
			g->bulk_ok = 0;
		gadget_bulk_respond(g);
		return;
	default:
		g->bulk_ok = 0;
		g->bulk_residue = (g->req.flag & 0x80) ? 0 : g->bulk_len;
		if (!(g->req.flag & 0x80) && g->bulk_len) {
			g->bulk_phase = BULK_CONSUME;
			g->bulk_remaining = g->bulk_len;
			gadget_bulk_consume_arm(g);
		} else {
			gadget_bulk_respond(g);
		}
		return;
	}
	gadget_bulk_respond(g);
}

static void gadget_bulk_event(struct Gadget *g, unsigned ep, uint32_t event) {
	volatile struct Dwc3Trb *trb = gadget_trb(ep);
	uint32_t residual = 0;

	if (dwc3_transfer_result(trb, event, &residual)) {
		g->bulk_phase = BULK_REQ;
		gadget_bulk_arm_request(g);
		return;
	}

	switch (g->bulk_phase) {
	case BULK_REQ:
		gadget_bulk_request(g);
		return;
	case BULK_DATA_OUT: {
		uint32_t received = g->bulk_len > residual ? g->bulk_len - residual : 0;
		if (received)
			dcache_invalidate(g->bulk_addr, g->bulk_addr + received);
		gadget_bulk_respond(g);
		return;
	}
	case BULK_CONSUME: {
		uint32_t got = g->bulk_chunk > residual ? g->bulk_chunk - residual : 0;
		g->bulk_remaining = got < g->bulk_remaining ? g->bulk_remaining - got : 0;
		if (g->bulk_remaining) {
			gadget_bulk_consume_arm(g);
			return;
		}
		gadget_bulk_respond(g);
		return;
	}
	case BULK_DATA_IN:
		gadget_bulk_respond(g);
		return;
	case BULK_RESP:
		g->bulk_phase = BULK_REQ;
		gadget_bulk_arm_request(g);
		gadget_bulk_dispatch(g);
		return;
	}
}

static int gadget_reset_eps(struct Gadget *g) {
	uint32_t control = DWC3_DEPCFG_MAX_PACKET(GADGET_EP0_MAXP);
	uint32_t bulk = DWC3_DEPCFG_TYPE(2u) | DWC3_DEPCFG_MAX_PACKET(GADGET_BULK_MAXP);
	uint32_t control_events = DWC3_DEPCFG_XFER_COMPLETE | DWC3_DEPCFG_XFER_NOT_READY;
	uint32_t bulk_events = DWC3_DEPCFG_XFER_COMPLETE;

	if (dwc3_begin_ep_config(&g->dwc, GADGET_POLLS) ||
	    dwc3_configure_ep(&g->dwc, 0, control, control_events, GADGET_POLLS) ||
	    dwc3_configure_ep(&g->dwc, 1, control,
			      DWC3_DEPCFG_EP_NUMBER(1u) | control_events, GADGET_POLLS) ||
	    dwc3_configure_ep(&g->dwc, 3, bulk | DWC3_DEPCFG_FIFO(1u),
			      DWC3_DEPCFG_EP_NUMBER(3u) | bulk_events, GADGET_POLLS) ||
	    dwc3_configure_ep(&g->dwc, 4, bulk,
			      DWC3_DEPCFG_EP_NUMBER(4u) | bulk_events, GADGET_POLLS))
		return -1;
	dwc3_enable_endpoints(&g->dwc, (1u << 0) | (1u << 1) | (1u << 3) | (1u << 4));
	g->phase = PHASE_SETUP;
	g->bulk_phase = BULK_REQ;
	if (gadget_ep0_arm_setup(g))
		return -1;
	if (gadget_bulk_arm_request(g))
		return -1;
	return 0;
}

int gadget_service(void) {
	struct Gadget *g = &gadget;
	uint32_t ev;

	for (int n = 0; n < 32; n++) {
		int r = dwc3_next_event(&g->dwc, &ev);
		if (r < 0)
			return -1;
		if (!r)
			break;
		gadget_event_word(g, ev);
	}
	return 0;
}

void gadget_run(void) {
	for (;;) {
		if (gadget_service() < 0)
			halt();
	}
}

static void gadget_build_desc(struct Gadget *g) {
	g->dev_desc = (struct GadgetDeviceDescriptor) {
		.length = sizeof(g->dev_desc), .type = 1, .usb_version = 0x0201,
		.max_packet_size = GADGET_EP0_MAXP,
		.vendor = GADGET_VID, .product = GADGET_PID,
		.device_version = GADGET_BCD_DEVICE,
		.manufacturer = 1, .product_string = 2, .configurations = 1,
	};
	g->cfg_desc = (struct GadgetConfigDescriptor) {
		.length = 9, .type = 2, .total_length = sizeof(g->cfg_desc),
		.interfaces = 1, .value = 1, .attributes = 0x80, .max_power = 50,
		.interface = {
			.length = 9, .type = 4, .endpoints = 2,
			.interface_class = 0xff, .subclass = 0x06, .protocol = 0x05,
		},
		.out = {
			.length = 7, .type = 5, .address = 0x02,
			.attributes = 2, .max_packet_size = GADGET_BULK_MAXP,
		},
		.in = {
			.length = 7, .type = 5, .address = 0x81,
			.attributes = 2, .max_packet_size = GADGET_BULK_MAXP,
		},
	};
}

int gadget_start(uintptr_t dwc3_base, uintptr_t ddr_load_addr,
		 uintptr_t main_load_addr) {
	struct Gadget *g = &gadget;

	g->dwc.regs = (volatile struct Dwc3Registers *)dwc3_base;
	g->ddr_load_addr = ddr_load_addr;
	g->main_load_addr = main_load_addr;
	gadget_build_desc(g);
	memset(g->zero16, 0, sizeof(g->zero16));
	memset(g->status2, 0, sizeof(g->status2));
	g->config1[0] = 1;
	g->interface1[0] = 0;
	g->pending_ddr = 0;
	g->pending_main = 0;
	g->stage_id = 0;
	g->stage_bad = 0;
	g->stage_done = 0;
	g->stage_received = 0;

	if (dwc3_stop(&g->dwc, 1000000))
		return -1;
	dwc3_set_address(&g->dwc, 0);
	if (dwc3_set_events(&g->dwc, gadget_events, (uintptr_t)gadget_events,
			    sizeof(gadget_events)))
		return -1;
	dwc3_enable_device_events(&g->dwc, DWC3_DEVTEN_RESET | DWC3_DEVTEN_CONNECT_DONE);
	if (gadget_reset_eps(g))
		return -1;
	dwc3_run(&g->dwc);
	return 0;
}
