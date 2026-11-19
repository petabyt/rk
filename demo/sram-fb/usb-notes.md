# Pre-DDR USB investigation

This is a narrow diagnostic, not yet a general USB host implementation.
Keep tests RAM-loaded and avoid writes to SPI/eMMC. Images request an
automatic return to Mask ROM, but that return is currently unreliable.
The Boot ROM USB upload uses the separate USB3OTG0 controller; avoid
resetting or reconfiguring that controller during upload.

## Current status

**Demonstrated:**

* Before DDR, USB-A's xHCI controller reset a full-speed USB2 port, addressed
  a plugged-in WCH CH340-family adapter, and fetched its device descriptor
  (`1a86:7523`) using command, event and transfer structures in SRAM.
* In one combined run the user saw the framebuffer on the eDP panel while
  UART reported the USB descriptor transfer succeeded. The framebuffer and
  xHCI DMA areas are separate; CPU-view framebuffer guards were intact.
* Tests are RAM-loaded and do not intentionally write SPI or eMMC.

**Not working reliably or not yet demonstrated:**

* The combined panel was black in several preceding runs, including before
  USB initialization. The cause and repeatability of the later visible run
  are unknown. The visible image was orange and white, not the intended black
  and white; palette encoding is unverified.
* Recent combined and display-only tests did not reappear on USB/IP after the
  reset request and required manual recovery to Mask ROM. It is unknown
  whether global reset fails or the reboot fails to enter/expose Mask ROM.
  U-Boot's documented `0xef08a53c` download flag may require the next storage
  boot stage to return to Boot ROM; it is not proven to force download mode
  directly. A reset may boot storage and run code outside the RAM experiment.
  Do not leave reset tests unattended.
  Earlier tests were reported to return without a second USB-uploaded stage,
  so a storage-stage dependency is only a hypothesis, not an explanation of
  the current regression.
* Only the device descriptor was fetched. Full enumeration, configuration,
  serial data, USB mass storage, and sustained USB traffic are not implemented
  or validated.
* SuperSpeed and the USB/DP combo PHY path are not initialized or validated;
  the successful USB2 diagnostic explicitly disables the U3 port. OHCI and
  keyboard input are untested.
* The SRAM regions and cache/firewall handling are experimental. The
  diagnostic firewall relaxation exposes more SRAM than necessary and is not
  a production policy. Cold-boot behavior, DDR training, and handoff to later
  firmware are untested.

`build/pre-reset-order.bin` is a separate minimal reset probe.
It clears RK3588 `SOC_CON1` before setting the download flag, matching the
order in the referenced U-Boot discussion, and issues the same global reset.
The existing demos write those two registers in the opposite order.
One run of this minimal probe returned to Mask ROM and a USB descriptor
probe succeeded (device number 112 to 113). A corresponding minimal probe
with the original register order also returned to Mask ROM (113 to 114).
This does not implicate the register order: both worked in these single
runs without display or xHCI initialization, whereas recent display-only
and combined runs did not reappear. Display setup or another initial-state
difference is a candidate, not a proven cause.

## Genbook USB-A

The upstream Genbook device tree identifies `usb_host1_xhci` as the USB-A
port. RK3588 maps this DWC3 controller at `0xfc400000`; its device tree
associates it with USB2 PHY1 and USB/DP combo PHY1 (`0xfed90000`). The board
schematic shows USB30_OTG1 D+/D− going to USB-A and the SuperSpeed signals
passing through U68, a TUSB522P-compatible redriver. USB-A is not the USB-C
Mask ROM connection, even though its SoC SuperSpeed PHY is a USB/DP combo PHY.

The upstream board device tree describes two active-high supply controls:
GPIO1_D5 for `vcc5v0_usb` and GPIO1_A7 for the downstream
`vcc5v0_usb_host0` / `vcc5v0_usb30_host`. Confirm the actual signal levels
and power path in the target experiment rather than assuming the firmware
left them enabled. U-Boot additionally sets `snps,dis_u3_susphy_quirk`
for USB-A.

