#include <stdint.h>

#define REG(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define UART 0xfeb50000UL
#define GPIO1 0xfec20000UL
#define CRU 0xfd7c0000UL
#define BUS_IOC 0xfd5f8000UL
#define PMU 0xfd8d0000UL
#define HPTIMER 0xfd8c8000UL

static void text(const char *s)
{
	while (*s) {
		for (unsigned i = 0; i < 100000; ++i)
			if (REG(UART + 0x14) & 0x20) {
				REG(UART) = (unsigned char)*s;
				break;
			}
		++s;
	}
}

static void hex(const char *s, uint32_t n)
{
	static const char digits[] = "0123456789abcdef";
	text(s);
	for (int i = 28; i >= 0; i -= 4) {
		char out[2];
		out[0] = digits[(n >> i) & 15];
		out[1] = 0;
		text(out);
	}
	text("\r\n");
}

static uint64_t ticks(void)
{
	uint64_t v;
	__asm__ volatile("mrs %0, cntpct_el0" : "=r"(v));
	return v;
}

#ifdef XHCI_TEST
/* Time-based delay with an independent instruction-count bound. */
static void delay_ms(unsigned ms)
{
	uint64_t start = ticks();
	for (unsigned i = 0; i < 500000000U; ++i)
		if (ticks() - start >= (uint64_t)ms * 24000)
			break;
}

#ifdef XHCI_RING_TEST
/* Experimental DMA area, not a proven Boot ROM reservation. */
#ifdef XHCI_FB_TEST
#define DMA_BASE 0xff0e1000UL
static int descriptor_ok = -1;
#else
#define DMA_BASE 0xff0d0000UL
#endif
static void sync_dma(void)
{
	for (uintptr_t p = DMA_BASE; p < DMA_BASE + 0x6000; p += 64)
		__asm__ volatile("dc civac, %0" :: "r"(p) : "memory");
	__asm__ volatile("dsb sy" ::: "memory");
}

static int wait_clear(uintptr_t addr, uint32_t bits, unsigned ms)
{
	uint64_t start = ticks();
	for (unsigned i = 0; i < 20000000U; ++i) {
		if (!(REG(addr) & bits))
			return 1;
		if (ticks() - start >= (uint64_t)ms * 24000)
			break;
	}
	return 0;
}

