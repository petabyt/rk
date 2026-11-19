#include <stdint.h>
#include <main.h>

static void wr(uintptr_t addr, uint32_t value)
{
	debug("SGRF write ", addr);
	*(volatile uint32_t *)addr = value;
}

static uint32_t rd(uintptr_t addr)
{
	debug("SGRF read  ", addr);
	return *(volatile uint32_t *)addr;
}

/* Instrumented copy of src/rk3588/sgrf.c, only linked into this experiment. */
void rk3588_sgrf_init(void)
{
	puts("PRE-DDR: narrow SYSMEM firewall region 0 to first 4 KiB");
	wr(0xfe038000, 0);
	__asm__ volatile("dsb sy\nisb" ::: "memory");
	return;
	puts("PRE-DDR: testing BUS_SGRF subset, skipping DDR/DSU firewalls");
	wr(0xfd586038, 0x1f0011);
	wr(0xfd58603c, 0xffffffff);
	wr(0xfd586040, 0x03ff03ff);
	wr(0xfd586250, 0xffff2000);
	wr(0xfd586254, 0xffff0060);
	wr(0xfd5862a0, 0xffff0fbf);
	wr(0xfd5862a4, 0xffff03ff);
	for (int i = 0; i < 43; ++i) {
		if (i == 4 || i == 5 || i == 24 || i == 25) continue;
		wr(0xfd586240 + 4 * i, 0xffff0000);
	}
	wr(0xfd586034, 0x180018);
	wr(0xfd586044, 0x11111111);
	wr(0xfd586048, 0x11111111);
	wr(0xfd58604c, 0x110011);
	wr(0xfd586008, 0x0c000c00);
	__asm__ volatile("dsb sy\nisb" ::: "memory");
	puts("PRE-DDR: BUS_SGRF subset completed");
	return;
	wr(0xfe0300f0, rd(0xfe0300f0) & 0xffff0001);
	wr(0xfe0100f0, rd(0xfe0100f0) & 0xffff0001);
	wr(0xfe0100f4, rd(0xfe0100f4) & 0xffff0001);
	wr(0xfe0100f8, rd(0xfe0100f8) & 0xffff0001);
	wr(0xfe0100fc, rd(0xfe0100fc) & 0xffff0001);
	wr(0xfe0380f0, rd(0xfe0380f0) & 0xffff0001);
	wr(0xfe030044, 0xffff);
	wr(0xfe030078, 0);
	wr(0xfe0300d0, 0xffff0000);
	wr(0xfe030044, 0xffffffff);
	wr(0xfe030078, 0xffffffff);
	wr(0xfe0300d0, 0xffffffff);
	wr(0xfe03808c, 0xff);
	wr(0xfe0380d8, 0xff);
	wr(0xfe0380e4, 0);
	wr(0xfe038044, 0xff00ff);
	wr(0xfe0380d8, 0xff00ff);
	wr(0xfe0380e4, 0xff00ff);
	wr(0xfe010040, 0xffffffff);
	wr(0xfe010044, 0);
	__asm__ volatile("dsb sy\nisb" ::: "memory");
	wr(0xfe010000, 0);
	wr(0xfe0100f0, rd(0xfe0100f0) | 1);
	wr(0xfe0100f4, rd(0xfe0100f4) | 1);
	wr(0xfe0100f8, rd(0xfe0100f8) | 1);
	wr(0xfe0100fc, rd(0xfe0100fc) | 1);
	wr(0xfe030000, 0);
	wr(0xfe0300f0, rd(0xfe0300f0) | 1);
	wr(0xfe038000, 0);
	wr(0xfe03801c, 0xff00f0);
	wr(0xfe0380f0, rd(0xfe0380f0) | 0x81);
	wr(0xfd586038, 0x1f0011);
	wr(0xfd58603c, 0xffffffff);
	wr(0xfd586040, 0x3ff03ff);
	wr(0xfd586250, 0xffff2000);
	wr(0xfd586254, 0xffff0060);
	wr(0xfd5862a0, 0xffff0fbf);
	wr(0xfd5862a4, 0xffff03ff);
	for (int i = 0; i < 43; ++i) {
		if (i == 4 || i == 5 || i == 24 || i == 25) continue;
		wr(0xfd586240 + 4 * i, 0xffff0000);
	}
	wr(0xfd582000, 0x180010);
	wr(0xfd582004, 0xefbe6020);
	wr(0xfd582008, 0x1f900c0);
	wr(0xfd586034, 0x180018);
	wr(0xfd586044, 0x11111111);
	wr(0xfd586048, 0x11111111);
	wr(0xfd58604c, 0x110011);
	wr(0xfd7c0c10, 0xffdf);
	wr(0xfd586008, 0xc000c00);
	wr(0xfd58a004, 0xffffffff);
	wr(0xfd582000, 0x70007);
	wr(0xfd58a01c, 0x30003000);
	wr(0xfd582038, 0x200020);
	wr(0xfd5f0000, 0xf00020);
	wr(0xfd5f8040, 0xffff0000);
	wr(0xfd5f8058, 0xffff0000);
	wr(0xfd5f805c, 0xffff0000);
	wr(0xfe0380a8, rd(0xfe0380a8) | 0xffff0000);
	wr(0xfe0300a8, rd(0xfe0300a8) | 0xffff0000);
	puts("SGRF completed");
}
