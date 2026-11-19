# RK3588 pre-DDR 320×200 indexed-color bring-up

## Verified result

`build/pre-usb-fb-bpp08-text.bin` displayed user-confirmed black-and-white
text in **320×200 BPP08 at 5× scale**, read a CH340 device descriptor
(`1a86:7523`) over USB-A xHCI, and returned automatically to USB Mask ROM
in the same RAM-only run. The fresh `2207:350b` descriptor on USB/IP bus
ID `5-1` confirmed re-enumeration (device 16 → 17). No SPI or eMMC writes
were performed. The RGB565 fallback and historical indexed binaries are
separate targets.

The verified binary was 99,168 bytes. Its SHA-256 was
`7f5051536e09fe3c9875f7c616b9a88082e6c75ee1639d0caafb6bf5428ee973`.
Logs: `build/pre-usb-fb-bpp08-text.uart.log` and
`build/pre-usb-fb-bpp08-text.usbip.log`. The final upload transfer
reported `status=-108`; the UART trace and fresh descriptor, not the
upload exit code, established that the run completed.

## What changed

The earlier combined demo selected ESmart2 **and enabled** the BPP LUT
before writing the table. The working `BPP08_LUT_PRELOAD` path in
[`demo.c`](demo.c) instead:

1. Draws and cache-cleans the indexed framebuffer; leaves ESmart2
   region 0 disabled (`VOP + 0x1c10 = 0`).
2. Selects ESmart2 in `SYS_CTRL_LUT_PORT_SEL` (`VOP + 0x58`, bits 7:5
   set to 2) **with bit 4 clear**. Preserves the unrelated fields.
3. Writes all 256 32-bit entries at `VOP + 0x6000 + 4 * index`.
   Index 0 receives `0x01000000`; indices 1–255 receive `0xffffffff`.
   The text renderer uses only indices 0 and 255.
4. Executes `dsb sy`, then enables the global BPP LUT via bit 4 at
   `VOP + 0x58`. Enables the ESmart2 window LUT in `CTRL0` (`0x14`
   at `VOP + 0x1c00`) and starts region 0 in BPP08 (`0x21` at
   `VOP + 0x1c10`: format `0x10` in bits 5:1 plus enable bit 0).
5. Commits the VP2 configuration via `vop2_start_video()`. The text
   inverts by swapping indices in SRAM, **not** by rewriting the LUT.

The palette words in step 3 are the same ones used by the orange-and-white
combined baseline. It was the programming sequence, not a change to those
words, that made the difference in this test. The successful variant also
adds a barrier, so the experiment did not independently separate the effect
of the barrier from the effect of disabling lookup during the writes.

## Framebuffer, scaler, and USB evidence

| Item | Verified configuration or UART observation |
| --- | --- |
| Framebuffer | `0xff0d0000`, 320×200 bytes (64,000 bytes); same 64 KiB reservation and guards |
| ESmart2 stride | `VOP + 0x1c1c = 0x50` (80 words / 320 bytes per row) |
| Active size | `VOP + 0x1c20 = (199 << 16) \| 319` |
| Output size and position | `VOP + 0x1c24 = (999 << 16) \| 1599`; `VOP + 0x1c28 = (40 << 16) \| 160`, centered on the 1920×1080 panel |
| Scaling | `VOP + 0x1c30 = 0x11` enables nearest-neighbor upscale on both axes; `VOP + 0x1c34` holds 16.16 factors derived from `(src - 1) / (dst - 1)` for each axis |
| xHCI DMA | Existing SRAM allocation `0xff0e1000–0xff0e6fff`, beyond framebuffer and guards |
| Runtime checks | eDP enable returned 0; CPU-view guards passed before and after USB; ESmart2 control read `0x21`; xHCI `USBSTS` after halt request was `0x1011` |
| Shutdown | ESmart2 DMA quiesced; region control read `0x20` before reset. Uses the same no-BISR PMU setup and reset path as the working combined baseline |

## Experiments and controls

