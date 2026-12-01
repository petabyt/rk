#include <stdint.h>
#include <string.h>

// Setup exception tables
static inline void set_vbar_el3(uintptr_t addr) {
    __asm__ volatile("msr VBAR_EL3, %0" : : "r"(addr));
}

static inline void clear_daifclr(void) {
    __asm__ volatile("msr daifclr, %0" : : "i"(7) : "memory");
}

// Allow ICH_* register access
static inline void enable_icc_sre_el3(uint64_t val) {
    __asm__ volatile("msr ICC_SRE_EL3, %0" : : "r"(val));
}

static inline void enable_cntv_ctl_el0(uint64_t val) {
    __asm__ volatile("msr CNTV_CTL_EL0, %0" : : "r"(val));
}

static inline void set_scr_el3(uint64_t val) {
	__asm__ volatile("msr scr_el3, %0" : : "r"(val));
}

static inline void set_sctlr_el3(uint64_t val) {
	__asm__ volatile("msr sctlr_el3, %0" : : "r"(val));
}

static inline void enable_smp_cache_coherency(void) {
    uint64_t val;

	// https://developer.arm.com/documentation/ddi0500/e/level-1-memory-system/cache-behavior/data-cache-coherency
    // CPU Extended Control Register, EL1
    // IIRC, this is supported on A53/A52/A72/others, but not A55
    __asm__ volatile("mrs %0, s3_1_c15_c2_1" : "=r"(val));
    val |= (1ULL << 6);
    __asm__ volatile("msr s3_1_c15_c2_1, %0" : : "r"(val));
}

static inline void set_cptr_el3(uint64_t val) {
	__asm__ volatile("msr CPTR_EL3, %0" : : "r"(val));
}

static inline void set_cntv_clt(uint64_t v) {
	__asm__ volatile("msr CNTV_CTL_EL0, %0" : : "r"(v));
}

// asm_set_cnt_freq
static inline void set_cnt_freq(uint64_t freq) {
    __asm__ volatile("msr CNTFRQ_EL0, %0" : : "r"(freq));
}

static inline void dc_civac(uintptr_t addr) {
    __asm__ volatile("dc civac, %0" : : "r"(addr) : "memory");
}

static inline void dc_cvac(uintptr_t addr) {
    __asm__ volatile("dc cvac, %0" : : "r"(addr) : "memory");
}

static inline void dc_ivac(uintptr_t addr) {
    __asm__ volatile("dc ivac, %0" : : "r"(addr) : "memory");
}

static inline uint64_t get_mpidr(void) {
    uint64_t mpidr;
    __asm__ volatile("mrs %0, mpidr_el1" : "=r"(mpidr));
    return mpidr;
}

static inline void enable_ints(void) {
    __asm__ volatile("msr DAIFClr, #0b11" : : : "memory");
}

static inline void disable_ints(void) {
    __asm__ volatile("msr DAIFSet, #0b1111" : : : "memory");
}

static inline uint64_t get_cpu_rev(void) {
    uint64_t rev = 0;
    uint64_t midr;
    __asm__ volatile("mrs %0, midr_el1" : "=r"(midr));
    rev = (midr >> 0x10) & 0xffULL;
    rev = (rev & ~0xfULL) | (midr & 0xfULL);
    return rev;
}

// Get the current exception level
static inline uint64_t get_el(void) {
    uint64_t el;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    return el;
}

static inline void setup_tt_el3(uint64_t tcr, uint64_t mair, uint64_t ttbr0) {
    __asm__ volatile("msr TCR_EL3, %0" : : "r"(tcr) : "memory");
    __asm__ volatile("msr MAIR_EL3, %0" : : "r"(mair) : "memory");
    __asm__ volatile("msr TTBR0_EL3, %0" : : "r"(ttbr0) : "memory");
}

static inline uint64_t get_cpu_timer(void) {
    uint64_t cntfrq;
    uint64_t cntvct;

    __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(cntfrq));
    cntfrq /= 1000000ULL; // Divide by 1mhz
    __asm__ volatile("mrs %0, CNTVCT_EL0" : "=r"(cntvct));

    return cntvct / cntfrq;
}

static inline void enable_int_groups(void) {
    uint64_t val = 0;

    // int group 0 enable
    __asm__ volatile("msr ICC_IGRPEN0_EL1, %0" : : "r"(0x1ULL));

    // Int group 1 enable
    __asm__ volatile("mrs %0, ICC_IGRPEN1_EL1" : "=r"(val));
    val |= 0x1ULL;
    __asm__ volatile("msr ICC_IGRPEN1_EL1, %0" : : "r"(val));

    // Int group 1 EL3 
    __asm__ volatile("mrs %0, ICC_IGRPEN1_EL3" : "=r"(val));
    val |= 0x1ULL;
    __asm__ volatile("msr ICC_IGRPEN1_EL3, %0" : : "r"(val));
}

