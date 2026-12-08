#!/usr/bin/env python3
"""Generate experimental board files from Linux RK3588 DTBs."""

import argparse
import json
import os
from pathlib import Path
import struct
import subprocess
import sys


class Node:
    def __init__(self, name, parent=None):
        self.name, self.parent = name, parent
        self.props, self.children = {}, []

    @property
    def path(self):
        return (self.parent.path.rstrip('/') + '/' + self.name) if self.parent else '/'

    def strings(self, name):
        value = self.props.get(name, b'')
        try:
            return value.rstrip(b'\0').decode('utf-8').split('\0') if value else []
        except UnicodeDecodeError:
            return []

    def enabled(self):
        status = self.strings('status')
        return (not status or status[0] in ('ok', 'okay')) and (not self.parent or self.parent.enabled())

    def walk(self):
        yield self
        for child in self.children:
            yield from child.walk()


def parse_dtb(data):
    if len(data) < 40:
        raise ValueError('truncated DTB header')
    magic, total, off_struct, off_strings, _, version, _, _, size_strings, size_struct = struct.unpack_from('>10I', data)
    if magic != 0xd00dfeed or total > len(data) or version < 17:
        raise ValueError('invalid or unsupported DTB header')
    if off_struct + size_struct > total or off_strings + size_strings > total:
        raise ValueError('invalid DTB block bounds')
    block = data[off_struct:off_struct + size_struct]
    strings = data[off_strings:off_strings + size_strings]
    pos, current, root = 0, None, None

    def word():
        nonlocal pos
        if pos + 4 > len(block):
            raise ValueError('truncated DTB structure')
        value = struct.unpack_from('>I', block, pos)[0]
        pos += 4
        return value

    while pos < len(block):
        token = word()
        if token == 1:
            end = block.find(b'\0', pos)
            if end < 0:
                raise ValueError('unterminated node name')
            node = Node(block[pos:end].decode('ascii'), current)
            pos = (end + 4) & ~3
            if current:
                current.children.append(node)
            elif root is None:
                root = node
            else:
                raise ValueError('multiple roots')
            current = node
        elif token == 2:
            if current is None:
                raise ValueError('unexpected end node')
            current = current.parent
        elif token == 3:
            length, offset = word(), word()
            end = strings.find(b'\0', offset)
            if current is None or end < 0 or pos + length > len(block):
                raise ValueError('invalid property')
            current.props[strings[offset:end].decode('ascii')] = block[pos:pos + length]
            pos = (pos + length + 3) & ~3
        elif token == 4:
            continue
        elif token == 9:
            if root is None or current is not None:
                raise ValueError('incomplete tree')
            return root
        else:
            raise ValueError(f'unknown DTB token {token}')
    raise ValueError('missing DTB end token')


def summarize(root):
    devices = []
    for node in root.walk():
        compatible = node.strings('compatible')
        if node is root or not compatible or not node.enabled():
            continue
        entry = {'path': node.path, 'compatible': compatible}
        if 'reg' in node.props:
            # Preserve raw cells: interpretation depends on the parent bus and ranges.
            entry['reg_hex'] = node.props['reg'].hex()
        devices.append(entry)
    return {'model': (root.strings('model') or [''])[0],
            'compatible': root.strings('compatible'), 'devices': devices}


def minimal_dts(root, include):
    # The existing Genbook DTS only adds a CW2015 battery to the shared SoC tree.
    # Do not copy phandles, clocks or Linux-only bindings into the firmware tree.
    lines = ['/* Generated experimental subset; not a complete board description. */',
             '/dts-v1/;', '', f'#include {json.dumps(include)}', '', '/ {',
             f'\tmodel = {json.dumps((root.strings("model") or [""])[0], ensure_ascii=True)};']
    for bus in root.walk():
        if not bus.enabled() or 'rockchip,rk3399-i2c' not in bus.strings('compatible'):
            continue
        batteries = [n for n in bus.children if n.enabled() and
                     'cellwise,cw2015' in n.strings('compatible') and len(n.props.get('reg', b'')) == 4]
        if not batteries or not bus.name.startswith('i2c@'):
            continue
        lines.extend([f'\t{bus.name} {{', '\t\tcompatible = "rockchip,rk3399-i2c";',
                      '\t\tpinctrl-names = "default";', '\t\t#address-cells = <1>;',
                      '\t\t#size-cells = <0>;'])
        for battery in batteries:
            addr = struct.unpack('>I', battery.props['reg'])[0]
            lines.extend([f'\t\tcw2015@{addr:x} {{', '\t\t\tcompatible = "cellwise,cw2015";',
                          f'\t\t\treg = <0x{addr:x}>;', '\t\t};'])
        lines.append('\t};')
    lines.extend(['};', ''])
    return '\n'.join(lines)