| Image or source | Observation |
| --- | --- |
| Pre-jack `sram-fb-source-snapshot.tar.gz` | Archived README records an earlier black-and-white 320×200 checkerboard. The saved `select_bpp()` already uses `0x01000000`/`0xffffffff` and the same scaler settings. This was a historical observation, not a fresh reproduction. |
| `pre-usb-fb-no-bisr.bin` | Readable indexed text, but orange and white in the combined baseline. xHCI/reset worked. |
| `pre-usb-fb-rgb565.bin` | Direct-color control bypassing the LUT: 224×140 scaled to the same 1600×1000 area. Visual result confirmed; CH340 and fresh Mask ROM descriptor passed (8 → 9). |
| `pre-usb-fb-bpp08.bin` | Changed index 0 to `0x00000000` with the old write order. Still orange and white, with a reported skipped pixel. xHCI/reset passed (9 → 10). |
| `pre-usb-fb-bpp08-swatches.bin` | Nine candidate colors plus horizontal and vertical one-source-pixel rulers. User saw distinct colors and both rulers, but recalled no black swatch. Exact color order and ruler spacing were not recorded. xHCI/reset passed (10 → 11, repeat 11 → 12). `0x58` and ESmart2 `CTRL0` read `0x50` and `0x14`; all tested LUT addresses returned `0x00d34c43`, so those reads could not verify the table contents. |
| `pre-usb-fb-bpp08-flat-control.bin` and `pre-usb-fb-bpp08-flat.bin` | Uniform fills: `0x00000000`, `0x01000000`, `0xff000000`, `0xffffffff`. Both showed orange/white and blank vertical lines, with xHCI skipped in the first and successful in the second (12 → 13 → 14). xHCI is not required to reproduce the artifact. |
| `pre-usb-fb-bpp08-scale-control.bin` | Same 320×200 framebuffer at centered 1× and 5×, both with zero and all-ones LUT fills, xHCI skipped. Text stayed visible and both sizes showed orange/white and blank vertical lines (14 → 15). Scaling is not required to reproduce the artifact, and the attempted uniform fills were not reflected on screen. |
| `pre-usb-fb-bpp08-preload.bin` | Loaded all-white entries with lookup disabled, then did not touch the LUT. Text pixels still existed and inverted in SRAM, but the user saw a solid white rectangle. xHCI skipped, reset passed (15 → 16). |
| `pre-usb-fb-bpp08-text.bin` | Same preload sequence, original two colors, xHCI back on. User confirmed black-and-white text; descriptor and automatic reset passed (16 → 17). |

For log basenames and the earlier display/USB chronology, see
[`usb-notes.md`](usb-notes.md). The RK3588 TRM Part 2 [VOP chapter](../../arm-doc/rk3588/part2/Chapter_7_Video_Output_Processor_VOP.txt)
documents `BPP_LUT_ADDR`, `SYS_CTRL_LUT_PORT_SEL`, ESmart `CTRL0`, and
the region format/stride/scaler fields. Those definitions did not establish
the LUT channel packing or whether the aperture supports meaningful
readback.

## Reproduce

From `/rk`, with the board in USB Mask ROM and the USB-A test adapter
connected:

```sh
make -C demo/sram-fb build/pre-usb-fb-bpp08-text.bin
python3 tools/usbip-maskrom.py --host 192.168.1.217 --busid 5-1 \
  --ddr demo/sram-fb/build/pre-usb-fb-bpp08-text.bin --first-only
```

Capture UART on `/dev/ttyACM5` at 1,500,000 baud with one reader; UART is
output-only. Watch the display and wait for the automatic reset. Then issue
a **new** `python3 tools/usbip-maskrom.py --host 192.168.1.217 --busid 5-1 --probe`
and verify `2207:350b` re-enumerated. Do not manually reset during that
observation window.

Still unverified: general palette encoding, runtime palette updates,
post-fix pixel-by-pixel stripe spacing, and cold-boot repeatability. The
SRAM reservation and firewall change remain diagnostic, not production
settings. See [`bisr-reset-notes.md`](bisr-reset-notes.md) for why the
combined image omits the three BISR writes.

## Text density test

`make -C demo/sram-fb build/pre-usb-fb-bpp08-dense.bin` builds the
same combined image with the original 5×7 glyphs drawn at 1× inside the
framebuffer. Each glyph advances by its rightmost ink column plus three,
or five pixels for a space, matching [`demo/bmp.c`](../bmp.c).
With four-pixel margins and an eight-pixel line pitch, the sample draws
24 rows (two header/status rows and 22 rows of mixed-width text). The
first RAM-only run passed xHCI and returned to Mask ROM (17 → 18).

`build/pre-usb-fb-bpp08-color.bin` adds palette indices 1–3 to the same
preloaded table (`0xffff0000`, `0xff00ff00`, `0xff0000ff`). The first
three rows use those indices in order; the remaining 21 rows and the
background retain the original black/white indices. The first run
passed xHCI and returned to Mask ROM (18 → 19). The user confirmed red,
green, and blue in that order. This identifies RGB channel order for
those test values (R bits 23:16, G bits 15:8, B bits 7:0, with the high
byte held at `0xff`). It does not verify the high byte's meaning or
intermediate intensities.
