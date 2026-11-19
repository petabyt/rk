# Pre-DDR power-key experiment: investigation

The GenBook CM5 upstream device tree describes an RK806 PMIC on SPI2,
chip select 0, with the SPI2 M2 pin group and a maximum SPI frequency of
1 MHz. It does not by itself prove the laptop power button is connected to
the RK806 PWRON pin; verify this by observing press and release.

The RK806 datasheet revision 1.4 describes register `SYS_STS` at `0x5d`,
bit 7, as a read-only live PWRON state: 1 pressed, 0 released. Register
`CHIP_NAME` at `0x5b` has upper nibble 6 for RK806 and can help check the
SPI link. Read both repeatedly; do not configure regulators or clear PMIC
interrupts. A plausible chip ID alone does not prove the key wiring or that
the state read is reliable.

An eventual experiment should sample before display initialization, timestamp
the first successful read relative to entry using the initialized 24 MHz
counter, and preserve the sample for display and UART. It should also poll
after display setup so a user can verify press and release, without confusing
that later result with the early boot decision. A counter started in the
payload measures time since payload entry, **not** power-on or Boot ROM time.
Mask ROM USB upload also adds an unmeasured delay and is not representative
of a cold boot from SPI or eMMC.

Do not hold the power button for several seconds: the PMIC can force power-off
or reset on a long press. Keep tests RAM-loaded and retain the automatic
return to Mask ROM. PMIC SPI transactions and pin muxing still need a
verified, bounded implementation; no power-key demo is implemented yet.

References:

* https://github.com/torvalds/linux/blob/master/arch/arm64/boot/dts/rockchip/rk3588-coolpi-cm5.dtsi
* https://rockchip.fr/RK806%20datasheet%20V1.4.pdf, sections 4.1.8–4.1.9 and SYS_STS register
* https://github.com/torvalds/linux/blob/master/drivers/spi/spi-rockchip.c