def is_genbook(root):
    return ('coolpi,pi-cm5-genbook' in root.strings('compatible') or
            ('rockchip,rk3588-core' in root.strings('compatible') and
             root.strings('model') == ['RK3588 CoolPi CM5 NoteBook Board']))


def board_name(path, root):
    if is_genbook(root):
        return 'genbook'
    return path.stem


def pin_configs(root):
    """Emit raw, review-only DT pin settings, independently of driver support."""
    from rk3588_pins import cells

    nodes = list(root.walk())
    handles = {}
    for node in nodes:
        for prop in ('phandle', 'linux,phandle'):
            value = cells(node.props.get(prop, b''))
            if len(value) == 1:
                handles[value[0]] = node

    def string(value):
        return json.dumps(value, ensure_ascii=True)

    def config_text(node):
        if node is None:
            return 'unresolved'
        return node.path + ' ' + ' '.join(
            key + '=' + value.hex() for key, value in sorted(node.props.items())
            if key not in ('phandle', 'linux,phandle'))

    mux, gpio = [], []
    for node in nodes:
        if not node.enabled() or node.path.startswith('/pinctrl/'):
            continue
        for prop, value in sorted(node.props.items()):
            if prop.startswith('pinctrl-') and prop[8:].isdigit():
                state = int(prop[8:])
                names = node.strings('pinctrl-names')
                state_name = names[state] if state < len(names) else ''
                for handle in cells(value):
                    group = handles.get(handle)
                    if not group:
                        mux.append(f'/* unresolved {string(node.path)} {prop} phandle 0x{handle:x} */')
                        continue
                    for child in group.walk():
                        raw = cells(child.props.get('rockchip,pins', b''))
                        for i in range(0, len(raw) - 3, 4):
                            bank, number, function, config = raw[i:i + 4]
                            mux.append('    {' + f'{bank}u, {number}u, {function}u, ' +
                                       ', '.join(map(string, (node.path, prop, state_name,
                                                             child.path, config_text(handles.get(config))))) + '},')
                        if len(raw) % 4:
                            mux.append(f'/* malformed rockchip,pins at {string(child.path)}: {child.props["rockchip,pins"].hex()} */')
            if prop in ('gpio', 'gpios') or prop.endswith(('-gpio', '-gpios')):
                raw = cells(value)
                providers = []
                i = 0
                while i < len(raw):
                    provider = handles.get(raw[i])
                    if provider is None:
                        providers.append(f'unresolved phandle 0x{raw[i]:x}')
                        break
                    count = cells(provider.props.get('#gpio-cells', b''))
                    if len(count) != 1 or i + 1 + count[0] > len(raw):
                        providers.append(provider.path + ' (invalid #gpio-cells or truncated)')
                        break
                    args = raw[i + 1:i + 1 + count[0]]
                    providers.append(provider.path + ' args=' + ','.join(hex(v) for v in args))
                    i += 1 + count[0]
                gpio.append('    {' + ', '.join(map(string, (node.path, prop, value.hex(),
                                                              '; '.join(providers)))) + '},')

    return '''
/* Raw DT configurations for review; not an initialization or power sequence.
 * All referenced pinctrl states and GPIO properties on enabled nodes are shown,
 * including unsupported pins, functions, flags and unresolved references.
 * GPIO values are big-endian DT cells in hex; consult the provider binding.
 * Pin configuration properties (bias, drive-strength, schmitt) are shown for
 * reference only and are NOT applied for the basic display/keyboard path.
 */
#if 0
struct dt_iomux_config {
    unsigned bank, pin, function;
    const char *consumer, *state_property, *state_name, *group, *config;
};
static const struct dt_iomux_config dt_iomux_configs[] = {
''' + '\n'.join(mux) + '''
};
struct dt_gpio_config { const char *consumer, *property, *raw_hex, *providers; };
static const struct dt_gpio_config dt_gpio_configs[] = {
''' + '\n'.join(gpio) + '''
};
#endif
'''