static void ring_probe(uintptr_t x)
{
	uint32_t hcs2 = REG(x + 8);
	uint32_t scratchpads = (((hcs2 >> 21) & 31) << 5) | ((hcs2 >> 27) & 31);
	uint32_t caplen = REG(x) & 0xff;
	uintptr_t op = x + caplen;
	uintptr_t db = x + (REG(x + 0x14) & ~3U);
	uintptr_t rt = x + (REG(x + 0x18) & ~31U);
	uint64_t sctlr;
	__asm__ volatile("mrs %0, CurrentEL" : "=r"(sctlr));
	hex("CurrentEL=", (uint32_t)sctlr);
	hex("HCSPARAMS2=", hcs2);
	hex("scratchpad count=", scratchpads);
	hex("doorbell offset=", (uint32_t)(db - x));
	hex("runtime offset=", (uint32_t)(rt - x));
	if (scratchpads > 1 || !(REG(op + 8) & 1) ||
	    caplen != 0x20 || db - x >= 0x400000 || rt - x >= 0x400000) {
		text("Unsupported xHCI layout or scratchpad requirement; abort\r\n");
		return;
	}
	REG(op) &= ~1U;
	if (!wait_clear(op + 4, 1U << 11, 1))
		text("controller-not-ready before reset\r\n");
	REG(op) |= 2; /* HCRST */
	if (!wait_clear(op, 2, 500) || !wait_clear(op + 4, 1U << 11, 500)) {
		text("xHCI reset timed out\r\n");
		return;
	}
	/* Narrow the diagnostic SRAM firewall as in the framebuffer experiment. */
	REG(0xfe038000UL) = 0;
	for (uintptr_t p = DMA_BASE; p < DMA_BASE + 0x6000; p += 4)
		REG(p) = 0;
	/* DCBAA at +0, command ring +0x1000, event ring +0x2000,
	 * event-ring segment table +0x2100, scratchpad +0x3000. */
	if (scratchpads) {
		REG(DMA_BASE) = DMA_BASE + 0x200; /* scratchpad pointer array */
		REG(DMA_BASE + 0x200) = DMA_BASE + 0x3000;
	}
	REG(DMA_BASE + 0x1000 + 12) = (23U << 10) | 1; /* No-op command */
	REG(DMA_BASE + 0x2100) = DMA_BASE + 0x2000;
	REG(DMA_BASE + 0x2108) = 16; /* event TRBs */
	sync_dma();
	REG(op + 0x30) = DMA_BASE; /* DCBAAP */
	REG(op + 0x34) = 0;
	REG(op + 0x18) = (DMA_BASE + 0x1000) | 1; /* CRCR, cycle 1 */
	REG(op + 0x1c) = 0;
	REG(op + 0x38) = 1; /* one device slot enabled */
	REG(rt + 0x28) = 1; /* ERSTSZ */
	REG(rt + 0x30) = DMA_BASE + 0x2100;
	REG(rt + 0x34) = 0;
	REG(rt + 0x38) = DMA_BASE + 0x2000;
	REG(rt + 0x3c) = 0;
	__asm__ volatile("dsb sy" ::: "memory");
	REG(op) |= 1; /* run, interrupts disabled */
	hex("MFINDEX initially=", REG(rt));
	delay_ms(10);
	hex("MFINDEX later=", REG(rt));
	hex("ring test USBSTS after run=", REG(op + 4));
	REG(db) = 0; /* ring command doorbell */
	__asm__ volatile("dsb sy" ::: "memory");
	uint64_t start = ticks();
	for (unsigned i = 0; i < 1000000U; ++i) {
		sync_dma();
		if ((REG(DMA_BASE + 0x201c) & 1) ||
		    (((REG(DMA_BASE + 0x200c) >> 10) & 63) == 33))
			break;
		if (ticks() - start >= 12000000ULL)
			break;
	}
	hex("event dword0=", REG(DMA_BASE + 0x2000));
	hex("event dword1=", REG(DMA_BASE + 0x2004));
	hex("event dword2=", REG(DMA_BASE + 0x2008));
	hex("event dword3=", REG(DMA_BASE + 0x200c));
	hex("event1 dword0=", REG(DMA_BASE + 0x2010));
	hex("event1 dword1=", REG(DMA_BASE + 0x2014));
	hex("event1 dword2=", REG(DMA_BASE + 0x2018));
	hex("event1 dword3=", REG(DMA_BASE + 0x201c));
	hex("ring test USBSTS final=", REG(op + 4));
	if (REG(DMA_BASE + 0x2010) == DMA_BASE + 0x1000 &&
	    (REG(DMA_BASE + 0x2018) >> 24) == 1 &&
	    ((REG(DMA_BASE + 0x201c) >> 10) & 63) == 33) {
		text("No-op command completed successfully\r\n");
		/* Preserve only port power; PR triggers USB2 port reset. */
		REG(op + 0x400) = (REG(op + 0x400) & (1U << 9)) | (1U << 4);
		if (!wait_clear(op + 0x400, 1U << 4, 500))
			text("Port reset timed out\r\n");
		delay_ms(50); /* USB reset recovery before addressing */
		hex("PORTSC1 after reset=", REG(op + 0x400));
		/* Enable Slot command in the next command TRB. */
		REG(DMA_BASE + 0x101c) = (9U << 10) | 1;
		sync_dma();
		REG(db) = 0;
		start = ticks();
		for (unsigned i = 0; i < 1000000U; ++i) {
			sync_dma();
			int found = 0;
			for (unsigned j = 2; j < 16; ++j)
				if ((REG(DMA_BASE + 0x200c + j * 16) & 1) &&
				    REG(DMA_BASE + 0x2000 + j * 16) == DMA_BASE + 0x1010)
					found = 1;
			if (found || ticks() - start >= 12000000ULL)
				break;
		}
		for (unsigned j = 2; j < 6; ++j) {
			if (!(REG(DMA_BASE + 0x200c + j * 16) & 1))
				break;
			hex("event pointer=", REG(DMA_BASE + 0x2000 + j * 16));
			hex("event status=", REG(DMA_BASE + 0x2008 + j * 16));
			hex("event control=", REG(DMA_BASE + 0x200c + j * 16));
		}
		/* Continue only after successful Enable Slot for slot 1. */
		int slot_ok = 0;
		for (unsigned j = 2; j < 16; ++j) {
			uintptr_t ev = DMA_BASE + 0x2000 + j * 16;
			if (REG(ev) == DMA_BASE + 0x1010 &&
			    (REG(ev + 8) >> 24) == 1 &&
			    (REG(ev + 12) >> 24) == 1)
				slot_ok = 1;
		}
		if (slot_ok && (REG(op + 0x400) & 3) == 3) {
			unsigned ctx = (REG(x + 0x10) & 4) ? 64 : 32;
			uintptr_t input = DMA_BASE + 0x4000;
			uintptr_t ep0 = input + 2 * ctx;
			hex("context size=", ctx);
			REG(DMA_BASE + 8) = DMA_BASE + 0x5000; /* DCBAA slot 1 */
			REG(input + 4) = 3; /* add slot and endpoint 0 */
			REG(input + ctx) = (1U << 27) | (1U << 20); /* 1 context, FS */
			REG(input + ctx + 4) = 1U << 16; /* root port 1 */
			REG(ep0 + 4) = (8U << 16) | (4U << 3) | (3U << 1);
			REG(ep0 + 8) = (DMA_BASE + 0x2800) | 1;
			REG(ep0 + 16) = 8; /* average TRB length */
			REG(DMA_BASE + 0x1020) = input;
			/* BSR diagnostic: validate contexts without SET_ADDRESS. */
			REG(DMA_BASE + 0x102c) = (1U << 24) | (11U << 10) | (1U << 9) | 1;
			sync_dma();
			REG(db) = 0;
			start = ticks();
			for (unsigned i = 0; i < 1000000U; ++i) {
				sync_dma();
				int found = 0;
				for (unsigned j = 2; j < 16; ++j)
					if ((REG(DMA_BASE + 0x200c + j * 16) & 1) &&
					    REG(DMA_BASE + 0x2000 + j * 16) == DMA_BASE + 0x1020)
						found = 1;
				if (found || ticks() - start >= 72000000ULL)
					break;
			}
			for (unsigned j = 2; j < 16; ++j) {
				uintptr_t ev = DMA_BASE + 0x2000 + j * 16;
				if (REG(ev + 12) & 1) {
					hex("address phase event pointer=", REG(ev));
					hex("address phase event status=", REG(ev + 8));
					hex("address phase event control=", REG(ev + 12));
				}
				if (REG(ev) != DMA_BASE + 0x1020 || !(REG(ev + 12) & 1))
					continue;
				hex("address device event status=", REG(ev + 8));
				hex("address device event control=", REG(ev + 12));
			}
			hex("address phase USBSTS=", REG(op + 4));
			hex("address phase CRCR=", REG(op + 0x18));
			hex("address phase PORTSC=", REG(op + 0x400));
			int bsr_ok = 0;
			for (unsigned j = 2; j < 16; ++j) {
				uintptr_t ev = DMA_BASE + 0x2000 + j * 16;
				if (REG(ev) == DMA_BASE + 0x1020 &&
				    (REG(ev + 8) >> 24) == 1 && (REG(ev + 12) & 1))
					bsr_ok = 1;
			}
			if (bsr_ok) {
				text("BSR context setup succeeded; try USB SET_ADDRESS\r\n");
				delay_ms(100);
				REG(DMA_BASE + 0x1030) = input;
				REG(DMA_BASE + 0x103c) = (1U << 24) | (11U << 10) | 1;
				sync_dma();
				REG(db) = 0;
				start = ticks();
				for (unsigned i = 0; i < 1000000U; ++i) {
					sync_dma();
					int found = 0;
					for (unsigned j = 2; j < 16; ++j)
						if ((REG(DMA_BASE + 0x200c + j * 16) & 1) &&
						    REG(DMA_BASE + 0x2000 + j * 16) == DMA_BASE + 0x1030)
							found = 1;
					if (found || ticks() - start >= 72000000ULL)
						break;
				}
				int found = 0;
				int addressed = 0;
				for (unsigned j = 2; j < 16; ++j) {
					uintptr_t ev = DMA_BASE + 0x2000 + j * 16;
					if (REG(ev) == DMA_BASE + 0x1030 && (REG(ev + 12) & 1)) {
						found = 1;
						addressed = (REG(ev + 8) >> 24) == 1;
						hex("SET_ADDRESS completion=", REG(ev + 8));
						hex("SET_ADDRESS event=", REG(ev + 12));
					}
				}
				if (!found)
					text("SET_ADDRESS: no completion before timeout\r\n");
				hex("SET_ADDRESS PORTSC=", REG(op + 0x400));
				if (addressed) {
					uintptr_t tr = DMA_BASE + 0x2800;
					uintptr_t data = DMA_BASE + 0x2c00;
					/* GET_DESCRIPTOR(Device, 18): setup, IN data, OUT status. */
					REG(tr) = 0x01000680;
					REG(tr + 4) = 0x00120000;
					REG(tr + 8) = 8;
					REG(tr + 12) = (3U << 16) | (2U << 10) | (1U << 6) | (1U << 4) | 1;
					REG(tr + 16) = data;
					REG(tr + 24) = 18;
					REG(tr + 28) = (1U << 16) | (3U << 10) | (1U << 4) | 1;
					REG(tr + 40) = 0;
					REG(tr + 44) = (4U << 10) | (1U << 5) | 1;
					sync_dma();
					REG(db + 4) = 1; /* slot 1, endpoint 0 */
					start = ticks();
					for (unsigned i = 0; i < 1000000U; ++i) {
						sync_dma();
						int done = 0;
						for (unsigned j = 2; j < 16; ++j) {
							uintptr_t ev = DMA_BASE + 0x2000 + j * 16;
							if ((REG(ev + 12) & 1) &&
							    ((REG(ev + 12) >> 10) & 63) == 32)
								done = 1;
						}
						if (done || ticks() - start >= 72000000ULL)
							break;
					}
					int done = 0;
					for (unsigned j = 2; j < 16; ++j) {
						uintptr_t ev = DMA_BASE + 0x2000 + j * 16;
						if ((REG(ev + 12) & 1) &&
						    ((REG(ev + 12) >> 10) & 63) == 32) {
							done = 1;
#ifdef XHCI_FB_TEST
							if (REG(ev) == tr + 32 &&
							    (REG(ev + 8) >> 24) == 1 &&
							    (REG(data) & 0xffff) == 0x0112)
								descriptor_ok = 1;
#endif
							hex("descriptor event pointer=", REG(ev));
							hex("descriptor event status=", REG(ev + 8));
							hex("descriptor event control=", REG(ev + 12));
						}
					}
					if (!done)
						text("descriptor transfer: no completion before timeout\r\n");
					for (unsigned j = 0; j < 5; ++j)
						hex("descriptor word=", REG(data + 4 * j));
				}
			}
		} else {
			text("slot allocation or port enable failed; no address command\r\n");
		}
	}
	REG(op) &= ~1U; /* stop DMA before reset */
	uint64_t halt_start = ticks();
	for (unsigned i = 0; i < 2000000U; ++i) {
		if (REG(op + 4) & 1U)
			break;
		if (ticks() - halt_start >= 12000000ULL)
			break;
	}
	hex("xHCI USBSTS after halt request=", REG(op + 4));
}
#endif