// Enable caches and the MMU.
static inline void set_mmu_el3_enabled(int v) {
    uint64_t sctlr;
    __asm__ volatile("mrs %0, SCTLR_EL3" : "=r"(sctlr));
	if (v) {
    	sctlr |= (1ULL << 2); // The C bit (data cache).
    	sctlr |= (1ULL << 12); // The I bit (instruction cache).
    	sctlr |= (1ULL << 0); // The M bit (MMU).
    	sctlr &= ~(1ULL << 1); // Disable alignment check
    } else {
    	sctlr &= ~(1 << 2); // The C bit (data cache).
    	sctlr &= ~(1 << 12); // The I bit (instruction cache).
    	sctlr &= ~(1 << 0); // The M bit (MMU).
    }

    __asm__ volatile(
        "msr SCTLR_EL3, %0\n"
        "dsb sy\n"
        "isb"
        :
        : "r"(sctlr)
        : "memory"
    );
}

// The processor can only change execution state on the change of an exception level. We
// are in bare metal, so this means we need we must go to a lower exception level in order
// to switch from arm64 to arm32.
// - Note that on reset, we are always in EL3.
// - In order to get arm32, we need to configure all lower exception levels as 32 bit (required by armv8a)
// - You can only get to a lower EL through an exception (we have to generate one)
static inline void start_in_el2_32bit(uintptr_t addr) {
    uint64_t sctlr_el2 = 0;
    uint64_t scr_el3 = 0;
    uint64_t spsr_el3 = 0;

    __asm__ volatile("msr cptr_el3, xzr");
    __asm__ volatile("msr cptr_el2, %0" : : "r"(0x33ffULL));

    // Init generic timers
    __asm__ volatile("msr cntvoff_el2, xzr");

    // Init EL2 system control registers
    sctlr_el2 |= (1ULL << 5); // CP15BEN (enable CP15 instructions)
    sctlr_el2 |= (1ULL << 6); // nAA (unaligned access do not generate fault)
    sctlr_el2 |= (1ULL << 12); // I (instr cache)
    sctlr_el2 |= (1ULL << 23); // SPAN
    sctlr_el2 |= (1ULL << 29); // LSMAOE
    sctlr_el2 |= (1ULL << 30); // EnIB
    //orr x0, x0, #(1 << 2) // C (data cache)
    //orr x0, x0, #(1 << 0) // M (MMU)
    __asm__ volatile("msr SCTLR_EL2, %0" : : "r"(sctlr_el2));

    // Set EL2 execution state from EL3
    scr_el3 |= (1ULL << 0); // lower level are not in secure state
    scr_el3 |= (1ULL << 8); // Enable hypervisor call
    __asm__ volatile("msr SCR_EL3, %0" : : "r"(scr_el3));

    // Saved program status register
    spsr_el3 = 0b1001ULL; // Hyp mode
    spsr_el3 |= (1ULL << 4); // 32bit execution state
    spsr_el3 |= (1ULL << 6); // FIQ interrupt mask
    spsr_el3 |= (1ULL << 7); // IRQ interrupt mask
    spsr_el3 |= (1ULL << 8); // SError interrupt mask
    __asm__ volatile("msr SPSR_EL3, %0" : : "r"(spsr_el3));

    // Set return addr
    __asm__ volatile("msr ELR_EL3, %0" : : "r"(addr));

    __asm__ volatile(
        "dsb sy\n\t"
        "isb\n\t"
        "eret"
        :
        :
        : "memory"
    );
}

