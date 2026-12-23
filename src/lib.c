#include <stdint.h>
#include <string.h>
#include "main.h"
#include "asm.h"

void usleep(unsigned int us) {
	uint64_t then = get_cpu_timer() + us;
	while (then > get_cpu_timer()) {
		__asm__ volatile("nop");
	}
}

__attribute__((noreturn))
void abort(void) {
	puts("abort() called");
	while (1) {
		asm("wfi");
	}
}

void *memset(void *dest, int val, long unsigned int len) {
	unsigned char *ptr = dest;
	while (len-- > 0) {
		*ptr++ = val;
	}
	
	return dest;
}

void *memcpy(void *dest, const void *src, long unsigned int count) {
	uint64_t *ldest = (uint64_t *)dest;
	const uint64_t *lsrc = (const uint64_t *)src;

	if (!((uintptr_t)src & ~(uint64_t)0xf) && !((uintptr_t)dest & ~(uint64_t)0xf)) {
		while (count >= 8) {
			*ldest++ = *lsrc++;
			count -= 8;
		}
	}

	char *dst8 = (char *)ldest;
	const char *src8 = (const char *)lsrc;
	while (count--) {
		*dst8++ = *src8++;
	}

	return dest;
}

char *strcpy(char *dst, const char *src) {
	char *d = dst;
	while ((*d++ = *src++));
	return dst;
}

void uart_str(const char *x) {
	for (int i = 0; x[i] != '\0'; i++) {
		putchar(x[i]);
	}
}

void itoa(uint64_t n, char *buffer, int base) {
	int i = 12;

	char hex[] = "0123456789abcdef";

	// Backwards read into buffer
	do {
		buffer[i] = hex[n % base];
		i--;
		n = n / base;
	} while(n > 0);

	// Shift the chars down
	int j = 0;
	while (++i < 13) {
		buffer[j++] = buffer[i];
	}

	buffer[j] = '\0';
}

static void print_bits(uint64_t ptr) {
	if (ptr == 0) {
		putchar('0');
		return;		
	}

	int i = 31;
	while (((ptr >> i) & 1) == 0) i--;

	for (; i != -1; i--) {
		int bit = ((ptr >> i) & 1);
		putchar('0' + bit);
	}
}

void sdebug(char *buf, const char *str, uint64_t reg) {
	while (str[0] != '\0') {
		buf[0] = str[0];
		buf++; str++;
	}
	itoa(reg, buf, 16);	
}

void debug(const char *str, uint64_t reg) {
	uart_str("[UART] ");

	uart_str(str);

	char buffer[32];
	itoa(reg, buffer, 16);
	uart_str(buffer);

	uart_str(" (0b");

	print_bits(reg);
	putchar(')');

	putchar('\n');
	putchar('\r');
}

int puts(const char *str) {
	uart_str("[UART] ");

	uart_str((char *)str);

	putchar('\n');
	putchar('\r');	

	return 0;
}