USB2 and SuperSpeed are separate paths. A basic USB serial adapter may only
exercise USB2, so enumerating it would establish the xHCI controller's USB2
path, not SuperSpeed or the redriver/USB3 PHY path. A SuperSpeed device is
needed to validate that path independently.

## Remaining work

1. Diagnose black-panel and automatic-reset failures, and verify repeatability.
2. Verify USB-A supply and power-domain/clock/reset behavior on cold boot.
3. Prove SRAM reservations, DMA/cache handling and safe firewall policy; extend
   the descriptor diagnostic into a general host implementation as needed.
4. Separately initialize combo PHY1 and verify SuperSpeed with a suitable
   USB3 device. Investigate the redriver and the U-Boot suspend-PHY quirk.
5. Bring up the keypad's separate USB2 host/OHCI path afterward; the upstream
   device tree identifies `usb_host0_ohci` for the keypad.

Any firewall relaxation is diagnostic and must not be treated as a production
security policy. DDR training and handoff with USB initialized are untested.
TinyUSB provides an OHCI driver but does not currently provide an upstream
xHCI host driver; an xHCI integration would need a driver and platform port.

The edk2-rk3588 project is another reference for platform bring-up: see
`edk2-rockchip/Silicon/Rockchip/Drivers/UsbHcdInitDxe/UsbHcd.c` and
`edk2-rockchip/Silicon/Rockchip/RK3588/Drivers/UsbDpPhyDxe/UsbDpPhyDxe.c`.
Its UEFI environment and board assumptions must be adapted to pre-DDR SRAM,
not assumed to apply unchanged. DWC3/PHY setup is distinct from the xHCI host
driver and USB enumeration.

## Initial RAM probe

With a USB serial device plugged in, `build/pre-usb-probe.bin` ran before
DDR and requested reset. The first probe enabled the two board DTS supply
GPIOs. GPIO1 external readback was `0xc302d18c` before and `0xe302d18c`
after; direction readback showed A7 and D5 configured as outputs. This
confirms GPIO levels, not actual VBUS voltage.

A second run read DWC3 `GSNPSID=0x5533300a`, xHCI capability
`0x01100020`, and `HCSPARAMS1=0x02000140` at `0xfc400000`. No host
initialization or USB transfers were performed, so device detection and
enumeration remain untested. Both runs requested reset; neither intentionally
wrote persistent storage. Some UART output contained spurious characters.

## USB2 PHY and DWC3 host-mode probe

`build/pre-xhci-probe.bin` is a separate diagnostic variant. It configures
USB2 PHY1 and DWC3 host mode, referencing the Linux RK3588 PHY driver and
EDK2 DWC3 setup, then reads xHCI port registers. With the serial adapter
plugged in, it reported `GCTL=0x30c11004`, `USBSTS=0x00000011`,
`PORTSC1=0x000206e1` and `PORTSC2=0x000002a0`. Port 1 has current-connect
status set and speed ID 1 (full-speed); this is consistent with, but does not
identify, the plugged-in adapter. The xHCI controller was halted; there were
no DMA rings, device enumeration, or transfers. The run requested reset.
SuperSpeed combo PHY initialization is not implemented in this test.

## SRAM xHCI ring experiment

`build/pre-xhci-ring.bin` adds a diagnostic command/event ring at
`0xff0d0000` through `0xff0d5fff`, including one required 4 KiB scratchpad.
It temporarily narrows the SYSMEM firewall region as in the framebuffer
test and performs cache maintenance. This exposes more SRAM than the DMA area
and is not a production security policy. The area is experimental and not
a proven Boot ROM reservation; do not run it with the framebuffer.

The controller successfully completed a no-op command (completion code 1),
reset USB2 port 1, and completed Enable Slot for slot 1 (completion code 1).
This establishes command/event ring DMA and a port reset, not successful
enumeration. An Address Device command was submitted using 64-byte contexts,
but no completion event was observed within the bounded wait, including after
adding a reset-recovery delay. A later run allowed two seconds for device
startup and successfully completed Address Device with BSR set (configure the
contexts without issuing SET_ADDRESS), but actual SET_ADDRESS still produced
no observed completion. Repeating with a PHY reset after resume gave the same
result.