# RK3588 PWM working clock assumed by the PWM bindings; the DTB only stores
# CRU gate IDs, not frequencies. SoC-level constant, not board-specific.
PWM_CLOCK_HZ = 100_000_000


def pwm_channel_index(nodes, provider):
    """Derive the firmware PWM channel index from DTB controller addresses.

    The DTB exposes every PWM channel as a node at a 0x10-strided address,
    grouped into four controllers of four channels each; the firmware
    get_channel() numbers them controller-major. Disabled nodes still
    describe the hardware layout, so status is ignored here.
    """
    from rk3588_pins import cells

    def address(node):
        reg = cells(node.props.get('reg', b''))
        if len(reg) == 4:
            return reg[1]
        if len(reg) == 2:
            return reg[0]
        return None

    addresses = set()
    for node in nodes:
        if any(c.endswith('-pwm') for c in node.strings('compatible')):
            addr = address(node)
            if addr is not None:
                addresses.add(addr)
    blocks = []
    for addr in sorted(addresses):
        if blocks and addr - blocks[-1][-1] == 0x10 and len(blocks[-1]) < 4:
            blocks[-1].append(addr)
        else:
            blocks.append([addr])
    provider_addr = address(provider)
    for rank, block in enumerate(blocks):
        if provider_addr in block:
            return rank * 4 + block.index(provider_addr)
    return None


