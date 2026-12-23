#pragma once
#include <stdint.h>

enum MmcCommands {
	CMD_GO_IDLE_STATE        =  0,
	CMD_SEND_OP_COND         =  1,
	CMD_ALL_SEND_CID         =  2,
	CMD_SEND_RELATIVE_ADDR   =  3,
	CMD_SET_DSR              =  4,
	CMD_SELECT_CARD          =  7,
	CMD_SEND_IF_COND         =  8,
	CMD_SEND_CSD             =  9,
	CMD_SEND_CID             = 10,
	CMD_STOP_TRANSMISSION    = 12,
	CMD_SEND_STATUS          = 13,
	CMD_GO_INACTIVE_STATE    = 15,
	CMD_SET_BLOCKLEN         = 16,
	CMD_READ_SINGLE_BLOCK    = 17,
	CMD_READ_MULTIPLE_BLOCK  = 18,
	CMD_WRITE_BLOCK          = 24,
	CMD_WRITE_MULTIPLE_BLOCK = 25,
	CMD_PROGRAM_CSD          = 27,
	CMD_SET_WRITE_PROT       = 28,
	CMD_CLR_WRITE_PROT       = 29,
	CMD_SEND_WRITE_PROT      = 30,
	CMD_ERASE_WR_BLOCK_START = 32,
	CMD_ERASE_WR_BLK_END     = 33,
	CMD_ERASE                = 38,
	CMD_LOCK_UNLOCK          = 42,
	CMD_APP_CMD              = 55,
	CMD_GEN_CMD              = 56,
};

int dwsd_init(uintptr_t base_addr);
int dwsd_op(uintptr_t base_addr, void *buffer, unsigned int n_bytes, _Bool in);

int sdhci_init(uintptr_t base_addr);
int sdhci_op(uintptr_t base_addr, void *buffer, unsigned int n_bytes, _Bool in);
