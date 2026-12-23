#include <stddef.h>
#include <stdint.h>
#include "mmc.h"
#include "main.h"

static const _Bool verbose = 1;

struct __attribute__((packed)) Sdhci {
	uint32_t saddr;
	uint16_t blksiz;
	uint16_t blkcnt;
	uint32_t arg;
	uint16_t transmod;
	uint16_t cmd;
	uint32_t resp0;
	uint32_t resp1;
	uint32_t resp2;
	uint32_t resp3;
	uint32_t buffer;
	uint32_t prests;
	uint8_t hostctrl1;
	uint8_t pwrctrl;
	uint8_t blkgapctrl;
	uint8_t reserved_2b;
	uint16_t clkctrl;
	uint8_t timeout;
	uint8_t swrst;
	uint16_t norintsts;
	uint16_t errintsts;
	uint16_t norintstsena;
	uint16_t errintstsena;
	uint16_t norintsige;
	uint16_t errintsige;
	uint16_t acmderrsts;
	uint16_t hostctrl2;
	uint64_t cap;
	uint8_t reserved_48[8];
	uint16_t feacmd;
	uint16_t feerrint;
	uint16_t admaersts;
	uint32_t admaaddr;
	uint8_t reserved_5a[6];
	uint16_t pvalinit;
	uint16_t pvalds;
	uint16_t pvahs;
	uint16_t pvalsdri2;
	uint16_t pvalsdr25;
	uint16_t pvalsdr50;
	uint16_t pvalsdr104;
	uint16_t pvalddr50;
	uint32_t boottimeout;
	uint16_t pvalhs400;
	uint8_t reserved_76[2];
	uint16_t vendor;
	uint8_t reserved_7a[0x82];
	uint16_t slotintsts;
	uint16_t version;
	uint8_t reserved_100[0x100];
	uint32_t cqver;
	uint32_t cqcap;
	uint32_t cqcfg;
	uint32_t cqctrl;
	uint32_t cqintsts;
	uint32_t cqintstsen;
	uint32_t cqintsigen;
};
_Static_assert(offsetof(struct Sdhci, admaaddr) == 0x56, "admaaddr offset");
_Static_assert(offsetof(struct Sdhci, version) == 0xfe, "version offset");
_Static_assert(offsetof(struct Sdhci, cqver) == 0x200, "cqver offset");

static _Bool sdhci_is_connected(volatile struct Sdhci *regs) {
	return (regs->prests & (1 << 0x12)) != 0;
}

static _Bool sdhci_check_err(volatile struct Sdhci *mmc) {
	uint32_t sts = mmc->errintsts;
	if (sts & (1 << 0x0c)) return puts("TargetRespErr"), 1;
	if (sts & (1 << 9))    return puts("ADMAErr"), 1;
	if (sts & (1 << 8))    return puts("AutoCMDErr"), 1;
	if (sts & (1 << 7))    return puts("CurrentLimitErr"), 1;
	if (sts & (1 << 6))    return puts("DataEndBitErr"), 1;
	if (sts & (1 << 5))    return puts("DataCRCErr"), 1;
	if (sts & (1 << 4))    return puts("DataTimeoutErr"), 1;
	if (sts & (1 << 3))    return puts("CmdIndexErr"), 1;
	if (sts & (1 << 2))    return puts("CmdEndBitErr"), 1;
	if (sts & (1 << 1))    return puts("CmdCRCErr"), 1;
	if (sts & (1 << 0))    return puts("CmdTimeoutErr"), 1;
	return 0;
}

int sdhci_cmd(uintptr_t base_addr, int cmd, int arg, void *buffer, unsigned int n_bytes, _Bool in) {
	volatile struct Sdhci *mmc = (volatile struct Sdhci *)base_addr;
	uint32_t mask = (1 << 0) | (1 << 1);

	if (verbose && sdhci_check_err(mmc)) {
		debug("Err before cmd even started", 0);
		return 0;
	}

	for (int i = 0x10000; i != 0; i--) {
		if ((mmc->prests & mask) == 0) break;
		if (i == 1) {
			debug("timeout poll status bits: ", mmc->prests);
			return 0;
		}
	}

	if (!in) {
		mmc->blksiz = 0x200;
		mmc->blkcnt = (uint16_t)(n_bytes / 0x200);
	}
	uint16_t cmd_bits = (cmd << 12) | (1 << 3);
	if (in && n_bytes == 1) cmd_bits |= (1 << 1);
	if (buffer != NULL) cmd_bits |= (1 << 5);

	if (verbose) debug("Running command: ", cmd);
	if (verbose) debug("Command argument: ", arg);

	mmc->arg = arg;
	mmc->cmd = (uint16_t)cmd_bits;
	usleep(0x1000);
	if (sdhci_check_err(mmc)) return 0;

	mask = 1;
	for (int i = 0x10000; i != 0; i--) {
		if ((mmc->norintsts & mask) == 0) break;
		if (i == 1) {
			debug("cmd timeout", 0);
			sdhci_check_err(mmc);
			return 0;
		}
	}

	if (verbose) debug("Command complete: ", mmc->norintsts);
	if (buffer) {
		uint32_t bof = 0;
		if (!in) return 0;
		while (bof < n_bytes) {
			// wtf
			struct unaligned_word {
				uint32_t value;
			} __attribute__((packed));
			uint32_t value = mmc->buffer;
			struct unaligned_word *out = (void *)((uint8_t *)buffer + bof);
			out->value = value;
			bof += 4;
		}
	}
	mmc->norintsts = mmc->norintsts;
	return n_bytes;
}

int sdhci_init(uintptr_t base_addr) {
	volatile struct Sdhci *regs = (volatile struct Sdhci *)base_addr;
	if (verbose) debug("SDHCI version: ", regs->version);

	regs->swrst = 1;
	for (int i = 0x10000; i != 0; i--) {
		if ((regs->clkctrl & 1) == 0) break;
		if (i == 1) {
			debug("tmout sw reset", 0);
			return -1;
		}
	}

	regs->pwrctrl = 1;
	regs->timeout = 0x0e;
	regs->clkctrl = 0;
	usleep(0x10000);
	regs->clkctrl = 1;
	for (int i = 0x10000; i != 0; i--) {
		if ((regs->clkctrl & (1 << 1)) != 0) break;
		if (i == 1) {
			debug("tmout poll clock stable", regs->clkctrl);
			return -1;
		}
	}

	regs->norintstsena = (uint16_t)0xff0003;
	sdhci_cmd(base_addr, 0, 0, NULL, 0, 0);
	sdhci_cmd(base_addr, CMD_SEND_OP_COND, 0x40ff8000, (uint8_t[]){0}, 1, 1);
	return 0;	
}

int sdhci_op(uintptr_t base_addr, void *buffer, unsigned int n_bytes, _Bool in) {
	return -1;
}