def candidate_setup(root, enabled=False):
    """Derive calls from supported DT bindings, not board names.

    With enabled=False every call is wrapped in '#if 0' for review. With
    enabled=True the calls are live and only comments carry caveats.
    """
    from rk3588_pins import cells

    nodes = list(root.walk())
    paths = {n.path: n for n in nodes}
    handles = {}
    for node in nodes:
        for prop in ('phandle', 'linux,phandle'):
            value = cells(node.props.get(prop, b''))
            if len(value) == 1:
                handles[value[0]] = node
    aliases = paths.get('/aliases')
    banks = {}
    if aliases:
        for prop in aliases.props:
            if prop.startswith('gpio') and prop[4:].isdigit():
                target = aliases.strings(prop)
                if target and target[0] in paths:
                    banks[paths[target[0]]] = int(prop[4:])

    lines = ['\t/* Derived from the input DTB: GPIO power enables, display pinmux and backlight PWM.',
             '\t * Pin configuration properties (bias, drive-strength, schmitt) are deliberately NOT',
             '\t * applied; the basic display/keyboard path does not need them. */']
    if not enabled:
        lines.append('#if 0')
    pin_consumers = set()
    for node in nodes:
        if not node.enabled():
            continue
        compat = node.strings('compatible')
        if 'regulator-fixed' in compat or 'pwm-backlight' in compat:
            prop = next((p for p in ('enable-gpios', 'gpio', 'gpios') if p in node.props), None)
            raw = cells(node.props.get(prop, b'')) if prop else ()
            if len(raw) == 3 and handles.get(raw[0]) in banks:
                bank = banks[handles[raw[0]]]
                pin = raw[1]
                level = (1 if 'enable-active-high' in node.props else 0) if 'regulator-fixed' in compat else (0 if raw[2] & 1 else 1)
                lines += [f'\t/* {node.path} {prop}, DT flags 0x{raw[2]:x}; enable level {level} */',
                          f'\tgpio_set_dir({bank}, {pin}, 1); gpio_set_pin({bank}, {pin}, {level});']
        if 'pwm-backlight' in compat:
            pwm = cells(node.props.get('pwms', b''))
            provider = handles.get(pwm[0]) if pwm else None
            if provider:
                pin_consumers.add(provider)
                levels = cells(node.props.get('brightness-levels', b''))
                default = cells(node.props.get('default-brightness-level', b''))
                period_ns = pwm[2] if len(pwm) > 2 else 0
                polarity = pwm[3] if len(pwm) > 3 else 0
                channel = pwm_channel_index(nodes, provider)
                period = PWM_CLOCK_HZ * period_ns // 1_000_000_000
                level = levels[default[0]] if default and default[0] < len(levels) else 0
                if channel is None or not period or not levels or not level or not max(levels):
                    lines.append(f'\t/* TODO: {node.path} PWM provider {provider.path}; channel {channel}, '
                                 f'DT period {period_ns} ns, brightness {default} of {levels}; not derivable. */')
                else:
                    duty = period * level // max(levels)
                    lines.append(f'\t/* {node.path} -> {provider.path}: DT period {period_ns} ns at the assumed '
                                 f'{PWM_CLOCK_HZ} Hz PWM clock, brightness index {default[0]} -> {level}/{max(levels)}, '
                                 f'polarity flag {polarity}. */')
                    if polarity:
                        lines.append('\t/* TODO: the firmware PWM driver does not invert polarity. */')
                    lines.append(f'\tpwm_setup_continuous({channel}, {period}, {duty});')
        if 'simple-panel' in compat or 'panel-simple' in compat:
            for endpoint in node.walk():
                remote = cells(endpoint.props.get('remote-endpoint', b''))
                target = handles.get(remote[0]) if len(remote) == 1 else None
                while target and 'rockchip,rk3588-edp' not in target.strings('compatible'):
                    target = target.parent
                if target and target.enabled():
                    lines.append(f'\t/* Display: {node.path} connected to {target.path}; mode must come from panel timing or EDID. */')
        if any(k in c for c in compat for k in ('hdmi', 'edp', 'displayport', 'panel', 'backlight', 'vop')):
            pin_consumers.add(node)
        if any('cellwise,cw2015' in child.strings('compatible') and child.enabled() for child in node.children):
            pin_consumers.add(node)

    for node in sorted(pin_consumers, key=lambda n: n.path):
        names = node.strings('pinctrl-names')
        index = names.index('default') if 'default' in names else (names.index('active') if 'active' in names else 0)
        for handle in cells(node.props.get(f'pinctrl-{index}', b'')):
            group = handles.get(handle)
            if not group:
                continue
            for child in group.walk():
                raw = cells(child.props.get('rockchip,pins', b''))
                for i in range(0, len(raw) - 3, 4):
                    bank, pin, function, config = raw[i:i + 4]
                    note = f'; pin config 0x{config:x} retained, not applied'
                    if bank >= 2:
                        note += f'; bank {bank} not yet handled by rk3588_set_pin_func'
                    lines.append(f'\t/* {node.path} <- {child.path}{note} */')
                    lines.append(f'\trk3588_set_pin_func({bank}, {pin}, {function});')
    if not enabled:
        lines.append('#endif')
    lines.append('\t/* TODO: verify sequencing; display mode and video controller setup are not derivable from the DTB yet. */')
    return '\n'.join(lines)


