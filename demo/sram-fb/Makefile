ROOT := ../..
CROSS ?= aarch64-linux-gnu-
CC := $(CROSS)gcc
LD := $(CROSS)ld
OBJCOPY := $(CROSS)objcopy
CFLAGS := -Os -march=armv8-a -ffreestanding -fno-builtin -fno-stack-protector \
	-ffunction-sections -fdata-sections -Wall -Wextra -I$(ROOT)/src -I$(ROOT)/src/rk3588
OBJECTS := build/entry.o build/demo.o build/gpio.o build/pwm.o build/sgrf.o \
	build/pmu.o build/cru.o build/vop2.o build/edp.o build/phy.o build/board.o
PRE_OBJECTS := build/pre-ddr.o build/pre-demo.o build/pre-gpio.o build/pre-pwm.o \
	build/pre-sgrf.o build/pre-pmu.o build/pre-cru.o build/pre-vop2.o \
	build/pre-edp.o build/pre-phy.o build/pre-board.o
PRE_CFLAGS := $(CFLAGS) -mgeneral-regs-only -fstack-usage
PRE_USB_KEEP_USB0_FLAGS := -DPRE_DDR -DXHCI_FB_TEST -DVOP_RESET_TEST \
	-DFIREWALL_RESET_TEST -DCLOCK_RESTORE_TEST -DUSB0_POWER_UNTOUCHED_TEST
PRE_USB_NO_BISR_OBJECTS := build/pre-usb-fb-host.o build/pre-display-reset-pmu-12.o \
	$(filter-out build/pre-demo.o build/pre-pmu.o,$(PRE_OBJECTS))

.PHONY: all
all: build/sram-fb.bin build/sram-fb-pre-ddr.bin build/pre-probe.bin

build:
	mkdir -p $@
build/entry.o: entry.S | build
	$(CC) $(CFLAGS) -c $< -o $@
build/demo.o: demo.c | build
	$(CC) $(CFLAGS) -c $< -o $@
build/baseline.o: demo.c Makefile | build
	$(CC) $(CFLAGS) -DARGB_BASELINE -c $< -o $@
build/post-bg.o: demo.c Makefile | build
	$(CC) $(CFLAGS) -DARGB_BASELINE -DBG_TEST -c $< -o $@
