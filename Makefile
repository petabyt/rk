include devices.mk

# Needed to compile targets of different architectures
BUILD_DIR ?= build
convert_target_arm64 = $(addprefix $(BUILD_DIR)/,$(patsubst %.o,%.arm64.o,$1))
convert_target_host = $(addprefix $(BUILD_DIR)/,$1)

XROCK ?= xrock
ARMCC ?= aarch64-linux-gnu

ARMCFLAGS := -march=armv8-a -nostdlib -Wall -Wno-array-bounds -I$(BUILD_DIR)/src -Isrc -Isrc/rk3399 -Isrc/rk3588 -ffunction-sections -ffreestanding
ARMLDFLAGS := -T Linker.ld --gc-sections
# Align+pad to _end_of_image defined in linker script
OBJCOPYFLAGS = --pad-to 0x`readelf -s $@.elf | awk '/_end_of_image/ {print $$2}'`

COMMON_OBJ := src/boot.o src/main.o src/lib.o src/pl011.o src/vectors.o src/mmu.o
RK3399_OBJ := $(COMMON_OBJ) src/rk3399/io.o src/rk3399/gpio.o src/rk3399/timer.o src/rk3399/clock.o src/rk3399/soc.o src/rk3399/vop.o src/vectors.o src/analogix_edp.o 
RK3588_OBJ := $(COMMON_OBJ) src/rk3588/gpio.o src/rk3588/pwm.o src/rk3588/io.o src/rk3588/sgrf.o src/rk3588/ioc.o src/rk3588/pmu.o src/rk3588/cru.o src/rk3588/vop2.o
RK3588_OBJ += src/rk3588/video.o src/analogix_edp.o external/samsung_phy_edp.o

DEMO_OBJ := demo/entry.o demo/main.o demo/bmp.o demo/vectors.o
DEMO_OBJ := $(call convert_target_arm64,$(DEMO_OBJ))

ALL_DEVICES := $(RK3399_DEVICES) $(RK3588_DEVICES) $(RK3568_DEVICES)

RK3588_TPL_TARGETS := $(addsuffix .img,$(addprefix $(BUILD_DIR)/tpl-,$(RK3588_DEVICES)))
RK3399_TPL_TARGETS := $(addsuffix .img,$(addprefix $(BUILD_DIR)/tpl-,$(RK3399_DEVICES)))
all: $(RK3399_TPL_TARGETS) $(RK3588_TPL_TARGETS)

# Maskrom helper targets
$(addprefix maskrom-demo-,$(RK3399_DEVICES)): maskrom-demo-%: $(BUILD_DIR)/tpl-%.img $(BUILD_DIR)/demo.bin $(BUILD_DIR)/rock
	$(BUILD_DIR)/rock --v1 --ddr $@ --os $(BUILD_DIR)/demo.bin
$(addprefix maskrom-demo-,$(RK3588_DEVICES)): maskrom-demo-%: $(BUILD_DIR)/tpl-%.img $(BUILD_DIR)/demo.bin $(BUILD_DIR)/rock
	$(BUILD_DIR)/rock --v2 --ddr $@ --os $(BUILD_DIR)/demo.bin

# TPL Image targets
convert_to_o = $(patsubst %.c,%.o,$(1))
convert_dtb_elf = $(patsubst %.dtb,%.dtb.elf,$(1))
prereqs = $(call convert_target_arm64,$(2) $(call convert_to_o,$(STARTUP_$1))) $(call convert_dtb_elf,$(DTB_$1))
.SECONDEXPANSION:
$(RK3588_TPL_TARGETS): $(BUILD_DIR)/tpl-%.img: $$(call prereqs,$$*,$$(RK3588_OBJ))
	$(ARMCC)-ld $^ $(ARMLDFLAGS) -Ttext=0xFF001000 --gc-sections -o $@.elf
	$(ARMCC)-objcopy -O binary $@.elf $@
.SECONDEXPANSION:
$(RK3399_TPL_TARGETS): $(BUILD_DIR)/tpl-%.img: $$(call prereqs,$$*,$$(RK3399_OBJ))
	$(ARMCC)-ld $^ $(ARMLDFLAGS) -Ttext=0xFF8C2000 --gc-sections -o $@.elf
	$(ARMCC)-objcopy -O binary $@.elf $@

.PHONY: $(OUTPUTS)
$(OUTPUTS): %: $(BUILD_DIR)/%

$(BUILD_DIR)/demo.bin: $(DEMO_OBJ)
	$(ARMCC)-ld $(DEMO_OBJ) -Ttext=0xa00000 -o $@.elf
	$(ARMCC)-objcopy -O binary $@.elf $@

MAKEBOOT_OBJ := $(call convert_target_host,tools/makeboot.o)
ROCK_OBJ := $(call convert_target_host,tools/rock.o)

$(BUILD_DIR)/makeboot: $(MAKEBOOT_OBJ)
	$(CC) $^ -o $@

$(BUILD_DIR)/rock: $(ROCK_OBJ)
	$(CC) $^ `pkg-config --cflags --libs libusb-1.0` -o $@

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) -MMD -c $< -o $@
$(BUILD_DIR)/%.arm64.o: %.c
	@mkdir -p $(dir $@)
	$(ARMCC)-gcc -MMD -c $< $(ARMCFLAGS) -o $@
$(BUILD_DIR)/%.arm64.o: %.S
	@mkdir -p $(dir $@)
	$(ARMCC)-gcc -D __ASM__ -MMD -c $< $(ARMCFLAGS) -o $@

$(BUILD_DIR)/%.dtb.elf: SHELL := /bin/bash
$(BUILD_DIR)/%.dtb.elf: %.dts
	@mkdir -p $(dir $@)
	set -o pipefail; \
	cpp -nostdinc -undef -x assembler-with-cpp $< | dtc -O dtb | xxd -i -n dtb_data | $(ARMCC)-gcc -c -x c -o $@ -

# TODO: Convert to wildcard src/ demo/
ALL_OBJ := $(PINEBOOK_DDR_OBJ) $(PINEBOOK_POC_DDR_OBJ) $(GENBOOK_DDR_OBJ) $(PINEBOOK_OBJ) $(OPI5_OBJ) $(GENBOOK_OBJ) $(DEMO_OBJ) $(MAKEBOOT_OBJ) $(ROCK_OBJ)
-include $(ALL_OBJ:.o=.d)

clean:
	@test -n "$(BUILD_DIR)" && [ "$(BUILD_DIR)" != . ] && [ "$(BUILD_DIR)" != / ]
	rm -rf -- "$(BUILD_DIR)"

uart:
	sudo screen /dev/ttyUSB* 115200
uart2:
	sudo screen /dev/ttyUSB* 1500000
uartlog:
	sudo screen -L -Logfile log.txt /dev/ttyUSB* 115200
bear:
	make clean && bear -- make -j`nproc`
maskrom3588:
	xrock maskrom img/rk3588_ddr_lp4_2112MHz_lp5_2400MHz_v1.16.bin img/rk3588_usbplug_v1.11.bin --rc4-off

.PHONY: all usb3399 usb3588 clean dmesg uart uart2 uartlog bear maskrom3588

-include config.mk
