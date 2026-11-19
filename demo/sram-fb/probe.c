#include <stdint.h>

#define REG(addr) (*(volatile uint32_t *)(uintptr_t)(addr))
#define UART 0xfeb50000UL

/* Inherit the ROM's UART state; never spin indefinitely waiting for TX. */
static void mark(const char *s)
{
	while (*s) {
		for (unsigned i = 0; i < 100000; ++i) {
			if (REG(UART + 0x14) & 0x20) {
				REG(UART) = (unsigned char)*s;
				break;
			}
		}
		++s;
	}
}

void demo_main(void)
{
	/* U-Boot RK3588 UART2-M0 TX: GPIO0_B5 refers to BUS_IOC, function 10. */
	REG(0xfd5f4000UL) = 0x00f00080;
	REG(0xfd5f800cUL) = 0x00f000a0;
	/* DW UART, 8N1, divisor 1: 1.5 Mbaud if UART clock is 24 MHz. */
	REG(UART + 0x0c) = 0x03;
	REG(UART + 0x04) = 0;
	REG(UART + 0x0c) = 0x83;
	REG(UART + 0x00) = 1;
	REG(UART + 0x04) = 0;
	REG(UART + 0x0c) = 0x03;
	REG(UART + 0x08) = 0x07;
	mark("\r\nPRE-DDR UART2 M0 probe entered; resetting\r\n");
#if defined(RESET_ORDER_TEST) || defined(RESET_BASELINE_TEST)
	/* Start the same 24 MHz counter used by the framebuffer demo. */
	if (!(REG(0xfd8c8004UL) & 1)) {
		REG(0xfd8c8014UL) = 0xffffffff;
		REG(0xfd8c8018UL) = 0xffffffff;
		REG(0xfd8c8004UL) = 1;
	}
	uint64_t freq = 24000000, start, now;
	__asm__ volatile("msr cntfrq_el0, %0\nisb\nmrs %1, cntpct_el0"
			 : "+r"(freq), "=r"(start) :: "memory");
	for (unsigned i = 0; i < 500000000U; ++i) {
		__asm__ volatile("mrs %0, cntpct_el0" : "=r"(now));
		if (now - start >= 240000000ULL)
			break;
	}
#else
	/* Fixed bound; independent of the state of the architectural counter. */
	for (unsigned i = 0; i < 10000000; ++i)
		__asm__ volatile("nop");
#endif
#ifdef RESET_ORDER_TEST
	/* U-Boot's RK3588 reset-to-download reference clears SOC_CON1 first. */
	REG(0xfd58a004UL) = 0xffff0000;
	__asm__ volatile("dsb sy" ::: "memory");
	REG(0xfd588080UL) = 0xef08a53c;
	__asm__ volatile("dsb sy" ::: "memory");
	mark("SOC_CON1 cleared, download flag set; global reset\r\n");
#else
	REG(0xfd588080UL) = 0xef08a53c;
	REG(0xfd58a004UL) = 0xffff0000;
#endif
	REG(0xfd7c0c08UL) = 0xfdb9;
	for (;;) __asm__ volatile("wfe");
}
