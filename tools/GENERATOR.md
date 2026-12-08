# Boot code and device tree generator specification

## Purpose and status

`tools/boot_code_generator.py` converts Linux RK3588 and RK3588S device tree
blobs (DTBs) into an experimental minimal firmware device tree source (DTS)
and a board-specific C source file. The long-term goal is to generate board
initialization comparable to `src/devices/genbook.c` and
`src/devices/genbook.dts`, using hardware information from the input DTB rather
than hardcoded board-specific values.

**The current output is a draft, not working firmware.** Generated C contains
an unconditional `#error`, and candidate GPIO and pinmux calls are disabled
with `#if 0`. Device trees describe hardware and relationships; they do not
necessarily specify firmware initialization order, operating modes, or all
required timing. Generated code must be reviewed and validated on the target
board before use.

## Inputs and invocation

The generator requires Python 3 and accepts exactly one input mode:

```sh
# Process one DTB.
python3 tools/boot_code_generator.py \
  --dtb bin/rk3588-dtbs/coolpi/arm64-rockchip-rk3588-cpcm5-genbook.dtb \
  --output src/devices

# Recursively process a directory of DTBs.
python3 tools/boot_code_generator.py \
  --dtbs bin/rk3588-dtbs --output /tmp/opencode/generated

# Build DTBs in a Linux source tree, then scan its Rockchip DTB directory.
python3 tools/boot_code_generator.py \
  --linux /path/to/linux --output /tmp/opencode/generated
```

`--linux` runs `make -C <linux> ARCH=arm64 dtbs`; it requires a configured
Linux tree and its build dependencies. The other modes read existing DTBs and
do not require `dtc` to generate files. The parser supports DTB format version
17 or later and rejects malformed or unsupported input. Only trees whose root
compatible list contains `rockchip,rk3588` or `rockchip,rk3588s` are emitted.
A node is treated as enabled when its status is absent, `ok`, or `okay`, and
all its ancestors are enabled.

## Outputs

For each accepted DTB the tool writes `<name>-generated.dts` and
`<name>-generated.c` to the output directory. The name is normally the input
filename without `.dtb`; recognized Genbook inputs use `genbook`. Directory
scans preserve input subdirectories. Duplicate output names within one scan
cause an error. **Existing output files are overwritten without prompting**;
use a separate output directory to protect hand-edited files. No JSON files
are generated, and existing JSON files are not deleted.

The DTS includes `src/rk3588/rk3588.dtsi` using a relative path calculated for
the output directory. Moving the generated DTS can invalidate that include.
The current subset contains the root model and enabled CW2015 batteries on
enabled compatible Rockchip I²C buses, with their addresses. It is not a full
copy of the Linux tree and is not a complete board description.

The C output currently contains:

- A shared RK3588 firmware-call and hardware-setup scaffold, including DTB
  loading and memory-map calls. The screen list is empty until display setup is
  implemented; the model is copied into the bounded product field.
- A best-effort pin report for selected display, USB, battery and storage
  devices and their dependencies, produced by `tools/rk3588_pins.py`.
- Candidate GPIO enable, IOMUX and PWM calls derived from supported fixed
  regulator, PWM-backlight, display and CW2015 bus bindings. For recognized
  Genbook inputs these calls are emitted live (no `#if 0` and no `#error`);
  for every other board they are disabled with `#if 0` behind a build-blocking
  `#error`.
- Backlight PWM calls use `pwm_setup_continuous(channel, period, duty)`, where
  the channel index is derived from DTB PWM controller addresses (four
  controllers of four 0x10-strided channels, matching the firmware
  `get_channel()` numbering) and period/duty come from the DT period in
  nanoseconds and the `default-brightness-level` entry scaled by the maximum
  brightness level, assuming the RK3588 default PWM clock of 100 MHz. This
  clock is the generator's only SoC-level constant; the DTB stores CRU gate
  IDs, not frequencies. Non-normal DT PWM polarity is reported as a TODO
  because the firmware PWM driver cannot invert polarity.
- IOMUX calls are emitted for every bank, but the current
  `rk3588_set_pin_func` driver only handles some bank 0 and 1 pins; calls for
  unsupported banks are annotated with a comment.
- Pin configuration properties (bias, drive-strength, schmitt, output-high)
  are deliberately NOT applied. The basic display/keyboard path works with
  mux writes and GPIO enables alone; these properties are retained in the
  disabled data tables for reference only.
- Disabled data tables of referenced Rockchip pinctrl states and GPIO
  properties on enabled nodes. These retain raw GPIO cells, provider details
  when resolvable, pinmux values and pin configuration properties even when
  the existing GPIO or IOMUX drivers cannot apply them. They are not a power
  sequence. Malformed or unresolved references may require manual inspection.

The generated C expects a separately produced `<name>-generated.dtb.out.h`;
this generator does not compile the DTS, produce that header, or fix the
project Makefile. The scaffold and its interfaces must be checked against the
current firmware code before building.

## Genbook reference case

The CoolPi-kernel input is stored at
`bin/rk3588-dtbs/coolpi/arm64-rockchip-rk3588-cpcm5-genbook.dtb`; its source
and checksum are in `bin/rk3588-dtbs/coolpi/SOURCE.txt`. A separate mainline
Genbook DTB is also available. Genbook recognition is currently used for
output naming, not to select a hardcoded initialization template.

The CoolPi DTB provides GPIO and I²C pinmux data, PWM backlight properties,
and an eDP panel connection. Genbook output applies its derived GPIO power
enables, display pinmux and backlight PWM live, mirroring the proven
`src/devices/genbook.c` sequence. It does not yet replicate everything: the
DTB does not specify the 1920×1080 display mode, video-controller setup, or
the screen list, so those remain unimplemented and the generated screen list
is empty. Do not fill these gaps by silently copying Genbook constants into
general-purpose generation logic.

## Requirements for further development

1. Derive board-specific hardware values from DT bindings and preserve their
   source and polarity. Do not infer an initialization sequence merely from
   the presence of a GPIO or pinctrl state.
2. Represent relevant GPIO and IOMUX configurations even when the firmware
   drivers lack support. Distinguish raw data and proposed calls from verified,
   executable setup, and identify unresolved or unsupported cases.
3. Extend minimal DTS and C generation together for supported firmware
   features. Handle missing properties explicitly rather than inventing
   display modes, PWM clocks, delays, or other board-specific values.4. Keep generated artifacts separate from handwritten board files. Do not
   generate JSON. Promote draft setup to executable code only after its
   dependencies, sequencing and driver support have been verified.
5. Add tests for each supported binding and for absent, disabled, malformed,
   active-low and unsupported configurations. Check that changing a DTB value
   changes the corresponding output and that other boards do not inherit
   Genbook-specific settings.

## Validation

Run the Python tests with:

```sh
python3 -m unittest discover -s tools -p 'test_rk3588*.py'
```

The board-generation tests use `cpp` and `dtc` to preprocess and compile
generated DTS files; tests requiring `dtc` are skipped if it is unavailable.
Successful DTS compilation does not validate the generated C, initialization
sequence, or operation on hardware. C builds and hardware tests remain separate
validation steps; the project Makefile is currently outside this tool's scope.