Explicitly disabling the uninitialized SuperSpeed port via USB3OTG1 GRF
`0xfd5ac034 = 0xffff0188` changed the result: SET_ADDRESS completed with
code 1, and a GET_DESCRIPTOR(Device) control transfer also completed with
code 1. The returned 18 bytes, as little-endian words, began
`01100112 080000ff 75231a86 02000264 00000100`: USB device VID:PID
`1a86:7523` (WCH/QinHeng CH340 family). This establishes a USB2 control
transfer, not SuperSpeed or serial class traffic. The observed MFINDEX
remained zero; its significance is not yet understood.

The test stops the controller and requests Mask ROM reset; it does not write SPI
or eMMC. The xHCI setup is a narrow one-device diagnostic, not a general
host stack; it relies on inherited clock/power state and an experimental
SRAM reservation. SuperSpeed still needs combo PHY initialization and a
SuperSpeed device.

The image can be built and sent using the same commands below with
`pre-xhci-probe.bin` substituted for `pre-usb-probe.bin`. The USB2 PHY and
DWC3 programming have been exercised in Mask ROM runs; inherited clock, reset,
and power-domain state must not be assumed on a cold boot.

```sh
make -C demo/sram-fb build/pre-usb-probe.bin
python3 tools/usbip-maskrom.py --host 192.168.1.217 --busid 5-1 \
  --ddr demo/sram-fb/build/pre-usb-probe.bin --first-only
```

## Combined framebuffer and xHCI test

`build/pre-usb-fb.bin` runs the display and the USB2 descriptor experiment
together before DDR. The framebuffer reserves `0xff0d0000`–`0xff0dffff`,
with a 256-byte guard immediately afterward; the xHCI diagnostic DMA region
is `0xff0e1000`–`0xff0e6fff`. Compile-time checks reject overlap with the
framebuffer/guard and an end beyond 1 MiB SRAM; neither region is a proven
Boot ROM reservation.

One RAM-loaded run enabled eDP video, completed xHCI SET_ADDRESS and
GET_DESCRIPTOR with success, and read the same `1a86:7523` descriptor.
Framebuffer guards remained intact in the CPU view, and VOP raw IRQ values
after USB matched the earlier values (`sys0=0x4`, `sys1=0x104`). The demo
updates its display with `USB DESCRIPTOR OK` on success, then requests reset
to Mask ROM. However, the user reported that the panel was black during this
run. On subsequent
attempts, USB/IP reported the device unavailable after the reset message;
the user reported it did not return to Mask ROM. The message precedes the
reset register writes and is not evidence that reset completed. The combined
image now logs xHCI halt status and a marker immediately before global reset.

The instrumented combined test again read the descriptor, reported xHCI
halted (`USBSTS=0x1011`), and reached the marker immediately before the
global-reset write, but did not reappear on USB/IP. The user again saw a
black panel. A subsequent build alternates its framebuffer for two seconds
before USB setup and for eight seconds after it. The user reported the panel
was black throughout, including before USB initialization. A subsequent
build starts with the exact display-only text and logs framebuffer pixel
counts. Its UART reported a successful USB descriptor read and the user
confirmed the panel worked, but the colours were orange and white.
This is one successful combined run, not proof of the cause of earlier black
screens or of repeatability. The backlight was reported always on.

