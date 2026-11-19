#include <stdint.h>
#include <stddef.h>
#include <main.h>
#include <rk3588.h>
#include "../font.h"

/* This is the post-DDR SRAM DMA test, not the pre-DDR experiment. */
#define FB_BASE 0xff0d0000UL
#define FB_SIZE 65536
#define GUARD_SIZE 256
#define REG(base, off) (*(volatile uint32_t *)((uintptr_t)(base) + (uintptr_t)(off)))
#define UART_BASE 0xfeb50000UL

#ifdef RGB565_TEXT
typedef uint16_t fb_pixel;
#define TEXT_FB_WIDTH 224U
#define TEXT_FB_HEIGHT 140U
#define TEXT_WHITE 0xffffU
#define GLYPH_SCALE 1U
#define TEXT_LEFT 20U
#define TEXT_TOP 28U
#define TEXT_COL_STEP 8U
#define TEXT_LINE_STEP 15U
#else
typedef uint8_t fb_pixel;
#define TEXT_FB_WIDTH 320U
#define TEXT_FB_HEIGHT 200U
#define TEXT_WHITE 255U
#define GLYPH_SCALE 2U
#define TEXT_LEFT 28U
#define TEXT_TOP 40U
#define TEXT_COL_STEP 12U
#define TEXT_LINE_STEP 22U
#endif
#define TEXT_FB_BYTES (TEXT_FB_WIDTH * TEXT_FB_HEIGHT * sizeof(fb_pixel))
#define TEXT_DSP_WIDTH 1600U
#define TEXT_DSP_HEIGHT 1000U
_Static_assert(TEXT_FB_BYTES <= FB_SIZE, "text framebuffer exceeds SRAM reservation");
_Static_assert(TEXT_FB_WIDTH * sizeof(fb_pixel) % 4 == 0, "stride must be word-aligned");

#ifdef BPP08_SWATCHES
static const uint32_t bpp08_swatches[] = {
	0x00000000, 0xff000000, 0xc0000000, 0xffffffff,
	0xff808080, 0xe0080200, 0xffff0000, 0xff00ff00, 0xff0000ff,
};
#define SWATCH_COUNT (sizeof(bpp08_swatches) / sizeof(bpp08_swatches[0]))
#endif

#ifdef BPP08_COLOR_ACCENTS
/* Candidate color words; channel order is not yet confirmed on the panel. */
static const uint32_t bpp08_accents[] = {0xffff0000, 0xff00ff00, 0xff0000ff};
#endif

#ifdef BPP08_FLAT_LUT
static void bpp08_flat_lut(uint32_t word)
{
	debug("BPP08 uniform palette=", word);
	for (unsigned i = 0; i < 256; ++i)
		REG(VOP, 0x6000 + i * 4) = word;
	__asm__ volatile("dsb sy" ::: "memory");
}
#endif

void ddr_shim(void);

void *memcpy(void *dest, const void *src, size_t len)
{
	unsigned char *d = dest;
	const unsigned char *s = src;
	while (len--) *d++ = *s++;
	return dest;
}

void *memset(void *dest, int value, size_t len)
{
	unsigned char *d = dest;
	while (len--) *d++ = (unsigned char)value;
	return dest;
}

int putchar(int c)
{
	for (unsigned i = 0; i < 100000; ++i) {
		if (REG(UART_BASE, 0x14) & 0x20) {
			REG(UART_BASE, 0) = (uint32_t)c;
			break;
		}
	}
	return c;
}

int puts(const char *s)
{
	while (*s) putchar(*s++);
	putchar('\r'); putchar('\n');
	return 0;
}

void debug(const char *s, uint64_t v)
{
	static const char hex[] = "0123456789abcdef";
	while (*s) putchar(*s++);
	for (int i = 60; i >= 0; i -= 4) putchar(hex[(v >> i) & 15]);
	putchar('\r'); putchar('\n');
}

void usleep(unsigned int us)
{
	uint64_t start, now, freq;
	__asm__ volatile("mrs %0, cntpct_el0" : "=r"(start));
	__asm__ volatile("mrs %0, cntfrq_el0" : "=r"(freq));
	uint64_t ticks = (freq / 1000000) * us;
	for (uint32_t i = 0; i < 10000000; ++i) {
		__asm__ volatile("mrs %0, cntpct_el0" : "=r"(now));
		if (now - start >= ticks) break;
	}
}

void rk_clr_set_bits(volatile void *p, int hi, int lo, int value)
{
	uint32_t mask = ((1U << (hi - lo + 1)) - 1U) << lo;
	*(volatile uint32_t *)p = (mask << 16) | (((uint32_t)value << lo) & mask);
}

static void clean_range(uintptr_t begin, uintptr_t end)
{
	for (uintptr_t p = begin & ~(uintptr_t)63; p < end; p += 64)
		__asm__ volatile("dc cvac, %0" :: "r"(p) : "memory");
	__asm__ volatile("dsb sy" ::: "memory");
}

static void guards_init(void)
{
	volatile uint32_t *before = (void *)(FB_BASE - GUARD_SIZE);
	volatile uint32_t *after = (void *)(FB_BASE + FB_SIZE);
	for (unsigned i = 0; i < GUARD_SIZE / 4; ++i)
		before[i] = after[i] = 0x5aa55aa5;
}

static void guards_check(void)
{
	volatile uint32_t *before = (void *)(FB_BASE - GUARD_SIZE);
	volatile uint32_t *after = (void *)(FB_BASE + FB_SIZE);
	for (unsigned i = 0; i < GUARD_SIZE / 4; ++i) {
		if (before[i] != 0x5aa55aa5 || after[i] != 0x5aa55aa5) {
			puts("GUARD CORRUPTED");
			return;
		}
	}
	puts("guards OK (CPU view only)");
}

