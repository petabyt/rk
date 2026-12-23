#include <stddef.h>
#include <stdint.h>
#include "dwc3.h"

#define OTG_FB_POLLS 200000
#define OTG_FB_XFER_COMPLETE 1u

/* Supplied by firmware, never by the USB host. Pixels must be R,G,B,A bytes. */
struct OtgFbConfig {
	uintptr_t cpu_addr;
	uint64_t dma_addr;
	size_t capacity;
	uint32_t width;
	uint32_t height;
	uint32_t stride;
};

enum {
	OTG_FB_UNBOUND,
	OTG_FB_IDLE,
	OTG_FB_HEADER,
	OTG_FB_PAYLOAD,
	OTG_FB_FAILED,
};

/*
 * One frame per request on a dedicated bulk IN endpoint. The shared gadget
 * handles requests and advertises the endpoint; it also owns the event ring,
 * endpoint/FIFO setup, and controller lifecycle. It must serialize these calls
 * with event dispatch and configure this endpoint for XferComplete events.
 *
 * PAM: read the P7 header as one transfer, then read exactly width*height*4
 * bytes. JPEG: read a 4-byte little-endian length, then exactly that many
 * bytes of JPEG. In either mode there is no trailing status packet or ZLP;
 * do not rely on a short packet to end the payload.
 */
static struct {
	struct Dwc3 *dwc;
	unsigned ep;
	unsigned phase;
	uintptr_t pam_cpu;
	uint64_t pam_dma;
	uint32_t pam_bytes;
	uint32_t pam_header_bytes;
	uintptr_t payload_cpu;
	uint64_t payload_dma;
	uint32_t payload_bytes;
} otg_fb;

/* Resident, DMA-visible, identity-mapped storage, as in gadget.c. Keep the
 * hardware-written TRB on its own cache line for dwc3_transfer_result(). */
static volatile union {
	struct Dwc3Trb trb;
	uint8_t cache_line[64];
} otg_fb_dma __attribute__((aligned(64)));
static uint8_t otg_fb_pam_header[128] __attribute__((aligned(64)));
static uint8_t otg_fb_jpeg_header[64] __attribute__((aligned(64)));

static uint8_t *otg_fb_text(uint8_t *p, const char *s) {
	while (*s)
		*p++ = *s++;
	return p;
}

static uint8_t *otg_fb_decimal(uint8_t *p, uint32_t value) {
	uint8_t digits[10];
	unsigned n = 0;

	do {
		digits[n++] = '0' + value % 10;
		value /= 10;
	} while (value);
	while (n)
		*p++ = digits[--n];
	return p;
}

static int otg_fb_valid_buffer(uintptr_t cpu, uint64_t dma, uint32_t bytes) {
	return bytes && bytes <= DWC3_TRB_MAX_SIZE &&
	       bytes <= UINTPTR_MAX - cpu && bytes <= UINT64_MAX - dma;
}

/* Bind once. ep is the allocated DWC3 physical IN endpoint (2*n+1).
 * Pass NULL for fb if only a JPEG producer will supply frames. */
int otg_fb_init(struct Dwc3 *dwc, unsigned ep, const struct OtgFbConfig *fb) {
	if (otg_fb.phase != OTG_FB_UNBOUND || !dwc || !dwc->regs ||
	    ep < 3 || ep >= 32 || !(ep & 1))
		return -1;

	if (fb) {
		uint32_t bytes;
		uint8_t *p;

		if (!fb->width || fb->width > UINT32_MAX / 4 || !fb->height ||
		    fb->stride != fb->width * 4 ||
		    fb->height > DWC3_TRB_MAX_SIZE / fb->stride)
			return -1;
		bytes = fb->stride * fb->height;
		if (bytes > fb->capacity ||
		    !otg_fb_valid_buffer(fb->cpu_addr, fb->dma_addr, bytes))
			return -1;

		/* Two uint32_t dimensions are at most ten digits each. */
		p = otg_fb_text(otg_fb_pam_header, "P7\nWIDTH ");
		p = otg_fb_decimal(p, fb->width);
		p = otg_fb_text(p, "\nHEIGHT ");
		p = otg_fb_decimal(p, fb->height);
		p = otg_fb_text(p, "\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n");
		otg_fb.pam_header_bytes = p - otg_fb_pam_header;
		otg_fb.pam_cpu = fb->cpu_addr;
		otg_fb.pam_dma = fb->dma_addr;
		otg_fb.pam_bytes = bytes;
	}

	otg_fb.dwc = dwc;
	otg_fb.ep = ep;
	otg_fb.phase = OTG_FB_IDLE;
	return 0;
}