`build/pre-usb-fb-stop.bin` additionally disables ESmart2 framebuffer fetch
and waits 50 ms before reset. One run read the USB descriptor successfully
and reported ESmart2 control `0x20` (enable bit clear), but the board again
did not reappear on USB/IP. Clearing that enable bit alone did not fix the
reset in this run; it does not establish whether all VOP transactions drained.
`build/pre-usb-fb-fw.bin` also saved the incoming SRAM firewall region
(`0xffff0000`) and restored it after disabling ESmart2. In one run the CH340
descriptor read succeeded and the restored value read back correctly, but
the device again failed to reappear on USB/IP. Firewall-region restoration
plus this ESmart2 disable did not fix the reset in that run.
`build/pre-usb-fb-restore.bin` additionally restored GPIO0_A0's incoming
data and direction, since board setup labels it as the Type-C 5 V enable.
That run also failed to reappear on USB/IP, and the user saw a black panel.
GPIO0_C4's direction read back as input in that run, versus output in an
earlier visible run. The GPIO0 clock was previously inherited; the next build
explicitly enables the PMU GPIO0 and IOC clocks. The gates read as enabled
before and after that change, while GPIO0_C4 still read as input and the
panel was black. A later build explicitly writes GPIO0_C4's output data and
direction after board setup: both read back high, the user confirmed the
panel was visible, and the CH340 descriptor transfer succeeded. That one
run still did not return automatically to Mask ROM. The reason for the
earlier GPIO0_C4 state is not yet established.
`build/pre-usb-fb-clocks.bin` additionally saves and restores the incoming
PLL mode (`0x104`) and VP2 clock selection (`0x1`) after disabling display
DMA. A run read the USB descriptor successfully and both clock values read
back as restored, but USB Mask ROM still did not reappear. This does not
prove every display-related clock or PLL register was restored.
The user also confirmed the panel was visible in the clock-restoration run.
`build/pre-usb-fb-keep-usb0.bin` skips driving GPIO0_A0 entirely instead of
restoring it at the end. The descriptor read succeeded, xHCI halted, and the
reset marker printed, but USB/IP still could not import the device after
the 25-second capture window. The Type-C enable write is therefore not
necessary to reproduce this failure. The run's UART log is
`build/pre-usb-fb-keep-usb0.uart.log`.
The user confirmed the panel was visible with that variant.
`build/pre-usb-fb-reset2.bin` changes the final reset to the RK3588 TRM's
second global reset (`CRU + 0x0c0c = 0xeca8`; preserves GRFs and GPIOs).
The UART log (`build/pre-usb-fb-reset2.uart.log`) confirms the descriptor
read, xHCI halt, and pre-reset marker. USB/IP still returned `status=4`
after the capture window, so neither global-reset path has been verified
to return to USB Mask ROM after the combined test. An import failure does
not distinguish a hardware reset failure from a USB re-enumeration/export
failure; USB host-side logs would help distinguish those cases.

### TF-A reset comparison