static void xhci_probe(void)
{
	const uintptr_t phy = 0xfd5d4000UL;
	const uintptr_t x = 0xfc400000UL;
	uint32_t v;

	text("USB2 PHY1 setup and DWC3 host-mode diagnostic\r\n");
	text("Allow 2 seconds for USB-A VBUS and device startup\r\n");
	delay_ms(2000);
	/* RK3588 USB2 PHY tuning and resume, based on the Linux PHY driver. */
	REG(phy + 8) = 1U << 29; /* deassert analog SIDDQ */
	REG(CRU + 0xa98) = (1U << 30) | (1U << 14); /* OTGPHY_U3_1 reset */
	delay_ms(1);
	REG(CRU + 0xa98) = 1U << 30;
	delay_ms(1);
	REG(phy + 0x0c) = (0x1fU << 16) | 0x15;
	REG(phy + 0x04) = (0xfU << 24) | 0x900;
	REG(phy + 0x08) = (3U << 19) | 0x10;
	REG(phy + 0x10) = (3U << 16) | 3;
	REG(phy + 0x00) = 1U << 16; /* 480 MHz output on */
	REG(phy + 0x0c) = 1U << 27; /* leave suspend */
	/* RK3588 requires a PHY reset after leaving suspend. */
	REG(CRU + 0xa98) = (1U << 30) | (1U << 14);
	delay_ms(1);
	REG(CRU + 0xa98) = 1U << 30;
	delay_ms(2);
	hex("PHY1 status=", REG(phy + 0xc0));
	/* EDK2/Linux combo PHY high-speed-only mode disables the U3 port. */
	REG(0xfd5ac034UL) = 0xffff0188;
	__asm__ volatile("dsb sy" ::: "memory");
	hex("USB3OTG1 GRF=", REG(0xfd5ac034UL));

	/* EDK2 DWC3 core reset, isolated to USB3OTG1. */
	REG(x + 0xc110) |= 1U << 11;
	REG(x + 0xc2c0) |= 1U << 31;
	REG(x + 0xc200) |= 1U << 31;
	__asm__ volatile("dsb sy" ::: "memory");
	REG(x + 0xc2c0) &= ~(1U << 31);
	REG(x + 0xc200) &= ~(1U << 31);
	__asm__ volatile("dsb sy" ::: "memory");
	REG(x + 0xc110) &= ~(1U << 11);
	v = REG(x + 0xc110);
	v &= ~((3U << 12) | (3U << 4) | (1U << 3));
	v |= 1U << 12; /* host */
	REG(x + 0xc110) = v;
	v = REG(x + 0xc200);
	v &= ~((15U << 10) | (1U << 30) | (1U << 6) | 1U);
	v |= (5U << 10) | (1U << 3);
	REG(x + 0xc200) = v;
	REG(x + 0xc2c0) &= ~((1U << 18) | (1U << 17));
	REG(x + 0xc11c) |= (1U << 28) | (1U << 17);
	__asm__ volatile("dsb sy" ::: "memory");
	delay_ms(100);
	hex("DWC3 GCTL=", REG(x + 0xc110));
	hex("DWC3 USB2PHYCFG=", REG(x + 0xc200));
	hex("xHCI USBCMD=", REG(x + 0x20));
	hex("xHCI USBSTS=", REG(x + 0x24));
	hex("xHCI PORTSC1=", REG(x + 0x420));
	hex("xHCI PORTSC2=", REG(x + 0x430));
#ifdef XHCI_RING_TEST
	ring_probe(x);
#endif
#ifndef XHCI_RING_TEST
	text("No DMA rings or USB transfers in this diagnostic\r\n");
#else
	text("Diagnostic complete; no serial class transfer attempted\r\n");
#endif
}
#endif

