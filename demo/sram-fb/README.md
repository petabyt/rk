# Genbook SRAM framebuffer test

`build/sram-fb-pre-ddr.bin` is an experimental first-stage wrapper. It runs
the same display experiment on the incoming Boot ROM stack *before* DDR,
then requests a reset instead of entering the embedded vendor DDR binary. Its
inherited stack and ROM SRAM workspace are not mapped: its collision check
and linker assertions only catch obvious overlaps. It reuses SGRF, power,
clock and eDP setup intended for post-DDR; early side effects and hangs remain
possible. Do not infer survival through DDR training from this test.

**Reset caveat:** software reset has recently failed to return the board to
USB Mask ROM, requiring manual recovery. The `0xef08a53c` download-mode flag
may require cooperation from the next storage boot stage; it is not proven to
make Boot ROM enter download mode directly. A reset may therefore boot existing
storage and run code outside the RAM experiment. Avoid unattended reset tests
until this behavior is understood.

The pre-DDR test narrows system-memory firewall region 0 by writing zero to
`0xfe038000`, following the region encoding in RK3588 TF-A. At Mask ROM entry
the observed region covers the whole 1 MiB SRAM; after narrowing it, the VOP
AXI bus-error bit cleared. This changes the security exposure of SRAM and is
only a temporary diagnostic configuration, not a production security policy.
The 320x200 8BPP pre-DDR test displayed an inverting black-and-white checkerboard
against a black background on the Genbook panel; the VOP AXI bus-error bit was
clear. An initial palette produced orange and white. The current black entry
`0x01000000` works visually, but the exact LUT encoding is not yet verified.

The separate post-DDR test RAM-loads the vendor DDR binary followed by the
second stage. Neither path intentionally writes persistent storage.

### Combined pre-DDR display, xHCI and reset

The verified 320×200 indexed-color image is `build/pre-usb-fb-bpp08-text.bin`.
It loads the black-and-white palette before enabling lookup and displays
the text at 5× scale. In the same run it read the CH340 descriptor
(`1a86:7523`) and returned automatically to USB Mask ROM.
See [indexed-color bring-up notes](bpp08-notes.md) for the register
sequence, experiment results, and reproduction steps.

```
make -C demo/sram-fb build/pre-usb-fb-bpp08-text.bin
```

The hardware-tested `build/pre-usb-fb-no-bisr.bin` returned to USB Mask ROM
automatically and read the USB-A device descriptor, but the indexed text
was reported as orange and white. For a black-and-white comparison, build
the direct RGB565 variant:

```
make -C demo/sram-fb build/pre-usb-fb-rgb565.bin
```

Use `build/pre-usb-fb-rgb565.bin` in place of the pre-DDR image below.
It bypasses the palette and scales 224×140 to the same centered 1600×1000
area. Its 62,720-byte framebuffer fits the existing SRAM reservation;
the xHCI DMA layout and reset sequence are unchanged. The first hardware
run read the CH340 descriptor (`1a86:7523`) and returned automatically
to Mask ROM (device 8 → 9; fresh `2207:350b` descriptor). The user confirmed
the panel output worked. See [USB bring-up notes](usb-notes.md)
for the indexed baseline and RGB565 test logs.

For the separate pre-DDR headphone-jack test, including results and caveats,
see `jack-notes.md`.

Build with `make -C demo/sram-fb`. With the Genbook in Mask ROM:

```
python3 tools/usbip-maskrom.py --host 192.168.1.217 --busid 5-1 \
  --ddr demo/sram-fb/build/sram-fb-pre-ddr.bin --first-only
```

For the post-DDR test:

```
python3 tools/usbip-maskrom.py --host 192.168.1.217 --busid 5-1 \
  --ddr img/rk3588_ddr_lp4_2112MHz_lp5_2400MHz_v1.16.bin \
  --os demo/sram-fb/build/sram-fb.bin
```

UART2 is inherited, 1500000 baud has been observed; RX is not connected.
After approximately ten seconds the demo requests reset and download mode;
automatic return to USB Mask ROM is not reliable.
SRAM `0xff0d0000` is an experimental address, not a proven reservation;
guard checks are only CPU-view checks. Palette encoding and BPP pitch remain
unverified. The current test uses `0x01000000`/`0xffffffff` LUT entries and
inverts the SRAM image once a second.