build/pre-demo.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DPRE_DDR -c $< -o $@
build/pre-jack.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DPRE_DDR -DJACK_TEST -c $< -o $@
build/pre-usb-fb-demo.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DPRE_DDR -DXHCI_FB_TEST -c $< -o $@
build/pre-usb-fb-stop.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DPRE_DDR -DXHCI_FB_TEST -DVOP_RESET_TEST -c $< -o $@
build/pre-usb-fb-fw.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DPRE_DDR -DXHCI_FB_TEST -DVOP_RESET_TEST -DFIREWALL_RESET_TEST -c $< -o $@
build/pre-usb-fb-restore.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DPRE_DDR -DXHCI_FB_TEST -DVOP_RESET_TEST -DFIREWALL_RESET_TEST -DUSB0_POWER_RESTORE_TEST -c $< -o $@
build/pre-usb-fb-clocks.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DPRE_DDR -DXHCI_FB_TEST -DVOP_RESET_TEST -DFIREWALL_RESET_TEST -DUSB0_POWER_RESTORE_TEST -DCLOCK_RESTORE_TEST -c $< -o $@
build/pre-usb-fb-keep-usb0.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) $(PRE_USB_KEEP_USB0_FLAGS) -c $< -o $@
build/pre-usb-fb-rgb565.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) $(PRE_USB_KEEP_USB0_FLAGS) -DRGB565_TEXT -c $< -o $@
build/pre-usb-fb-bpp08.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) $(PRE_USB_KEEP_USB0_FLAGS) -DBPP08_ZERO_BLACK -c $< -o $@
build/pre-usb-fb-bpp08-swatches.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) $(PRE_USB_KEEP_USB0_FLAGS) -DBPP08_ZERO_BLACK -DBPP08_SWATCHES -c $< -o $@
build/pre-usb-fb-bpp08-flat.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) $(PRE_USB_KEEP_USB0_FLAGS) -DBPP08_FLAT_LUT -c $< -o $@
build/pre-usb-fb-bpp08-flat-control.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) $(PRE_USB_KEEP_USB0_FLAGS) -DBPP08_FLAT_LUT -DSKIP_XHCI_TEST -c $< -o $@
build/pre-usb-fb-bpp08-scale-control.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) $(PRE_USB_KEEP_USB0_FLAGS) -DBPP08_FLAT_LUT -DSKIP_XHCI_TEST -DBPP08_SCALE_CONTROL -c $< -o $@
build/pre-usb-fb-bpp08-preload.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) $(PRE_USB_KEEP_USB0_FLAGS) -DBPP08_FLAT_LUT -DSKIP_XHCI_TEST -DBPP08_LUT_PRELOAD -c $< -o $@
build/pre-usb-fb-bpp08-text.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) $(PRE_USB_KEEP_USB0_FLAGS) -DBPP08_LUT_PRELOAD -c $< -o $@
build/pre-usb-fb-bpp08-dense.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) $(PRE_USB_KEEP_USB0_FLAGS) -DBPP08_LUT_PRELOAD -DBPP08_DENSE_TEXT -c $< -o $@
build/pre-usb-fb-bpp08-color.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) $(PRE_USB_KEEP_USB0_FLAGS) -DBPP08_LUT_PRELOAD -DBPP08_DENSE_TEXT -DBPP08_COLOR_ACCENTS -c $< -o $@
build/pre-usb-fb-reset2.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DPRE_DDR -DXHCI_FB_TEST -DVOP_RESET_TEST -DFIREWALL_RESET_TEST -DCLOCK_RESTORE_TEST -DUSB0_POWER_UNTOUCHED_TEST -DSECOND_GLOBAL_RESET_TEST -c $< -o $@
build/pre-usb-fb-atf-reset.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DPRE_DDR -DXHCI_FB_TEST -DVOP_RESET_TEST -DFIREWALL_RESET_TEST -DCLOCK_RESTORE_TEST -DUSB0_POWER_UNTOUCHED_TEST -DATF_RESET_TEST -c $< -o $@
build/pre-fb-atf-control.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DPRE_DDR -DXHCI_FB_TEST -DVOP_RESET_TEST -DFIREWALL_RESET_TEST -DCLOCK_RESTORE_TEST -DUSB0_POWER_UNTOUCHED_TEST -DATF_RESET_TEST -DSKIP_XHCI_TEST -c $< -o $@
build/pre-display-reset-%.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DPRE_DDR -DVOP_RESET_TEST -DFIREWALL_RESET_TEST -DCLOCK_RESTORE_TEST -DUSB0_POWER_UNTOUCHED_TEST -DDISPLAY_RESET_STAGE=$* -c $< -o $@
build/pre-display-reset-pmu-%.o: $(ROOT)/src/rk3588/pmu.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DDISPLAY_RESET_STAGE=$* -c $< -o $@
build/pre-usb-fb-host.o: usb-probe.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DXHCI_TEST -DXHCI_RING_TEST -DXHCI_FB_TEST -c $< -o $@
build/pre-baseline.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DPRE_DDR -DARGB_BASELINE -c $< -o $@
build/pre-bg.o: demo.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DPRE_DDR -DARGB_BASELINE -DBG_TEST -c $< -o $@
build/probe.o: probe.c Makefile | build
	$(CC) $(PRE_CFLAGS) -c $< -o $@
build/reset-order.o: probe.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DRESET_ORDER_TEST -c $< -o $@
build/reset-baseline.o: probe.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DRESET_BASELINE_TEST -c $< -o $@
build/usb-probe.o: usb-probe.c Makefile | build
	$(CC) $(PRE_CFLAGS) -c $< -o $@
build/xhci-probe.o: usb-probe.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DXHCI_TEST -c $< -o $@
build/xhci-ring.o: usb-probe.c Makefile | build
	$(CC) $(PRE_CFLAGS) -DXHCI_TEST -DXHCI_RING_TEST -c $< -o $@