static void framebuffer_stats(void)
{
	volatile fb_pixel *fb = (void *)FB_BASE;
	unsigned nonzero = 0;
	for (unsigned i = 0; i < TEXT_FB_WIDTH * TEXT_FB_HEIGHT; ++i)
		nonzero += fb[i] != 0;
	debug("framebuffer nonzero pixels=", nonzero);
	debug("framebuffer first pixel=", fb[0]);
}

#ifdef JACK_TEST
static unsigned jack_initial = 2;
static unsigned jack_live = 2;

static unsigned jack_read(void)
{
	return (REG(GPIO1_START, 0x70) >> 13) & 1U;
}
#endif
#ifdef XHCI_FB_TEST
int xhci_fb_test(void);
static int usb_result = -2;
#endif
#ifdef VOP_RESET_TEST
static int vop_started = -1;
#endif
#ifdef FIREWALL_RESET_TEST
static uint32_t saved_sram_region = 0xffffffffU;
static int saved_sram_region_valid = -1;
#endif
#ifdef USB0_POWER_RESTORE_TEST
static uint32_t saved_gpio0_data = 0xffffffffU;
static uint32_t saved_gpio0_dir = 0xffffffffU;
static int saved_gpio0_valid = -1;
#endif
#ifdef CLOCK_RESTORE_TEST
static uint32_t saved_pll_mode = 0xffffffffU;
static uint32_t saved_vp2_clock = 0xffffffffU;
static int saved_clocks_valid = -1;
#endif

#ifdef BPP08_DENSE_TEXT
static void draw_dense_line(volatile fb_pixel *fb, unsigned y,
			    const char *str, fb_pixel ink, unsigned repeat)
{
	unsigned x = 4;
	const char *p = str;
	while (*p) {
		const struct Font *glyph = font;
		while (glyph->letter && glyph->letter != *p)
			++glyph;
		unsigned rightmost = 0;
		if (glyph->letter)
			for (unsigned row = 0; row < 7; ++row)
				for (unsigned col = rightmost + 1; col < 5; ++col)
					if (glyph->code[row][col] == '#') rightmost = col;

		/* Match demo/bmp.c: rightmost ink column + 3, or 5 for space. */
		unsigned advance = *p == ' ' ? 5 : rightmost + 3;
		if (x + advance > TEXT_FB_WIDTH - 4) break;
		if (glyph->letter && *p != ' ')
			for (unsigned row = 0; row < 7; ++row)
				for (unsigned col = 0; col <= rightmost; ++col)
					if (glyph->code[row][col] == '#')
						fb[(y + row) * TEXT_FB_WIDTH + x + col] = ink;

		x += advance;
		++p;
		if (repeat && !*p) p = str;
	}
}

static void draw_text(unsigned invert)
{
	volatile fb_pixel *fb = (void *)FB_BASE;
	fb_pixel ink = invert ? 0 : TEXT_WHITE;
	const char *status = usb_result == -2 ? "USB XHCI PRE DDR" :
		usb_result ? "CH340 DESCRIPTOR OK - RESET TO MASK ROM" : "USB TEST FAILED";
	const char *samples[] = {
		"ABCDEFGHIJKLMNOPQRSTUVWXYZ 0123456789 ",
		"The quick brown fox jumps over the lazy dog. ",
		"ill will | minimum | WWW MMM | 111 888 ",
		"RK3588 Genbook - SRAM framebuffer - 8 bpp ",
	};

	for (unsigned i = 0; i < TEXT_FB_WIDTH * TEXT_FB_HEIGHT; ++i)
		fb[i] = invert ? TEXT_WHITE : 0;
#ifdef BPP08_COLOR_ACCENTS
	draw_dense_line(fb, 4, "320x200 | 5x7 FONT AT 1x | 24 LINES | PALETTE 1", 1, 0);
	draw_dense_line(fb, 12, status, 2, 0);
	draw_dense_line(fb, 20, "PALETTE 3 | THE REST OF THE SAMPLE IS MONOCHROME", 3, 0);
	unsigned first_sample = 3;
#else
	draw_dense_line(fb, 4, "320x200 | 5x7 FONT AT 1x | 24 LINES", ink, 0);
	draw_dense_line(fb, 12, status, ink, 0);
	unsigned first_sample = 2;
#endif
	for (unsigned line = first_sample; 4 + line * 8 + 7 <= TEXT_FB_HEIGHT - 4; ++line)
		draw_dense_line(fb, 4 + line * 8, samples[line % 4], ink, 1);
	clean_range(FB_BASE, FB_BASE + TEXT_FB_BYTES);
}
#else
static void draw_text(unsigned invert)
{
	volatile fb_pixel *fb = (void *)FB_BASE;
#ifdef XHCI_FB_TEST
	const char *lines[] = {
		"RK3588 GENBOOK",
		"SRAM FRAMEBUFFER",
		usb_result == -2 ? "BEFORE DDR TRAINING" : "USB XHCI PRE DDR",
		usb_result == -2 ?
#ifdef RGB565_TEXT
			"224 X 140  RGB565" :
#else
			"320 X 200  8 BPP" :
#endif
		usb_result < 0 ? "USB TEST RUNNING" :
			usb_result ? "USB DESCRIPTOR OK" : "USB TEST FAILED",
#ifdef RGB565_TEXT
		usb_result == -2 ? "VOP SCALED TEXT" : "RESET TO MASK ROM"
#else
		usb_result == -2 ? "VOP SCALE 5X" : "RESET TO MASK ROM"
#endif
	};
#elif defined(JACK_TEST)
	const char *lines[] = {
		"HEADPHONE JACK TEST",
		jack_initial ? "INITIAL GPIO HIGH" : "INITIAL GPIO LOW",
		jack_live ? "LIVE GPIO HIGH" : "LIVE GPIO LOW",
		"INSERT OR REMOVE PLUG",
		"PRE DDR  RESET SOON"
	};
#else
	const char *lines[] = {
		"RK3588 GENBOOK",
		"SRAM FRAMEBUFFER",
		"BEFORE DDR TRAINING",
		"320 X 200  8 BPP",
		"VOP SCALE 5X"
	};
#endif
	for (unsigned i = 0; i < TEXT_FB_WIDTH * TEXT_FB_HEIGHT; ++i)
		fb[i] = invert ? TEXT_WHITE : 0;
	for (unsigned line = 0; line < sizeof(lines) / sizeof(lines[0]); ++line) {
		for (unsigned col = 0; lines[line][col]; ++col) {
			const struct Font *glyph = font;
			while (glyph->letter && glyph->letter != lines[line][col])
				++glyph;
			if (!glyph->letter) continue;
			for (unsigned y = 0; y < 7; ++y)
				for (unsigned x = 0; x < 5; ++x)
					if (glyph->code[y][x] == '#') {
						unsigned px = TEXT_LEFT + col * TEXT_COL_STEP + x * GLYPH_SCALE;
						unsigned py = TEXT_TOP + line * TEXT_LINE_STEP + y * GLYPH_SCALE;
						for (unsigned dy = 0; dy < GLYPH_SCALE; ++dy)
							for (unsigned dx = 0; dx < GLYPH_SCALE; ++dx)
								fb[(py + dy) * TEXT_FB_WIDTH + px + dx] = invert ? 0 : TEXT_WHITE;
					}
		}
	}
#ifdef BPP08_SWATCHES
	/* Fixed left-to-right swatches, then vertical and horizontal pixel rulers. */
	for (unsigned y = 152; y < 176; ++y)
		for (unsigned x = 0; x < SWATCH_COUNT * 32; ++x)
			fb[y * TEXT_FB_WIDTH + 16 + x] = x / 32;
	for (unsigned y = 180; y < 196; ++y)
		for (unsigned x = 0; x < 288; ++x)
			fb[y * TEXT_FB_WIDTH + 16 + x] = ((x < 144 ? x : y) & 1) ? 255 : 0;
#endif
	clean_range(FB_BASE, FB_BASE + TEXT_FB_BYTES);
}
#endif

