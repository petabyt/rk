# Pre-DDR headphone-jack experiment

Sheet 10 of the [Genbook schematic](https://s1.danielc.dev/man/rk3588/coolpi-notebook-v20-schematic.pdf)
connects JP1 pin 4 (`DET`) to `HP_DET_L` and `GPIO1_B5_1V8_U`. The signal
has a 100 kΩ pull-up to VCC1V8 and a 100 nF capacitor to ground, giving a
nominal 10 ms RC time constant. Jack detection does not require audio codec
or I²S initialization.

The `JACK_TEST` variant of `demo.c` enables GPIO1's peripheral clock, selects
GPIO function and input direction for GPIO1_B5, then samples bit 13 of
`GPIO1_START + 0x70` before display initialization and before DDR training.
It retains that initial raw reading and displays it alongside a live raw
reading; live changes are also logged on UART. The live reading is not the
early boot sample.

## Observations

Two RAM-loaded Mask ROM runs gave the following early readings:

| Jack state | Raw GPIO1_B5 | Runs |
| --- | --- | --- |
| No plug | LOW (0) | 1 |
| Plug already inserted | HIGH (1) | 1 |

Both tests issued reset requests; their captures alone do not prove that
Mask ROM re-enumerated. These observations are encouraging but do
not establish reliability or explain the apparent polarity difference from
the `HP_DET_L` signal name. Keep the readings raw until the wiring, polarity,
and repeatability are verified.

Repeat both states and test live insertion and removal during a run. Also test
true cold power-on and signal/rail settling before using the early reading as
a boot decision: USB Mask ROM upload introduces an unmeasured delay and does
not represent a cold boot from storage. The nominal RC constant alone does not
establish when the GPIO state is valid.

## Build and run

From `/rk`, build the separate variant (the wrapper requires the vendor DDR
binary at the path specified in the Makefile, although this test does not run
DDR training):

```sh
make -C demo/sram-fb build/pre-jack.bin
python3 tools/usbip-maskrom.py --host 192.168.1.217 --busid 5-1 \
  --ddr demo/sram-fb/build/pre-jack.bin --first-only
```

Capture UART2 on `/dev/ttyACM5` at 1500000 baud with only one reader; RX is
not connected. The demo polls for approximately ten seconds after display
setup, then requests a reset. Recent tests have not reliably returned to USB
Mask ROM; reset may start code from persistent storage, so manual recovery may
be necessary. A USB `status=-108` at reset can occur;
use UART and panel output to assess the run. No persistent storage write is
intended. This test resets instead of handing off to DDR, so DDR-training
coexistence remains untested. The framebuffer firewall change is diagnostic,
not a production security policy; see `README.md`.