static inline void start_in_el2(uintptr_t entry_addr, uintptr_t sp_el2) {
    uint64_t val = 0;
    uint64_t sctlr_el3 = 0;
    uint64_t sctlr_el2 = 0;
    uint64_t hcr_el2 = 0;
    uint64_t scr_el3 = 0;
    uint64_t spsr_el3 = 0;

    __asm__ volatile("msr ELR_EL3, %0" : : "r"(entry_addr));
    __asm__ volatile("msr SP_EL2, %0" : : "r"(sp_el2));

    //__asm__ volatile("mrs %0, ttbr0_el3" : "=r"(val)); // TODO
    //__asm__ volatile("msr ttbr0_el2, %0" : : "r"(val));

    //__asm__ volatile("mrs %0, tcr_el3" : "=r"(val)); // TODO
    //__asm__ volatile("msr tcr_el2, %0" : : "r"(val));

    //__asm__ volatile("mrs %0, mair_el3" : "=r"(val)); // TODO
    //__asm__ volatile("msr mair_el2, %0" : : "r"(val));

    //__asm__ volatile("msr cptr_el3, xzr");
    __asm__ volatile("msr cptr_el2, %0" : : "r"(0x33ffULL));

    sctlr_el3 |= (1ULL << 23); // SPAN
    sctlr_el3 |= (1ULL << 22); // EIS
    sctlr_el3 |= (1ULL << 18);
    sctlr_el3 |= (1ULL << 16);
    sctlr_el3 |= (1ULL << 13);
    sctlr_el3 |= (1ULL << 12); // I
    sctlr_el3 |= (1ULL << 11); // EOS
    sctlr_el3 |= (1ULL << 5); // CP15BEN (enable CP15 instructions)
    sctlr_el3 |= (1ULL << 4);
    sctlr_el3 |= (1ULL << 3);
    sctlr_el3 |= (1ULL << 2); // C (data cache)
    sctlr_el3 |= (1ULL << 0); // M (MMU)
    __asm__ volatile("msr SCTLR_EL3, %0" : : "r"(sctlr_el3));

    // Init EL2 system control registers
    sctlr_el2 = 0x30C50830ULL;
    sctlr_el2 |= (1ULL << 0); // M
    sctlr_el2 |= (1ULL << 2); // C
    sctlr_el2 |= (1ULL << 12); // I
    __asm__ volatile("msr sctlr_el2, %0" : : "r"(sctlr_el2));

    hcr_el2 |= (1ULL << 1);
    __asm__ volatile("msr hcr_el2, %0" : : "r"(hcr_el2));

    // Set EL2 execution state from EL3
    scr_el3 |= (1ULL << 10); // We will be in arm64
    scr_el3 |= (1ULL << 8); // Enable hypervisor call
    scr_el3 |= (3ULL << 4); // res1
    //orr x0, x0, #(1 << 3) // take serrors and aborts to el3
    scr_el3 |= (1ULL << 0); // EL0 and EL1 in non secure state
    __asm__ volatile("msr scr_el3, %0" : : "r"(scr_el3));

    // Saved program status register
    spsr_el3 = 0b1001ULL; // Hyp mode
    spsr_el3 |= (1ULL << 6); // FIQ interrupt mask
    spsr_el3 |= (1ULL << 7); // IRQ interrupt mask
    spsr_el3 |= (1ULL << 8); // SError interrupt mask
    spsr_el3 |= (1ULL << 9); // SError interrupt mask
    __asm__ volatile("msr SPSR_EL3, %0" : : "r"(spsr_el3));

    __asm__ volatile(
        "dsb sy\n\t"
        "isb\n\t"
        "eret"
        ::: "memory"
    );
}

static inline void start_in_el1(uintptr_t entry_addr) {
    uint64_t val = 0;
    uint64_t sp_val = 0;
    uint64_t hcr_el2 = 0;
    uint64_t scr_el3 = 0;
    uint64_t spsr_el3 = 0;

    __asm__ volatile("msr ELR_EL3, %0" : : "r"(entry_addr));

    __asm__ volatile("mov %0, sp" : "=r"(sp_val));
    __asm__ volatile("msr SP_EL1, %0" : : "r"(sp_val));

//    __asm__ volatile("mrs %0, ttbr0_el3" : "=r"(val));
//    __asm__ volatile("msr ttbr0_el1, %0" : : "r"(val));

//    __asm__ volatile("mrs %0, vbar_el3" : "=r"(val));
//    __asm__ volatile("msr vbar_el1, %0" : : "r"(val));

    __asm__ volatile("msr cptr_el3, xzr");

    hcr_el2 |= (1ULL << 31);
    __asm__ volatile("msr hcr_el2, %0" : : "r"(hcr_el2));

    // Init EL2 system control registers
    //orr x0, x0, (1 << 5)
    __asm__ volatile("msr SCTLR_EL1, xzr");

    // Set EL2 execution state from EL3
    scr_el3 |= (1ULL << 10); // We will be in arm64
    scr_el3 |= (1ULL << 8); // Enable hypervisor call
    scr_el3 |= (1ULL << 0); // EL0 and EL1 in non secure state
    __asm__ volatile("msr scr_el3, %0" : : "r"(scr_el3));

    // Saved program status register
    spsr_el3 = 0b1110ULL; // Hyp mode
    spsr_el3 |= (1ULL << 6); // FIQ interrupt mask
    spsr_el3 |= (1ULL << 7); // IRQ interrupt mask
    spsr_el3 |= (1ULL << 8); // SError interrupt mask
    spsr_el3 |= (1ULL << 9); // SError interrupt mask
    __asm__ volatile("msr SPSR_EL3, %0" : : "r"(spsr_el3));

    __asm__ volatile(
        "dsb sy\n"
        "isb\n"
        "eret"
        ::: "memory"
    );
}