static void select_text(void)
{
#ifdef RGB565_TEXT
	puts("RGB565 224x140 text; nearest-neighbor VOP scale; palette disabled");
#else
	puts("BPP08 320x200 text; 5x nearest-neighbor VOP scale");
#endif
	draw_text(0);
	clean_range(FB_BASE - GUARD_SIZE, FB_BASE + FB_SIZE + GUARD_SIZE);
	REG(VOP, 0x1c10) = 0;
	uint32_t lutsel = REG(VOP, 0x58);
#ifdef RGB565_TEXT
	REG(VOP, 0x58) = lutsel & ~(1U << 4);
#else
#ifdef BPP08_LUT_PRELOAD
	/* Select ESmart2, but keep lookup disabled while writing the table. */
	lutsel = (lutsel & ~(0xfU << 4)) | (2U << 5);
	REG(VOP, 0x58) = lutsel;
#ifdef BPP08_FLAT_LUT
	bpp08_flat_lut(0xffffffff);
#else
	puts("BPP08 preload: index 0 = 0x01000000, index 255 = 0xffffffff");
	for (unsigned i = 0; i < 256; ++i) {
		uint32_t word = i ? 0xffffffff : 0x01000000;
#ifdef BPP08_COLOR_ACCENTS
		if (i >= 1 && i <= sizeof(bpp08_accents) / sizeof(bpp08_accents[0]))
			word = bpp08_accents[i - 1];
#endif
		REG(VOP, 0x6000 + i * 4) = word;
	}
#ifdef BPP08_COLOR_ACCENTS
	puts("BPP08 accent palette: indices 1/2/3 = ffff0000/ff00ff00/ff0000ff");
#endif
	__asm__ volatile("dsb sy" ::: "memory");
#endif
	REG(VOP, 0x58) = lutsel | (1U << 4);
#else
	REG(VOP, 0x58) = (lutsel & ~(7U << 5)) | (2U << 5) | (1U << 4);
#ifdef BPP08_FLAT_LUT
	bpp08_flat_lut(0x01000000);
#else
#ifdef BPP08_ZERO_BLACK
#ifdef BPP08_SWATCHES
	puts("BPP08 palette diagnostic: nine swatches and one-pixel rulers");
#else
	puts("BPP08 palette test: index 0 = 0x00000000, index 255 = 0xffffffff");
#endif
	/* Clear every possible color field; do not assume an alpha layout. */
	const uint32_t black = 0;
#else
	const uint32_t black = 0x01000000;
#endif
	for (unsigned i = 0; i < 256; ++i)
#ifdef BPP08_SWATCHES
		REG(VOP, 0x6000 + i * 4) = i < SWATCH_COUNT ? bpp08_swatches[i] : (i ? 0xffffffff : black);
#else
		REG(VOP, 0x6000 + i * 4) = i ? 0xffffffff : black;
#endif
#endif
#endif
#endif
	REG(VOP, 0x1c04) = 0xd0c0;
	REG(VOP, 0x1c1c) = TEXT_FB_WIDTH * sizeof(fb_pixel) / 4;
	REG(VOP, 0x1c20) = ((TEXT_FB_HEIGHT - 1) << 16) | (TEXT_FB_WIDTH - 1);
	REG(VOP, 0x1c24) = ((TEXT_DSP_HEIGHT - 1) << 16) | (TEXT_DSP_WIDTH - 1);
	REG(VOP, 0x1c28) = (40U << 16) | 160U;
	REG(VOP, 0x1c30) = 0x11; /* YRGB horizontal and vertical scale up, nearest */
	REG(VOP, 0x1c34) = ((((TEXT_FB_HEIGHT - 1) << 16) / (TEXT_DSP_HEIGHT - 1)) << 16)
		| (((TEXT_FB_WIDTH - 1) << 16) / (TEXT_DSP_WIDTH - 1));
	REG(VOP, 0x1c14) = FB_BASE;
#ifdef RGB565_TEXT
	REG(VOP, 0x1c00) = 4; /* BT709 mode as before, with window LUT and CSC disabled */
	REG(VOP, 0x1c10) = (0x02U << 1) | 1;
#else
	REG(VOP, 0x1c00) = 4 | (1U << 4);
	REG(VOP, 0x1c10) = (0x10U << 1) | 1;
#endif
	vop2_start_video(VOP);
#ifdef BPP08_SWATCHES
	debug("BPP08 LUT selection=", REG(VOP, 0x58));
	debug("BPP08 ESmart2 control0=", REG(VOP, 0x1c00));
	for (unsigned i = 0; i < SWATCH_COUNT; ++i)
		debug("BPP08 LUT readback=", REG(VOP, 0x6000 + i * 4));
	debug("BPP08 LUT index 255 readback=", REG(VOP, 0x63fc));
#endif
}