build/pre-ddr.o: pre-ddr.S $(ROOT)/img/rk3588_ddr_lp4_2112MHz_lp5_2400MHz_v1.16.bin | build
	$(CC) $(CFLAGS) -c $< -o $@
build/board.o: $(ROOT)/src/rk3588/genbook-ddr.c | build
	$(CC) $(CFLAGS) -c $< -o $@
build/pre-board.o: $(ROOT)/src/rk3588/genbook-ddr.c | build
	$(CC) $(PRE_CFLAGS) -c $< -o $@
build/edp.o: $(ROOT)/src/analogix_edp.c | build
	$(CC) $(CFLAGS) -c $< -o $@
build/pre-edp.o: $(ROOT)/src/analogix_edp.c | build
	$(CC) $(PRE_CFLAGS) -c $< -o $@
build/phy.o: $(ROOT)/external/samsung_phy_edp.c | build
	$(CC) $(CFLAGS) -c $< -o $@
build/pre-phy.o: $(ROOT)/external/samsung_phy_edp.c | build
	$(CC) $(PRE_CFLAGS) -c $< -o $@
build/pre-sgrf.o: pre-sgrf.c | build
	$(CC) $(PRE_CFLAGS) -c $< -o $@
build/pre-%.o: $(ROOT)/src/rk3588/%.c | build
	$(CC) $(PRE_CFLAGS) -c $< -o $@
build/%.o: $(ROOT)/src/rk3588/%.c | build
	$(CC) $(CFLAGS) -c $< -o $@
build/sram-fb.elf: $(OBJECTS) link.ld
	$(LD) -T link.ld --gc-sections -Map=build/sram-fb.map $(OBJECTS) -o $@
build/sram-fb.bin: build/sram-fb.elf
	$(OBJCOPY) -O binary $< $@
build/sram-fb-pre-ddr.elf: $(PRE_OBJECTS) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/sram-fb-pre-ddr.map $(PRE_OBJECTS) -o $@
build/sram-fb-pre-ddr.bin: build/sram-fb-pre-ddr.elf
	$(OBJCOPY) -O binary $< $@
build/pre-jack.elf: build/pre-jack.o $(filter-out build/pre-demo.o,$(PRE_OBJECTS)) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-jack.map $(filter-out pre-ddr.ld,$^) -o $@
build/pre-jack.bin: build/pre-jack.elf
	$(OBJCOPY) -O binary $< $@
build/pre-usb-fb.elf: build/pre-usb-fb-demo.o build/pre-usb-fb-host.o $(filter-out build/pre-demo.o,$(PRE_OBJECTS)) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-usb-fb.map $(filter-out pre-ddr.ld,$^) -o $@
build/pre-usb-fb.bin: build/pre-usb-fb.elf
	$(OBJCOPY) -O binary $< $@
build/pre-usb-fb-stop.elf: build/pre-usb-fb-stop.o build/pre-usb-fb-host.o $(filter-out build/pre-demo.o,$(PRE_OBJECTS)) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-usb-fb-stop.map $(filter-out pre-ddr.ld,$^) -o $@
build/pre-usb-fb-stop.bin: build/pre-usb-fb-stop.elf
	$(OBJCOPY) -O binary $< $@
build/pre-usb-fb-fw.elf: build/pre-usb-fb-fw.o build/pre-usb-fb-host.o $(filter-out build/pre-demo.o,$(PRE_OBJECTS)) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-usb-fb-fw.map $(filter-out pre-ddr.ld,$^) -o $@
build/pre-usb-fb-fw.bin: build/pre-usb-fb-fw.elf
	$(OBJCOPY) -O binary $< $@
build/pre-usb-fb-restore.elf: build/pre-usb-fb-restore.o build/pre-usb-fb-host.o $(filter-out build/pre-demo.o,$(PRE_OBJECTS)) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-usb-fb-restore.map $(filter-out pre-ddr.ld,$^) -o $@
build/pre-usb-fb-restore.bin: build/pre-usb-fb-restore.elf
	$(OBJCOPY) -O binary $< $@
