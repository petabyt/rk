# RK3588 pre-DDR reset and memory-repair investigation

## Result

On the Genbook, a RAM-loaded pre-DDR image demonstrated readable eDP
text, a USB-A xHCI `GET_DESCRIPTOR` from a CH340 (`1a86:7523`), and
automatic return to USB Mask ROM. The working image,
`build/pre-usb-fb-no-bisr.bin`, leaves three PMU memory-repair controls at
their inherited values. It still runs the usual power-domain bring-up
and does not power the domains down before reset.

The strongest control applied the same three writes that reproduced the
failure, then restored the incoming values before resetting. Mask ROM
returned. This points to the extra repair enables being left set at
reset. It does **not** identify the responsible bit or establish whether
the SoC failed to reset, Boot ROM failed to reach USB, or USB failed to
enumerate for another reason.

## Evidence

Return was verified by a fresh `2207:350b` device descriptor on USB/IP
bus ID `5-1`. A UART reset marker only proves the payload reached that
point. In failed runs the host also reported the device absent locally;
the `usbip-host` messages described loss of the old connection, not a
new enumeration. Device numbers below are local to each test series.

| RAM image in `build/` | Change or control | Result |
| --- | --- | --- |
| `pre-reset-baseline.bin` | UART and timer only; direct first global reset | Returned, 125 → 126 |
| `pre-display-reset-1.bin` | Board GPIO/PWM, no firewall, PMU domain setup, or display controller | Returned, 126 → 127 |
| `pre-display-reset-2.bin` | Added SRAM firewall change and PMU init; restored firewall before reset | No return observed |
| `pre-display-reset-5.bin` | Firewall change and restore, no PMU init | Returned, 2 → 3 |
| `pre-display-reset-6.bin` | PMU init, no firewall change or display controller | No return observed |
| `pre-display-reset-7.bin` | Only the three BISR writes added to the GPIO/PWM baseline; no automatic bus clock gating or explicit domain power-up | No return observed |
| `pre-usb-fb-no-bisr.bin` | Full display + xHCI, omitting only the three BISR writes relative to `pre-usb-fb-keep-usb0.bin` | Readable panel confirmed; CH340 descriptor read; returned, 5 → 6 |
| `pre-display-reset-13.bin` | Same BISR enable writes as stage 7; restore and verify inherited values before reset | Returned, 6 → 7 |

The stage 13 UART log recorded these low-halfword values:

| PMU register | Offset | Incoming | After enable | Before reset |
| --- | --- | --- | --- | --- |
| `PMU_BISR_CON1` | `0x8204` | `0x0001` | `0xffff` | `0x0001` |
| `PMU_BISR_CON2` | `0x8208` | `0xff80` | `0xffff` | `0xff80` |
| `PMU_BISR_CON3` | `0x820c` | `0x01ff` | `0xffff` | `0x01ff` |

The high halfword is a write mask, not part of the retained value. The
restore uses `0xffff0000 | saved_low_halfword`; it does not clear the
Boot ROM's inherited repair enables.

Earlier combined variants tried stopping ESmart2, restoring the SRAM
firewall and display clock selections, leaving GPIO0_A0 untouched,
using the second global reset, and adding TF-A's clock preparation
before the first global reset. None verified a return while the three
BISR writes remained. The TF-A reset variant also failed with xHCI
skipped. See [USB bring-up notes](usb-notes.md) for the chronology and
UART/USB-IP log names.

## References and interpretation

- **RK3588 TRM Part 1, chapter 7, §7.5.3 (pp. 1269–1270):**
  the documented hardware-repair flow enables repair for the specific
  domain, powers it up, then waits for completion in `PMU_BISR_STS4/5`.
  Register definitions for `PMU_BISR_CON1–3` begin on pp. 1238–1242.
  The blanket writes enable additional blocks beyond the ones the demo uses.
- **[TF-A RK3588 `rockchip_pmu_pd_init()`](https://github.com/ARM-software/arm-trusted-firmware/blob/51d8794cc2b52e8df842ab2d2b6e1326a80da735/plat/rockchip/rk3588/drivers/pmu/pmu.c#L1375-L1388):**
  writes the same three values during BL31 initialization. That later
  boot phase and its domain bring-up sequence differ from this SRAM demo.
- **[TF-A reset initialization](https://github.com/ARM-software/arm-trusted-firmware/blob/51d8794cc2b52e8df842ab2d2b6e1326a80da735/plat/rockchip/rk3588/drivers/soc/soc.c#L63-L84)**
  programs global reset routing to `0xffdf`; the pre-DDR demo observed
  `0x0000`. TF-A separately
  [prepares clocks before the first global reset](https://github.com/ARM-software/arm-trusted-firmware/blob/51d8794cc2b52e8df842ab2d2b6e1326a80da735/plat/rockchip/rk3588/drivers/pmu/pmu.c#L1323-L1350).
  The routing difference has not been isolated experimentally.
- **[edk2-rk3588 ResetSystemLib](https://github.com/edk2-porting/edk2-rk3588/blob/2f3f8265590f77901ac6a1af5c963f957a844158/edk2-rockchip/Silicon/Rockchip/RK3588/Library/ResetSystemLib/ResetSystemLib.c):**
  sets the Boot ROM download flag `0xef08a53c`, clears the PMU1GRF reset
  width so the flag can survive, then requests PSCI `SYSTEM_RESET`. The
  pre-DDR image is already at EL3 without BL31 and uses the first CRU
  global reset directly instead of calling PSCI.

A plausible mechanism is that extra repair enables change what the PMU
waits for during reset or the next power-up. The tests did not observe
such a wait directly. The isolated failure does not require display DMA,
xHCI, or an explicit domain power-up, so powering down the display
domains would not be the first workaround to test.

## Where to pick up

1. Preserve the known-good omission image and repeat the UART baseline
   as a positive control. Keep reset experiments RAM-only; no SPI or eMMC
   writes. Pair UART with host-side USB logs and keep manual recovery
   separate from the automatic-return observation window.
2. With the stage 7/13 setup, enable only bits that differ from the
   incoming values, one register at a time. If a register reproduces the
   failure, narrow to documented domain bits and observe `BISR_STS4/5`
   and power status. Don't assume another boot inherits the same values.
3. Seek independent evidence of a reset or Boot ROM entry before
   concluding that the PMU sequencer hangs. Compare reset routing as a
   separate variable rather than importing the rest of TF-A's init at once.
4. If repair is needed for later handoff, test targeted domain repair
   or save/restore in a separate combined image. Restore with VOP, eDP,
   and xHCI active has not been tested; omission in this diagnostic is
   not a production recommendation.

Source entry points: `demo.c` (display checkpoints and reset),
`../../src/rk3588/pmu.c` (domain bring-up and BISR writes), `probe.c`
(UART baseline), and `Makefile` (variant targets).