#ifdef BPP08_SCALE_CONTROL
static void bpp08_set_scale(unsigned scaled)
{
	unsigned width = scaled ? TEXT_DSP_WIDTH : TEXT_FB_WIDTH;
	unsigned height = scaled ? TEXT_DSP_HEIGHT : TEXT_FB_HEIGHT;
	debug("BPP08 scale control output width=", width);
	REG(VOP, 0x1c24) = ((height - 1) << 16) | (width - 1);
	REG(VOP, 0x1c28) = (((1080 - height) / 2) << 16) | ((1920 - width) / 2);
	REG(VOP, 0x1c30) = scaled ? 0x11 : 0;
	/* Leave the factors programmed; they are unused with scaling disabled. */
	REG(VOP, 0) = 0x48004;
	__asm__ volatile("dsb sy" ::: "memory");
}
#endif

#ifdef ARGB_BASELINE
void config_smart_layer(uintptr_t, uintptr_t, uint32_t, uint32_t);
static void select_argb(void)
{
#ifdef BG_TEST
	puts("VOP2 solid white background; framebuffer layer disabled");
	REG(VOP, 0x1c10) = 0;
	REG(VOP, 0xe2c) = 0x3fffffff;
	vop2_start_video(VOP);
#else
	volatile uint32_t *fb = (void *)FB_BASE;
	puts("ARGB8888 128x96 checkerboard over white VOP background");
	for (unsigned y = 0; y < 96; ++y)
		for (unsigned x = 0; x < 128; ++x)
			fb[y * 128 + x] = ((x / 16 + y / 12) & 1) ? 0xffffffff : 0xff000000;
	clean_range(FB_BASE - GUARD_SIZE, FB_BASE + FB_SIZE + GUARD_SIZE);
	REG(VOP, 0xe2c) = 0x3fffffff;
#ifdef PRE_DDR
	puts("select AXI0 before enabling ESmart2");
	REG(VOP, 0x1c08) &= ~2U;
#endif
	config_smart_layer(VOP, FB_BASE, 128, 96);
	REG(VOP, 0x1c28) = (492U << 16) | 896U;
	vop2_start_video(VOP);
#endif
}
#endif