build/pre-usb-fb-clocks.elf: build/pre-usb-fb-clocks.o build/pre-usb-fb-host.o $(filter-out build/pre-demo.o,$(PRE_OBJECTS)) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-usb-fb-clocks.map $(filter-out pre-ddr.ld,$^) -o $@
build/pre-usb-fb-clocks.bin: build/pre-usb-fb-clocks.elf
	$(OBJCOPY) -O binary $< $@
build/pre-usb-fb-keep-usb0.elf: build/pre-usb-fb-keep-usb0.o build/pre-usb-fb-host.o $(filter-out build/pre-demo.o,$(PRE_OBJECTS)) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-usb-fb-keep-usb0.map $(filter-out pre-ddr.ld,$^) -o $@
build/pre-usb-fb-keep-usb0.bin: build/pre-usb-fb-keep-usb0.elf
	$(OBJCOPY) -O binary $< $@
build/pre-usb-fb-reset2.elf: build/pre-usb-fb-reset2.o build/pre-usb-fb-host.o $(filter-out build/pre-demo.o,$(PRE_OBJECTS)) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-usb-fb-reset2.map $(filter-out pre-ddr.ld,$^) -o $@
build/pre-usb-fb-reset2.bin: build/pre-usb-fb-reset2.elf
	$(OBJCOPY) -O binary $< $@
build/pre-usb-fb-atf-reset.elf: build/pre-usb-fb-atf-reset.o build/pre-usb-fb-host.o $(filter-out build/pre-demo.o,$(PRE_OBJECTS)) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-usb-fb-atf-reset.map $(filter-out pre-ddr.ld,$^) -o $@
build/pre-usb-fb-atf-reset.bin: build/pre-usb-fb-atf-reset.elf
	$(OBJCOPY) -O binary $< $@
build/pre-fb-atf-control.elf: build/pre-fb-atf-control.o $(filter-out build/pre-demo.o,$(PRE_OBJECTS)) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-fb-atf-control.map $(filter-out pre-ddr.ld,$^) -o $@
build/pre-fb-atf-control.bin: build/pre-fb-atf-control.elf
	$(OBJCOPY) -O binary $< $@
build/pre-display-reset-%.elf: build/pre-display-reset-%.o build/pre-display-reset-pmu-%.o $(filter-out build/pre-demo.o build/pre-pmu.o,$(PRE_OBJECTS)) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=$(@:.elf=.map) $(filter-out pre-ddr.ld,$^) -o $@
build/pre-display-reset-%.bin: build/pre-display-reset-%.elf
	$(OBJCOPY) -O binary $< $@
build/pre-usb-fb-no-bisr.elf: build/pre-usb-fb-keep-usb0.o $(PRE_USB_NO_BISR_OBJECTS) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=$(@:.elf=.map) $(filter-out pre-ddr.ld,$^) -o $@
build/pre-usb-fb-no-bisr.bin: build/pre-usb-fb-no-bisr.elf
	$(OBJCOPY) -O binary $< $@
build/pre-usb-fb-rgb565.elf: build/pre-usb-fb-rgb565.o $(PRE_USB_NO_BISR_OBJECTS) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=$(@:.elf=.map) $(filter-out pre-ddr.ld,$^) -o $@
build/pre-usb-fb-rgb565.bin: build/pre-usb-fb-rgb565.elf
	$(OBJCOPY) -O binary $< $@
build/pre-usb-fb-bpp08.elf: build/pre-usb-fb-bpp08.o $(PRE_USB_NO_BISR_OBJECTS) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=$(@:.elf=.map) $(filter-out pre-ddr.ld,$^) -o $@
build/pre-usb-fb-bpp08.bin: build/pre-usb-fb-bpp08.elf
	$(OBJCOPY) -O binary $< $@
build/pre-usb-fb-bpp08-swatches.elf: build/pre-usb-fb-bpp08-swatches.o $(PRE_USB_NO_BISR_OBJECTS) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=$(@:.elf=.map) $(filter-out pre-ddr.ld,$^) -o $@
build/pre-usb-fb-bpp08-swatches.bin: build/pre-usb-fb-bpp08-swatches.elf
	$(OBJCOPY) -O binary $< $@