#ifdef XHCI_FB_TEST
int xhci_fb_test(void)
{
	/* DMA_BASE is beyond the framebuffer + 256-byte guard, and fits SRAM. */
	_Static_assert(0xff0d0000UL + 65536 + 256 <= DMA_BASE, "framebuffer overlap");
	_Static_assert(DMA_BASE + 0x6000 <= 0xff100000UL, "DMA outside SRAM");
	descriptor_ok = -1;
	REG(CRU + 0x840) = 1U << 30;
	REG(GPIO1 + 0x00) = (1U << 23) | (1U << 7);
	REG(GPIO1 + 0x04) = (1U << 29) | (1U << 13);
	REG(BUS_IOC + 0x24) = 0xf0000000;
	REG(BUS_IOC + 0x3c) = 0x00f00000;
	REG(GPIO1 + 0x08) = (1U << 23) | (1U << 7);
	REG(GPIO1 + 0x0c) = (1U << 29) | (1U << 13);
	__asm__ volatile("dsb sy" ::: "memory");
	if (!(REG(PMU + 0x8180) & (1U << 27)))
		xhci_probe();
	return descriptor_ok;
}
#else
void demo_main(void)
{
	REG(0xfd5f4000UL) = 0x00f00080;
	REG(0xfd5f800cUL) = 0x00f000a0;
	REG(UART + 0x0c) = 3;
	REG(UART + 0x04) = 0;
	REG(UART + 0x0c) = 0x83;
	REG(UART) = 1;
	REG(UART + 0x04) = 0;
	REG(UART + 0x0c) = 3;
	REG(UART + 0x08) = 7;
	if (!(REG(HPTIMER + 4) & 1)) {
		REG(HPTIMER + 0x14) = 0xffffffff;
		REG(HPTIMER + 0x18) = 0xffffffff;
		REG(HPTIMER + 4) = 1;
	}
	uint64_t freq = 24000000;
	__asm__ volatile("msr cntfrq_el0, %0\nisb" :: "r"(freq) : "memory");
	text("\r\nPRE-DDR USB-A power probe; no USB transfers\r\n");
	REG(CRU + 0x840) = 1U << 30; /* PCLK_GPIO1 */
	hex("GPIO1 external before=", REG(GPIO1 + 0x70));
	hex("GPIO1 direction low before=", REG(GPIO1 + 0x08));
	hex("GPIO1 direction high before=", REG(GPIO1 + 0x0c));
	hex("PMU power status=", REG(PMU + 0x8180));
	hex("USB clock gates 42=", REG(CRU + 0x8a8));

	/* Board DTS: enable shared 5 V and downstream USB-A supply, high. */
	REG(GPIO1 + 0x00) = (1U << 23) | (1U << 7);
	REG(GPIO1 + 0x04) = (1U << 29) | (1U << 13);
	REG(BUS_IOC + 0x24) = 0xf0000000; /* GPIO1_A7 */
	REG(BUS_IOC + 0x3c) = 0x00f00000; /* GPIO1_D5 */
	REG(GPIO1 + 0x08) = (1U << 23) | (1U << 7);
	REG(GPIO1 + 0x0c) = (1U << 29) | (1U << 13);
	__asm__ volatile("dsb sy" ::: "memory");
	hex("GPIO1 external after=", REG(GPIO1 + 0x70));
	hex("GPIO1 direction low after=", REG(GPIO1 + 0x08));
	hex("GPIO1 direction high after=", REG(GPIO1 + 0x0c));
	/* Only touch the controller when its USB power domain reports on. */
	if (!(REG(PMU + 0x8180) & (1U << 27))) {
		hex("DWC3 GSNPSID=", REG(0xfc40c120UL));
		hex("xHCI capability=", REG(0xfc400000UL));
		hex("xHCI HCSPARAMS1=", REG(0xfc400004UL));
#ifdef XHCI_TEST
		xhci_probe();
#endif
	} else {
		text("USB power domain is off; skip controller access\r\n");
	}
	text("USB-A supply requested; waiting approximately 10 seconds\r\n");
	uint64_t start = ticks();
	/* Also bound the loop in case the counter is not advancing. */
	for (unsigned i = 0; i < 500000000U; ++i)
		if (ticks() - start >= 240000000ULL)
			break;
	text("resetting to Mask ROM\r\n");
	REG(0xfd588080UL) = 0xef08a53c;
	REG(0xfd58a004UL) = 0xffff0000;
	REG(0xfd7c0c08UL) = 0xfdb9;
	for (;;) __asm__ volatile("wfe");
}
#endif