[EDK2's RK3588 ResetSystemLib](https://github.com/edk2-porting/edk2-rk3588/blob/2f3f8265590f77901ac6a1af5c963f957a844158/edk2-rockchip/Silicon/Rockchip/RK3588/Library/ResetSystemLib/ResetSystemLib.c)
writes `0xef08a53c` to PMU0_GRF_OS_REG8, clears the reset width in
PMU1GRF_SOC_CON1, then requests PSCI `SYSTEM_RESET`. Its comment says the
download flag did not persist with BL31's `0xffff` reset width.
The pinned [TF-A `rockchip_soc_soft_reset()`](https://github.com/ARM-software/arm-trusted-firmware/blob/51d8794cc2b52e8df842ab2d2b6e1326a80da735/plat/rockchip/rk3588/drivers/pmu/pmu.c#L1323-L1350)
prepares the PLL modes and CPU/DSU clock selectors, executes `dsb`/`isb`,
then requests the **first** global reset. Restoring the saved VP2 clock
and PLL mode in the previous test is not equivalent to this sequence.

`build/pre-usb-fb-atf-reset.bin` adds those TF-A clock writes to the
`keep-usb0` combined test. It logs the download flag, reset width, and
inherited CRU reset routing before changing the clocks. It does not use
PSCI (the payload already runs at EL3, without BL31), and deliberately
leaves [TF-A's separate reset-init routing and output setup](https://github.com/ARM-software/arm-trusted-firmware/blob/51d8794cc2b52e8df842ab2d2b6e1326a80da735/plat/rockchip/rk3588/drivers/soc/soc.c#L63-L84)
out of this comparison. The pre-reset marker precedes the clock writes;
only a fresh USB Mask ROM descriptor verifies return.

Hardware run from Mask ROM device 122: the UART recorded a successful
CH340 descriptor read and xHCI halt, intact framebuffer guards, download
flag `0xef08a53c`, reset width `0`, and inherited `CRU_GLB_RST_CON = 0`.
The pre-reset marker printed, but the follow-up USB/IP import returned
`status=4` after the 25-second capture. The clock sequence alone did not
produce a verified Mask ROM return. The user confirmed the panel was
visible during the test. After manual recovery, a fresh USB descriptor
read succeeded as device 123. Logs are
`build/pre-usb-fb-atf-reset.uart.log` and
`build/pre-usb-fb-atf-reset.usbip.log`. TF-A initializes reset routing to
`0xffdf`, unlike the inherited value here; this is a separate difference,
not evidence that reset routing caused the failure. Capture host-side
USB logs with a positive control before changing that routing.

The user reported that the device was absent on the USB/IP host itself after
the combined failure. The supplied `usbip-host 5-1` messages (`device removed?`,
`recv a header, 0`, `lock for reset`) describe the old connection and do not
show a fresh enumeration or prove that the SoC reset.

`build/pre-fb-atf-control.bin` keeps the combined display and TF-A reset
path but skips the xHCI helper, substituting its two-second startup wait.
From Mask ROM device 124 it reached the reset marker with flag `0xef08a53c`,
reset width `0`, and routing `0`, but USB/IP again returned `status=4` after
the 25-second capture. xHCI initialization is not required to reproduce the
failure. This control still runs board GPIO, display clocks, power domains,
and SRAM firewall setup; it does not isolate which of those matters. Logs:
`build/pre-fb-atf-control.uart.log` and `build/pre-fb-atf-control.usbip.log`.

The previously successful UART/timer-only `build/pre-reset-baseline.bin`
was retested without rebuilding or touching the board after upload.
USB/IP first imported device 125; after the 25-second capture it imported
device 126 and successfully read a fresh `2207:350b` descriptor. This
confirms automatic Mask ROM return still works on the current setup.
The baseline uses the direct first global reset without TF-A clock writes,
so this comparison does not isolate one display register or clock change.
Logs: `build/pre-reset-baseline-device125.uart.log` and
`build/pre-reset-baseline-device125.usbip.log`.

### 320×200 indexed-color follow-up

See [indexed-color bring-up notes](bpp08-notes.md) for the consolidated
investigation and exact working register sequence.

`build/pre-usb-fb-bpp08.bin` changed palette entry 0 from `0x01000000`
to `0x00000000`. The user still saw orange and white and reported a
skipped pixel. xHCI succeeded and Mask ROM returned (device 9 → 10).

`build/pre-usb-fb-bpp08-swatches.bin` adds nine fixed palette swatches
and one-source-pixel horizontal and vertical rulers. xHCI and Mask ROM
return passed (device 10 → 11). UART read back LUT selection `0x50`
and ESmart2 control `0x14`, but every tested LUT address returned
`0x00d34c43`. Those reads cannot verify the LUT contents; whether the
aperture supports readback remains unknown. On a repeat run (device
11 → 12, xHCI and Mask ROM verified again), the user saw distinct
colored blocks and both the horizontal and vertical stripe rectangles.
The user did not recall any black swatch; exact colors in order and
stripe spacing were not recorded.
Logs use the `pre-usb-fb-bpp08-device9` and
`pre-usb-fb-bpp08-swatches-device10` basenames; the repeat uses
`pre-usb-fb-bpp08-swatches-repeat`.

The pre-jack source snapshot's README records an earlier black-and-white
320×200 pre-DDR checkerboard. Its saved `select_bpp()` already uses the
same `0x01000000`/`0xffffffff` palette and the same scaling registers as
the later orange-and-white combined baseline. The saved palette words
alone therefore do not explain the difference. RK3588 TRM Part 2,
chapter 7 confirms `BPP08 = 0x10`, ESmart2 LUT selection and enable in
`SYS_CTRL_LUT_PORT_SEL`, the window LUT enable in `ESMART_CTRL0`, and
the `0x6000–0x63ff` aperture. Those definitions do not specify the
palette's channel packing. For a controlled follow-up, fill all 256
entries with the same candidate word so an index or scaler error
cannot change the expected color. Compare the earlier display-only
setup with the combined setup and use the pixel rulers separately.

The uniform-palette comparison ran with `build/pre-usb-fb-bpp08-flat-control.bin`
(xHCI skipped, device 12 → 13) and `build/pre-usb-fb-bpp08-flat.bin`
(CH340 descriptor succeeded, device 13 → 14). Both returned to Mask ROM,
verified by fresh descriptors. Their final four two-second phases filled
all entries with `0x00000000`, `0x01000000`, `0xff000000`, and
`0xffffffff` in that order. UART confirms the writes ran, not that the
colors changed. The user saw orange and white with blank vertical lines
in both runs, so xHCI is not needed to reproduce the artifact.

`build/pre-usb-fb-bpp08-scale-control.bin` then compared centered 1× and
5× output without xHCI or changes to the 320×200 framebuffer, first
with all-zero LUT entries and then all-ones. UART logged all four
phases, and a fresh descriptor verified Mask ROM return (device 14 → 15).
The user reported orange and white with vertical blank lines at both
sizes and confirmed the text stayed visible through every phase. Scaling
is not required to reproduce the symptom, and the uniform palette was
not reflected in the displayed image.

`build/pre-usb-fb-bpp08-preload.bin` fills the table with `0xffffffff`
while lookup is disabled, then enables lookup and scanout without any
further LUT writes. It still draws and inverts the text in SRAM: if
both indices map to white, the text should not be visible. Mask ROM
returned (device 15 → 16), and the user confirmed a solid white rectangle.

`build/pre-usb-fb-bpp08-text.bin` uses the same preload sequence with
the original black and white entries (`0x01000000` and `0xffffffff`).
The user confirmed black-and-white text at 320×200 with 5× scaling.
The same run read the CH340 descriptor (`1a86:7523`) and returned
automatically to Mask ROM (device 16 → 17, fresh `2207:350b` descriptor).
The working change is to load the palette with lookup disabled, order
the writes before enabling lookup, and leave the palette unchanged
during scanout. This does not establish the full LUT encoding or
independently verify stripe spacing. Logs share the image basenames.

### Direct RGB565 combined demo

`build/pre-usb-fb-rgb565.bin` bypasses the indexed palette. In its first
RAM-only run, UART reported successful eDP enable, ESmart2 RGB565 format
and 112-word stride, intact CPU-view guards, and a successful CH340
descriptor read (`1a86:7523`). Automatic Mask ROM return was verified by
a fresh `2207:350b` descriptor (device 8 → 9). The user confirmed the
panel output worked.

Logs: `build/pre-usb-fb-rgb565-device8.uart.log` and
`build/pre-usb-fb-rgb565-device8.usbip.log`.

### Direct-reset display checkpoints

See [PMU memory-repair and Mask ROM reset investigation](bisr-reset-notes.md)
for the consolidated evidence, source references, and follow-up plan.

The `build/pre-display-reset-N.bin` variants skip xHCI and use the UART
baseline's direct first global reset (no TF-A clock sequence).

* **1 — board GPIO/PWM only:** automatically returned, device 126 → 127;
  fresh `2207:350b` descriptor verified.
* **2 — add the SRAM firewall change and initial power-domain setup:**
  reached the reset marker and read back the restored firewall value
  `0xffff0000`, but USB/IP failed to import after 21 seconds. This
  reproduces the failure before VOP, eDP, or xHCI setup.
* **3/4 — add VOP/eDP:** built, not run; stopped after checkpoint 2.
* **5 — firewall only (with restore):** returned automatically, device 2 → 3,
  with a fresh `2207:350b` descriptor.
* **6 — power-domain initialization only:** reached the reset marker, but
  USB/IP import failed after 22 seconds. No firewall, VOP registers, eDP,
  or xHCI were touched. The PMU init routine is sufficient to reproduce
  the failure on top of the board GPIO/PWM baseline.
* **7 — memory-repair configuration only:** from device 4, reached the
  reset marker but USB/IP import failed after 18 seconds. This checkpoint
  writes `0xffffffff` to `PMU_BISR_CON1–3` at PMU + `0x8204–0x820c` and
  returns before automatic bus clock gating or explicit domain power-up.
  Those later steps are not required to reproduce the failure.
* **8–11:** not run; stopped at checkpoint 7.
* **12 — PMU init without the three BISR writes:** retains bus clock gating
  and all four domain power-ups. The combined counterpart is
  `build/pre-usb-fb-no-bisr.bin`, based on `pre-usb-fb-keep-usb0` with only
  the BISR writes omitted. The PMU-only omission test has not run.
  The **combined omission image** ran from device 5, reported successful
  eDP enable and CH340 descriptor read (`1a86:7523`), halted xHCI and kept
  both CPU-view framebuffer guard checks intact. It then returned
  automatically as device 6, verified by a fresh `2207:350b` descriptor.
  The user confirmed readable panel text, verifying all three outcomes
  in the same pre-DDR run.
  Logs: `build/pre-usb-fb-no-bisr.uart.log` and
  `build/pre-usb-fb-no-bisr.usbip.log`.
* **13 — BISR writes followed by restore:** repeats stage 7 with a save
  and restore of the three incoming controls before reset. Readback went
  from `0x0001 / 0xff80 / 0x01ff` to `0xffff` in all three registers,
  then back to the incoming values. Mask ROM returned automatically
  (device 6 → 7; fresh `2207:350b` descriptor). This suggests that leaving
  the extra enables set matters more than merely having written them.
  It does not identify the responsible bit or the point where reset or
  Boot ROM USB bring-up fails. No restore test with domains or display
  active has been run.

UART and USB/IP logs use the corresponding `pre-display-reset-N` basename.

### Combined-test caveats

A later display-only comparison (without xHCI setup) visibly worked, but the
user reported orange and white rather than black and white. Its reset message
was printed, but the USB/IP device was unavailable afterward. The display-only
result makes a combined-image or initial-state difference plausible; it does
not establish the cause of the black combined panel or the reset failure.

```sh
make -C demo/sram-fb build/pre-usb-fb.bin
python3 tools/usbip-maskrom.py --host 192.168.1.217 --busid 5-1 \
  --ddr demo/sram-fb/build/pre-usb-fb.bin --first-only
```

The same non-production SRAM firewall relaxation is used. The combined test
does not demonstrate SuperSpeed, continuous USB transfers, DDR training, or
handoff to later firmware.

## References

* [Genbook schematic](https://s1.danielc.dev/man/rk3588/coolpi-notebook-v20-schematic.pdf)
* [Linux Genbook device tree](https://github.com/torvalds/linux/blob/master/arch/arm64/boot/dts/rockchip/rk3588-coolpi-cm5-genbook.dts)
* [RK3588 controller and PHY device tree](https://github.com/torvalds/linux/blob/master/arch/arm64/boot/dts/rockchip/rk3588-extra.dtsi)
* [Linux USB/DP PHY driver](https://github.com/torvalds/linux/blob/master/drivers/phy/rockchip/phy-rockchip-usbdp.c)
* [Linux USB2 PHY driver](https://github.com/torvalds/linux/blob/master/drivers/phy/rockchip/phy-rockchip-inno-usb2.c)
* [U-Boot Genbook USB quirk](https://github.com/u-boot/u-boot/blob/master/arch/arm/dts/rk3588-coolpi-cm5-genbook-u-boot.dtsi)
* [edk2-rk3588](https://github.com/edk2-porting/edk2-rk3588)