PRE_BPP08_CONTROLS := build/pre-usb-fb-bpp08-flat build/pre-usb-fb-bpp08-flat-control \
	build/pre-usb-fb-bpp08-scale-control build/pre-usb-fb-bpp08-preload build/pre-usb-fb-bpp08-text \
	build/pre-usb-fb-bpp08-dense build/pre-usb-fb-bpp08-color
$(addsuffix .elf,$(PRE_BPP08_CONTROLS)): %.elf: %.o $(PRE_USB_NO_BISR_OBJECTS) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=$(@:.elf=.map) $(filter-out pre-ddr.ld,$^) -o $@
$(addsuffix .bin,$(PRE_BPP08_CONTROLS)): %.bin: %.elf
	$(OBJCOPY) -O binary $< $@
build/pre-probe.elf: build/pre-ddr.o build/probe.o pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-probe.map build/pre-ddr.o build/probe.o -o $@
build/pre-probe.bin: build/pre-probe.elf
	$(OBJCOPY) -O binary $< $@
build/pre-reset-order.elf: build/pre-ddr.o build/reset-order.o pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-reset-order.map build/pre-ddr.o build/reset-order.o -o $@
build/pre-reset-order.bin: build/pre-reset-order.elf
	$(OBJCOPY) -O binary $< $@
build/pre-reset-baseline.elf: build/pre-ddr.o build/reset-baseline.o pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-reset-baseline.map build/pre-ddr.o build/reset-baseline.o -o $@
build/pre-reset-baseline.bin: build/pre-reset-baseline.elf
	$(OBJCOPY) -O binary $< $@
build/pre-usb-probe.elf: build/pre-ddr.o build/usb-probe.o pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-usb-probe.map build/pre-ddr.o build/usb-probe.o -o $@
build/pre-usb-probe.bin: build/pre-usb-probe.elf
	$(OBJCOPY) -O binary $< $@
build/pre-xhci-probe.elf: build/pre-ddr.o build/xhci-probe.o pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-xhci-probe.map build/pre-ddr.o build/xhci-probe.o -o $@
build/pre-xhci-probe.bin: build/pre-xhci-probe.elf
	$(OBJCOPY) -O binary $< $@
build/pre-xhci-ring.elf: build/pre-ddr.o build/xhci-ring.o pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-xhci-ring.map build/pre-ddr.o build/xhci-ring.o -o $@
build/pre-xhci-ring.bin: build/pre-xhci-ring.elf
	$(OBJCOPY) -O binary $< $@
build/baseline.elf: build/baseline.o $(filter-out build/demo.o,$(OBJECTS)) link.ld
	$(LD) -T link.ld --gc-sections -Map=build/baseline.map $(filter-out link.ld,$^) -o $@
build/baseline.bin: build/baseline.elf
	$(OBJCOPY) -O binary $< $@
build/post-bg.elf: build/post-bg.o $(filter-out build/demo.o,$(OBJECTS)) link.ld
	$(LD) -T link.ld --gc-sections -Map=build/post-bg.map $(filter-out link.ld,$^) -o $@
build/post-bg.bin: build/post-bg.elf
	$(OBJCOPY) -O binary $< $@
build/pre-baseline.elf: build/pre-baseline.o $(filter-out build/pre-demo.o,$(PRE_OBJECTS)) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-baseline.map $(filter-out pre-ddr.ld,$^) -o $@
build/pre-baseline.bin: build/pre-baseline.elf
	$(OBJCOPY) -O binary $< $@
build/pre-bg.elf: build/pre-bg.o $(filter-out build/pre-demo.o,$(PRE_OBJECTS)) pre-ddr.ld
	$(LD) -T pre-ddr.ld --gc-sections -Map=build/pre-bg.map $(filter-out pre-ddr.ld,$^) -o $@
build/pre-bg.bin: build/pre-bg.elf
	$(OBJCOPY) -O binary $< $@