void demo_main(void)
{
#ifdef PRE_DDR
	uintptr_t sp;
	__asm__ volatile("mov %0, sp" : "=r"(sp));
	/* UART2 M0 TX on GPIO0_B5, divisor 1 at the assumed 24 MHz clock. */
	REG(0xfd5f4000UL, 0) = 0x00f00080;
	REG(0xfd5f800cUL, 0) = 0x00f000a0;
	REG(UART_BASE, 0x0c) = 0x03;
	REG(UART_BASE, 0x04) = 0;
	REG(UART_BASE, 0x0c) = 0x83;
	REG(UART_BASE, 0x00) = 1;
	REG(UART_BASE, 0x04) = 0;
	REG(UART_BASE, 0x0c) = 0x03;
	REG(UART_BASE, 0x08) = 0x07;
	puts("SRAM-FB PRE-DDR stage; DDR training has NOT run");
	debug("incoming stack=", sp);
	uint64_t counter_frequency, counter_value;
	__asm__ volatile("mrs %0, cntfrq_el0" : "=r"(counter_frequency));
	__asm__ volatile("mrs %0, cntpct_el0" : "=r"(counter_value));
	debug("CNTFRQ_EL0=", counter_frequency);
	debug("CNTPCT_EL0=", counter_value);
	puts("initialize RK3588 HPTIMER and 24 MHz architectural counter");
	if (!(REG(HPTIMER, 0x04) & 1)) {
		REG(HPTIMER, 0x14) = 0xffffffff;
		REG(HPTIMER, 0x18) = 0xffffffff;
		REG(HPTIMER, 0x04) = 1;
	}
	counter_frequency = 24000000;
	__asm__ volatile("msr cntfrq_el0, %0\nisb" :: "r"(counter_frequency) : "memory");
	uint64_t counter_start, counter_end;
	__asm__ volatile("mrs %0, cntpct_el0" : "=r"(counter_start));
	for (unsigned i = 0; i < 10000; ++i) __asm__ volatile("nop");
	__asm__ volatile("mrs %0, cntpct_el0" : "=r"(counter_end));
	debug("counter delta=", counter_end - counter_start);
	if (counter_end == counter_start) {
		puts("counter not running; aborting before display");
		goto reset;
	}
#ifdef JACK_TEST
	/* PCLK_GPIO1 on CRU gate 16 bit 14; GPIO1_B5 is pin 13. */
	REG(CRU, 0x840) = 1U << (16 + 14);
	REG(GPIO1_START, 0x08) = 1U << (16 + 13); /* input before mux */
	REG(BUS_IOC, 0x2c) = 0x00f00000; /* GPIO1_B5 function 0 */
	__asm__ volatile("dsb sy" ::: "memory");
	jack_initial = jack_read();
	jack_live = jack_initial;
	debug("jack early raw GPIO1_B5=", jack_initial);
#endif
	/* This only excludes an obvious collision, not unknown ROM workspace. */
	if (sp >= FB_BASE - GUARD_SIZE - 16384 &&
	    sp < FB_BASE + FB_SIZE + GUARD_SIZE + 16384) {
		puts("stack too close to framebuffer; aborting test");
		goto reset_delay;
	}
#else
	puts("SRAM-FB post-DDR stage; UART inherited from ROM/DDR");
#endif
	debug("framebuffer=", FB_BASE);
#ifdef PRE_DDR
	puts("enable GPIO4 and PWM1 clocks; select 24 MHz PWM source");
	/* Linux RK3588 clock tree: PMU CLKGATE_CON5 bits 0, 4, 5
	 * gate PCLK_PMU0_ROOT, PCLK_PMU0IOC and PCLK_GPIO0. */
	debug("PMU GPIO0 clocks before=", REG(0xfd7f0814UL, 0));
	REG(0xfd7f0814UL, 0) = (0x31U << 16);
	debug("PMU GPIO0 clocks after=", REG(0xfd7f0814UL, 0));
	/* Linux RK3588 CRU: PWM6 is channel 2 of PWM1. Gate bits are 1=off. */
	REG(CRU, 0x844) = 1U << (16 + 4); /* PCLK_GPIO4 */
	REG(CRU, 0x83c) = (3U << (16 + 3)); /* PCLK_PWM1 and CLK_PWM1 */
	REG(CRU, 0x3ec) = (3U << (16 + 12)) | (2U << 12);
	debug("PWM1 reset before=", REG(CRU, 0xa3c));
	REG(CRU, 0xa3c) = (3U << (16 + 3)); /* deassert PWM1 resets */
	debug("PWM1 reset after=", REG(CRU, 0xa3c));
	/* Explicit GPIO mux for panel power and backlight enable. */
	REG(0xfd5f4000UL, 0x08) = 0x000f0000; /* GPIO0_C4 */
	REG(BUS_IOC, 0x80) = 0xf0000000; /* GPIO4_A3 */
#endif
	puts("board GPIO/PWM");
#ifdef USB0_POWER_RESTORE_TEST
	saved_gpio0_data = REG(GPIO0_START, 0);
	saved_gpio0_dir = REG(GPIO0_START, 8);
	saved_gpio0_valid = 1;
	debug("incoming GPIO0 data=", saved_gpio0_data);
	debug("incoming GPIO0 direction=", saved_gpio0_dir);
#endif
#ifdef PRE_DDR
	static const char backlight_message[] = "diagnostic: drive backlight PWM pin GPIO4_C1 high";
	debug("backlight message first byte before board=", *(volatile const uint8_t *)backlight_message);
#endif
#ifdef USB0_POWER_UNTOUCHED_TEST
	/* Match Genbook board setup, except do not drive Type-C VBUS enable. */
	gpio_set_dir(0, RK_PIN_C4, 1); gpio_set_pin(0, RK_PIN_C4, 1);
	gpio_set_dir(4, RK_PIN_A3, 1); gpio_set_pin(4, RK_PIN_A3, 1);
	gpio_set_dir(1, RK_PIN_D5, 1); gpio_set_pin(1, RK_PIN_D5, 1);
	gpio_set_dir(1, RK_PIN_A7, 1); gpio_set_pin(1, RK_PIN_A7, 1);
	REG(BUS_IOC, 0x90) = 0x00f000b0;
	pwm_setup_continuous(6, 0x400, 0x100);
	puts("Leave GPIO0_A0 Type-C VBUS enable untouched");
#else
	ddr_shim();
#endif
#ifdef PRE_DDR
	/* Assert GPIO0_C4 panel power explicitly, independent of helper state. */
	REG(GPIO0_START, 4) = (1U << 20) | (1U << 4);
	REG(GPIO0_START, 12) = (1U << 20) | (1U << 4);
	__asm__ volatile("dsb sy" ::: "memory");
	debug("GPIO0 C4 data immediately after drive=", REG(GPIO0_START, 4));
	debug("GPIO0 C4 direction immediately after drive=", REG(GPIO0_START, 12));
	debug("backlight message first byte after board=", *(volatile const uint8_t *)backlight_message);
	puts(backlight_message);
	REG(BUS_IOC, 0x90) = 0x00f00000;
	gpio_set_dir(4, RK_PIN_C1, 1);
	gpio_set_pin(4, RK_PIN_C1, 1);
	debug("GPIO4 data high=", REG(GPIO4_START, 4));
	debug("GPIO4 direction high=", REG(GPIO4_START, 12));
	debug("GPIO4A mux=", REG(BUS_IOC, 0x80));
	debug("GPIO4C mux=", REG(BUS_IOC, 0x90));
	debug("GPIO4 data low=", REG(GPIO4_START, 0));
	debug("GPIO4 direction low=", REG(GPIO4_START, 8));
	debug("PWM1 gate=", REG(CRU, 0x83c));
	debug("PWM1 source=", REG(CRU, 0x3ec));
	debug("PWM6 ctrl=", REG(PWM1, 0x2c));
	debug("PWM6 period=", REG(PWM1, 0x24));
	debug("PWM6 duty=", REG(PWM1, 0x28));
	debug("PWM6 counter 1=", REG(PWM1, 0x20));
	usleep(100);
	debug("PWM6 counter 2=", REG(PWM1, 0x20));
#endif
#if DISPLAY_RESET_STAGE == 1
	puts("Reset isolation: board GPIO/PWM only; no firewall or display controller setup");
	goto reset_delay;
#endif
#if DISPLAY_RESET_STAGE < 6
	puts("SGRF");
#ifdef FIREWALL_RESET_TEST
	saved_sram_region = REG(0xfe038000UL, 0);
	saved_sram_region_valid = 1;
	debug("original SYSMEM firewall region=", saved_sram_region);
#endif
	rk3588_sgrf_init();
#ifdef PRE_DDR
	debug("SYSMEM firewall control=", REG(0xfe038000UL, 0xf0));
	for (unsigned i = 0; i < 8; ++i)
		debug("SYSMEM firewall region=", REG(0xfe038000UL, 4 * i));
#endif
#endif
#if DISPLAY_RESET_STAGE == 5
	puts("Reset isolation: board GPIO/PWM and SRAM firewall; no power domain setup");
	goto reset_delay;
#endif
	puts("power domains");
#if DISPLAY_RESET_STAGE == 13
	uint32_t incoming_bisr[3];
	for (unsigned i = 0; i < 3; ++i) {
		incoming_bisr[i] = REG(PMU, 0x8204 + 4 * i) & 0xffff;
		debug("Incoming BISR control=", incoming_bisr[i]);
	}
#endif
	if (rk3588_init_power_domains()) {
		puts("power domain init failed; stopping before VOP");
		goto reset_delay;
	}
#if DISPLAY_RESET_STAGE == 2
	puts("Reset isolation: board GPIO/PWM, SRAM firewall and power domains; no VOP");
	goto reset_delay;
#elif DISPLAY_RESET_STAGE >= 6
	debug("Reset isolation: PMU checkpoint (no firewall or display setup)=", DISPLAY_RESET_STAGE);
#if DISPLAY_RESET_STAGE == 13
	puts("Restore incoming PMU BISR controls after approximately 10 seconds");
	for (unsigned i = 0; i < 1000; ++i) usleep(10000);
	for (unsigned i = 0; i < 3; ++i) {
		debug("Armed BISR control=", REG(PMU, 0x8204 + 4 * i) & 0xffff);
		REG(PMU, 0x8204 + 4 * i) = 0xffff0000U | incoming_bisr[i];
	}
	__asm__ volatile("dsb sy" ::: "memory");
	for (unsigned i = 0; i < 3; ++i)
		debug("Restored BISR control=", REG(PMU, 0x8204 + 4 * i) & 0xffff);
	goto reset;
#else
	goto reset_delay;
#endif
#endif
	guards_init();
	puts("VOP and clocks");
#ifdef CLOCK_RESTORE_TEST
	saved_pll_mode = REG(CRU, 0x280);
	saved_vp2_clock = REG(CRU, 0x4c0);
	saved_clocks_valid = 1;
	debug("incoming CRU PLL mode=", saved_pll_mode);
	debug("incoming CRU VP2 clock=", saved_vp2_clock);
#endif
	rk_clr_set_bits((void *)(PMU + 0x8150), 15, 0, 0);
	rk_clr_set_bits((void *)(CRU + 0x280), 15, 0, 0x155);
	rk_clr_set_bits((void *)(CRU + 0x4c0), 4, 0, 7);
	rk_clr_set_bits((void *)(CRU + 0x4c0), 6, 5, 2);
	vop2_init(VOP);
	rk_clr_set_bits((void *)(VO1_GRF + 4), 0, 0, 1);
	rk_clr_set_bits((void *)(VOP_GRF + 8), 4, 3, 1);
	puts("V0PLL");
	rk3588_setup_v0pll();
	vop2_config_edp1(VOP);
	vop2_setup_display(VOP);
#ifdef ARGB_BASELINE
	select_argb();
#else
	select_text();
#endif
#ifdef VOP_RESET_TEST
	vop_started = 1;
#endif
#if DISPLAY_RESET_STAGE == 3
	puts("Reset isolation: VOP configured; no eDP PHY or controller setup");
	goto reset_delay;
#endif
	puts("eDP PHY");
	debug("phy init rc=", (uint64_t)hdptx_phy_init(1));
	debug("phy configure rc=", (uint64_t)hdptx_phy_configure_edp(2, 0xa8c));
	puts("eDP controller");
	int rc = edp_init(EDP1);
	debug("edp_init rc=", (uint64_t)rc);
	if (!rc) debug("edp_enable rc=", (uint64_t)edp_enable(EDP1, 10, 2));
	debug("CRU VOP roots=", REG(CRU, 0x4b8));
	debug("CRU VP2 clock=", REG(CRU, 0x4c0));
	debug("CRU VOP gates52=", REG(CRU, 0x8d0));
	debug("CRU VOP gates53=", REG(CRU, 0x8d4));
	debug("CRU PLL mode=", REG(CRU, 0x280));
	debug("V0PLL con0=", REG(CRU, 0x160));
	debug("V0PLL con1=", REG(CRU, 0x164));
	debug("V0PLL status=", REG(CRU, 0x178));
	debug("VOP status2=", REG(VOP, 0x68));
	usleep(1000);
	debug("VOP status2 later=", REG(VOP, 0x68));
	debug("VOP sys0 raw irq=", REG(VOP, 0x8c));
	debug("VOP sys1 raw irq=", REG(VOP, 0x9c));
	debug("VOP VP2 raw irq=", REG(VOP, 0xcc));
	debug("ESmart2 control=", REG(VOP, 0x1c10));
	debug("ESmart2 address=", REG(VOP, 0x1c14));
	debug("ESmart2 stride=", REG(VOP, 0x1c1c));
	debug("ESmart2 AXI control=", REG(VOP, 0x1c08));
	debug("VOP MMU0 status=", REG(VOP, 0x7e04));
	debug("VOP MMU0 fault addr=", REG(VOP, 0x7e08));
	debug("VOP MMU0 raw irq=", REG(VOP, 0x7e18));
	debug("VOP MMU1 status=", REG(VOP, 0x7f04));
	debug("VOP MMU1 fault addr=", REG(VOP, 0x7f08));
	debug("VOP MMU1 raw irq=", REG(VOP, 0x7f18));
	guards_check();
	framebuffer_stats();
	debug("panel GPIO0 input=", REG(GPIO0_START, 0x70));
	debug("panel GPIO4 input=", REG(GPIO4_START, 0x70));
	debug("panel GPIO0 direction=", REG(GPIO0_START, 0x0c));
	debug("panel GPIO4 direction=", REG(GPIO4_START, 0x08));
#ifdef XHCI_FB_TEST
#ifdef SKIP_XHCI_TEST
	puts("Framebuffer active; no xHCI setup in this control");
#else
	puts("Framebuffer active; run USB xHCI descriptor test");
#endif
	puts("combined diagnostic: alternate panel twice before USB");
	for (unsigned i = 0; i < 2; ++i) {
		for (unsigned j = 0; j < 100; ++j) usleep(10000);
#if defined(BPP08_LUT_PRELOAD)
		draw_text((i + 1) & 1); /* Probe with different indices, without changing the table. */
#elif defined(BPP08_FLAT_LUT)
		bpp08_flat_lut(i ? 0x01000000 : 0xffffffff);
#else
		draw_text((i + 1) & 1);
#endif
	}
#ifdef SKIP_XHCI_TEST
	/* Keep the normal adapter startup delay without touching xHCI. */
	for (unsigned i = 0; i < 200; ++i) usleep(10000);
#else
	usb_result = xhci_fb_test() > 0;
#endif
	draw_text(0);
	guards_check();
	debug("VOP sys0 raw irq after USB=", REG(VOP, 0x8c));
	debug("VOP sys1 raw irq after USB=", REG(VOP, 0x9c));
#ifndef SKIP_XHCI_TEST
	debug("USB descriptor success=", usb_result);
#endif
	puts("combined result alternating for approximately 8 seconds");
	for (unsigned i = 0; i < 8; ++i) {
#if defined(BPP08_FLAT_LUT) && !defined(BPP08_LUT_PRELOAD)
#ifdef BPP08_SCALE_CONTROL
		if (!(i & 1)) {
			bpp08_set_scale((i / 2) & 1);
			bpp08_flat_lut(i < 4 ? 0x00000000 : 0xffffffff);
		}
#else
		static const uint32_t phases[] = {0x00000000, 0x01000000, 0xff000000, 0xffffffff};
		if (!(i & 1)) bpp08_flat_lut(phases[i / 2]);
#endif
#endif
		for (unsigned j = 0; j < 100; ++j) usleep(10000);
#if !defined(BPP08_FLAT_LUT) || defined(BPP08_LUT_PRELOAD)
		draw_text((i + 1) & 1);
#endif
	}
	goto reset;
#endif
#ifdef ARGB_BASELINE
	puts("baseline visible for approximately 10 seconds");
	for (unsigned second = 0; second < 10; ++second) {
		for (unsigned i = 0; i < 100; ++i) usleep(10000);
#if defined(PRE_DDR) && !defined(BG_TEST)
		if (second == 1) {
			debug("ESmart2 AXI control after frames=", REG(VOP, 0x1c08));
			debug("AXI0 raw irq after frames=", REG(VOP, 0x8c));
			debug("AXI1 raw irq after frames=", REG(VOP, 0x9c));
		}
		volatile uint32_t *fb = (void *)FB_BASE;
		for (unsigned i = 0; i < 128 * 96; ++i)
			fb[i] = (second & 1) ? 0xff000000 : 0xffffffff;
		clean_range(FB_BASE, FB_BASE + 128 * 96 * 4);
#endif
		debug("baseline second=", second + 1);
	}
#else
#ifdef JACK_TEST
	puts("jack live polling for approximately 10 seconds");
	for (unsigned i = 0; i < 100; ++i) {
		usleep(100000);
		unsigned value = jack_read();
		if (value != jack_live) {
			jack_live = value;
			debug("jack live raw GPIO1_B5=", value);
			draw_text(0);
		}
	}
#else
	puts("inverting framebuffer every second for 10 seconds");
	for (unsigned second = 0; second < 10; ++second) {
		for (unsigned i = 0; i < 100; ++i) usleep(10000);
		draw_text((second + 1) & 1);
	}
#endif
#endif
	goto reset;
reset_delay:
	puts("resetting to Mask ROM in approximately 10 seconds");
	for (unsigned i = 0; i < 1000; ++i) usleep(10000);
reset:
#ifdef VOP_RESET_TEST
	if (vop_started == 1) {
		puts("Quiesce ESmart2 framebuffer DMA before global reset");
		REG(VOP, 0x1c10) &= ~1U;
		REG(VOP, 0) = 0x48004;
		__asm__ volatile("dsb sy" ::: "memory");
		usleep(50000);
		debug("ESmart2 control before reset=", REG(VOP, 0x1c10));
	}
#endif
#ifdef FIREWALL_RESET_TEST
	if (saved_sram_region_valid == 1) {
		puts("Restore incoming SYSMEM firewall region before reset");
		REG(0xfe038000UL, 0) = saved_sram_region;
		__asm__ volatile("dsb sy\nisb" ::: "memory");
		debug("restored SYSMEM firewall region=", REG(0xfe038000UL, 0));
	}
#endif
#ifdef USB0_POWER_RESTORE_TEST
	if (saved_gpio0_valid == 1) {
		puts("Restore GPIO0_A0 Type-C 5V enable state before reset");
		REG(GPIO0_START, 0) = (1U << 16) | (saved_gpio0_data & 1);
		REG(GPIO0_START, 8) = (1U << 16) | (saved_gpio0_dir & 1);
		__asm__ volatile("dsb sy" ::: "memory");
		debug("restored GPIO0 data=", REG(GPIO0_START, 0));
		debug("restored GPIO0 direction=", REG(GPIO0_START, 8));
	}
#endif
#ifdef CLOCK_RESTORE_TEST
	if (saved_clocks_valid == 1) {
		puts("Restore incoming VP2 clock and PLL mode before reset");
		REG(CRU, 0x4c0) = 0xffff0000U | (saved_vp2_clock & 0xffff);
		REG(CRU, 0x280) = 0xffff0000U | (saved_pll_mode & 0xffff);
		__asm__ volatile("dsb sy\nisb" ::: "memory");
		debug("restored CRU PLL mode=", REG(CRU, 0x280));
		debug("restored CRU VP2 clock=", REG(CRU, 0x4c0));
	}
#endif
	puts("resetting to Mask ROM");
	usleep(10000);
	REG(0xfd588080UL, 0) = 0xef08a53c;
	REG(0xfd58a004UL, 0) = 0xffff0000;
#ifdef DISPLAY_RESET_STAGE
	/* Same flag, reset width and direct first global reset as the UART probe. */
	REG(CRU, 0xc08) = 0xfdb9;
	for (;;) __asm__ volatile("wfe");
#endif
#ifdef ATF_RESET_TEST
	__asm__ volatile("dsb sy" ::: "memory");
	debug("Mask ROM download flag before reset=", REG(0xfd588080UL, 0));
	debug("PMU1GRF reset width before reset=", REG(0xfd58a004UL, 0) & 0xffff);
	debug("CRU global reset routing (inherited)=", REG(CRU, 0xc10));
#endif
#if defined(ATF_RESET_TEST)
	puts("Mask ROM reset registers written; entering TF-A clock/reset sequence");
	usleep(10000);
#elif defined(XHCI_FB_TEST)
	puts("Mask ROM reset registers written; issuing global reset");
	/* Allow the UART to drain so this marker identifies the last step. */
	usleep(10000);
#endif
#ifdef ATF_RESET_TEST
	/* Match the clock preparation in RK3588 TF-A rockchip_soc_soft_reset().
	 * Do not call PSCI: this payload runs at EL3 before BL31 is installed.
	 * No UART or timer use after changing the clock sources.
	 */
	REG(CRU, 0x280) = 0x03ff0000;
	REG(0xfd810000UL, 0x280) = 0x00030000; /* BIGCORE0CRU */
	REG(0xfd810000UL, 0x300) = 0x60000000;
	REG(0xfd810000UL, 0x304) = 0x00600000;
	REG(0xfd812000UL, 0x280) = 0x00030000; /* BIGCORE1CRU */
	REG(0xfd812000UL, 0x300) = 0x60000000;
	REG(0xfd812000UL, 0x304) = 0x00600000;
	REG(0xfd818000UL, 0x280) = 0x00030000; /* DSUCRU */
	REG(0xfd818000UL, 0x318) = 0x30600000;
	REG(0xfd818000UL, 0x31c) = 0x30600000;
	REG(0xfd818000UL, 0x304) = 0x00010000;
	REG(0xfd7d8000UL, 0x280) = 0x00003000; /* BUSSCRU, literal from TF-A */
	__asm__ volatile("dsb sy\nisb" ::: "memory");
	REG(CRU, 0xc08) = 0xfdb9;
	for (;;) __asm__ volatile("wfi");
#elif defined(SECOND_GLOBAL_RESET_TEST)
	/* RK3588 TRM §2.17.3: second global reset preserves GRFs and GPIOs. */
	__asm__ volatile("dsb sy" ::: "memory");
	REG(CRU, 0xc0c) = 0xeca8;
#else
	REG(0xfd7c0c08UL, 0) = 0xfdb9;
#endif
#if defined(XHCI_FB_TEST) && !defined(ATF_RESET_TEST)
	puts("global reset write returned; CPU still executing");
#endif
	for (;;) __asm__ volatile("wfe");
}