static int otg_fb_submit(uintptr_t cpu, uint64_t dma, uint32_t bytes) {
	if (dwc3_start_transfer(otg_fb.dwc, otg_fb.ep, &otg_fb_dma.trb,
				(uintptr_t)&otg_fb_dma.trb, (const volatile void *)cpu,
				dma, bytes, DWC3_TRB_NORMAL, OTG_FB_POLLS)) {
		/* A command timeout does not prove that the hardware is idle. */
		otg_fb.phase = OTG_FB_FAILED;
		return -1;
	}
	return 0;
}

static int otg_fb_begin(const uint8_t *header, uint32_t header_bytes,
			uintptr_t cpu, uint64_t dma, uint32_t bytes) {
	otg_fb.payload_cpu = cpu;
	otg_fb.payload_dma = dma;
	otg_fb.payload_bytes = bytes;
	otg_fb.phase = OTG_FB_HEADER;
	return otg_fb_submit((uintptr_t)header, (uintptr_t)header, header_bytes);
}

/* No snapshot: Linux may keep drawing. The caller must establish DMA
 * visibility of guest writes and keep the mapping valid throughout. */
int otg_fb_request_pam(void) {
	if (otg_fb.phase != OTG_FB_IDLE || !otg_fb.pam_bytes)
		return -1;
	return otg_fb_begin(otg_fb_pam_header, otg_fb.pam_header_bytes,
			    otg_fb.pam_cpu, otg_fb.pam_dma, otg_fb.pam_bytes);
}

/* Send an already encoded JPEG. The producer must complete any DMA/cache
 * synchronization and hold the buffer until completion or endpoint quiesce. */
int otg_fb_request_jpeg(uintptr_t cpu, uint64_t dma, uint32_t bytes) {
	if (otg_fb.phase != OTG_FB_IDLE || !otg_fb_valid_buffer(cpu, dma, bytes))
		return -1;
	for (unsigned i = 0; i < 4; i++)
		otg_fb_jpeg_header[i] = bytes >> (8 * i);
	return otg_fb_begin(otg_fb_jpeg_header, 4, cpu, dma, bytes);
}

/* Return 0 if ignored, 1 if payload queued, 2 if the frame completed, or -1
 * on transfer failure. A failed frame requires host and endpoint recovery. */
int otg_fb_event(uint32_t event) {
	uint32_t residual;

	if ((otg_fb.phase != OTG_FB_HEADER && otg_fb.phase != OTG_FB_PAYLOAD) ||
	    (event & 1) || ((event >> 1) & 0x1f) != otg_fb.ep ||
	    ((event >> 6) & 0xf) != OTG_FB_XFER_COMPLETE)
		return 0;
	if (dwc3_transfer_result(&otg_fb_dma.trb, event, &residual) || residual) {
		otg_fb.phase = OTG_FB_FAILED;
		return -1;
	}
	if (otg_fb.phase == OTG_FB_HEADER) {
		otg_fb.phase = OTG_FB_PAYLOAD;
		if (otg_fb_submit(otg_fb.payload_cpu, otg_fb.payload_dma,
				  otg_fb.payload_bytes))
			return -1;
		return 1;
	}
	otg_fb.phase = OTG_FB_IDLE;
	return 2;
}

/* Call only once the dispatcher has stopped DMA on this endpoint, drained
 * stale completions and discarded the host's partial frame. No MMIO here. */
void otg_fb_reset(void) {
	if (otg_fb.phase != OTG_FB_UNBOUND)
		otg_fb.phase = OTG_FB_IDLE;
}