def board_c(root, name='board'):
    configs = pin_configs(root)
    from rk3588_pins import report
    pin_report = report(root).replace('*/', '* /')
    model = json.dumps((root.strings('model') or ['Unknown'])[0], ensure_ascii=True)
    header = json.dumps(name + '-generated.dtb.out.h')
    enabled = is_genbook(root)
    if enabled:
        intro = ' * DT-derived GPIO, pinmux and PWM setup is enabled; verify sequencing before deploying.'
    else:
        intro = (' * Generated draft: not verified or safe to run on hardware.\n'
                 ' * TODO: implement and verify power sequencing, pinmux, display and board setup.')
    gate = '' if enabled else '#error "Board initialization requires manual implementation and review"\n'
    return '''/* Generated experimental board file from a Linux DTB.
 * The Linux default pin report below is evidence, NOT an initialization sequence.
''' + intro + '''
'''+ '\n'.join(' * ' + line for line in pin_report.splitlines()) + '''
 */
''' + gate + '''
#include <string.h>
#include <stdint.h>
#include <rk3588.h>
#include "main.h"
#include "firmware.h"
#include ''' + header + '''

uint64_t plat_process_firmware_call(uint64_t p1, uint64_t p2, uint64_t p3, uint64_t p4) {
\tuint8_t *buf = fw_buffer;
\tstruct FuScreenList *screens = (void *)buf; buf += 0x40;
\tstruct FuDeviceInfo *info = (void *)buf; buf += 0x40;
\tstruct FuMemoryMap *map = (void *)buf;
\tswitch (p1) {
\tcase FU_GET_SCREEN_LIST:
\t\t/* No verified display setup yet. */
\t\tscreens->length = 0;
\t\treturn (uintptr_t)screens;
\tcase FU_GET_MEM_CHUNK:
\t\tplat_get_mem_map(map);
\t\treturn (uintptr_t)&map->items[2];
\tcase FU_GET_MEM_MAP:
\t\tplat_get_mem_map(map);
\t\treturn (uintptr_t)map;
\tcase FU_GET_DEVICE_INFO:
\t\tmemset(info, 0, sizeof(*info));
\t\tstrncpy(info->product, ''' + model + ''', sizeof(info->product) - 1);
\t\treturn (uintptr_t)info;
\tcase FU_GET_DTB:
\t\treturn (uintptr_t)dtb_buffer;
\t}
\treturn FU_ERROR;
}

void plat_setup_init(void) {
''' + candidate_setup(root, enabled=enabled) + '''
}

void plat_setup_hardware(void) {
\tchar ttbl_buffer[0x2000];
\tplat_setup_mmu(ttbl_buffer);
\trk3588_sgrf_init();
\trk3588_init_power_domains();
\t/* TODO: initialize the board's display, if supported. */
\tmemcpy(dtb_buffer, dtb_data, sizeof(dtb_data));
}
''' + configs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    inputs = parser.add_mutually_exclusive_group(required=True)
    inputs.add_argument('--dtb', type=Path, help='one compiled Linux DTB')
    inputs.add_argument('--dtbs', type=Path, help='directory containing compiled Linux DTBs (searched recursively)')
    inputs.add_argument('--linux', type=Path, help='Linux source tree; build rockchip DTBs before processing')
    parser.add_argument('--output', type=Path, required=True, help='output directory')
    args = parser.parse_args()
    if args.linux:
        subprocess.run(['make', '-C', str(args.linux), 'ARCH=arm64', 'dtbs'], check=True)
    directory = args.dtb.parent if args.dtb else (args.dtbs or args.linux / 'arch/arm64/boot/dts/rockchip')
    if not directory.is_dir():
        parser.error(f'DTB directory does not exist: {directory}')
    if args.dtb and not args.dtb.is_file():
        parser.error(f'DTB file does not exist: {args.dtb}')
    args.output.mkdir(parents=True, exist_ok=True)
    count = 0
    outputs = set()
    paths = [args.dtb] if args.dtb else sorted(directory.rglob('*.dtb'))
    for path in paths:
        try:
            root = parse_dtb(path.read_bytes())
        except (ValueError, UnicodeDecodeError, OSError) as error:
            raise SystemExit(f'{path}: {error}') from error
        if not {'rockchip,rk3588', 'rockchip,rk3588s'}.intersection(root.strings('compatible')):
            continue
        # Preserve subdirectories to avoid collisions when scanning multiple DTB trees.
        relative = path.relative_to(directory)
        out = args.output / relative.parent / (board_name(path, root) + '-generated')
        if out in outputs:
            raise SystemExit(f'{path}: duplicate output name {out}; process these DTBs separately')
        outputs.add(out)
        out.parent.mkdir(parents=True, exist_ok=True)
        board_include = os.path.relpath(Path(__file__).resolve().parent.parent / 'src/rk3588/rk3588.dtsi', out.parent.resolve())
        out.with_suffix('.dts').write_text(minimal_dts(root, board_include))
        out.with_suffix('.c').write_text(board_c(root, board_name(path, root)))
        count += 1
    print(f'Generated {count} DTS and C files in {args.output}')
    if not count:
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
