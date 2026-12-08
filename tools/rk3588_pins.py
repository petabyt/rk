#!/usr/bin/env python3
"""Print a best-effort display/USB/battery/storage pin report from a DTB."""

import argparse
from pathlib import Path
import struct

from boot_code_generator import parse_dtb


def cells(value):
    if len(value) % 4:
        return ()
    return struct.unpack(f'>{len(value) // 4}I', value)


def pin(bank, number):
    return f'GPIO{bank}_{chr(65 + number // 8)}{number % 8}'


def report(root):
    nodes = list(root.walk())
    handles = {}
    for node in nodes:
        for prop in ('phandle', 'linux,phandle'):
            value = cells(node.props.get(prop, b''))
            if len(value) == 1:
                handles[value[0]] = node

    # Match device bindings, not all enabled devices or the SoC's pinctrl tree.
    keywords = ('display', 'vop', 'hdmi', 'edp', 'dp-', 'displayport',
                'panel', 'backlight', 'usb', 'dwc3', 'ohci', 'ehci',
                'battery', 'cw2015', 'charger', 'mmc', 'sdhci', 'dw-mshc')
    selected = set()
    for node in nodes:
        if node is root or not node.enabled() or node.path.startswith('/pinctrl/'):
            continue
        text = ' '.join([node.name, *node.strings('compatible')]).lower()
        if any(word in text for word in keywords):
            selected.add(node)

    # Follow power/functional references and include their I2C/SPI bus pinmux.
    pending = list(selected)
    while pending:
        node = pending.pop()
        parent = node.parent
        if parent and parent is not root and parent.name.startswith(('i2c@', 'spi@')) and parent not in selected:
            selected.add(parent)
            pending.append(parent)
        for name, value in node.props.items():
            if not (name.endswith('-supply') or name in ('backlight', 'power-supplies', 'monitored-battery', 'phys', 'pwms')):
                continue
            # Single-phandle supply references are unambiguous. For phys/pwms,
            # only the first provider is followed; argument cells are not phandles.
            vals = cells(value)
            target = handles.get(vals[0]) if vals else None
            if target and target.enabled() and target not in selected:
                selected.add(target)
                pending.append(target)

    aliases = next((n for n in nodes if n.path == '/aliases'), None)
    banks = {}
    if aliases:
        paths = {node.path: node for node in nodes}
        for name in aliases.props:
            if name.startswith('gpio') and name[4:].isdigit():
                value = aliases.strings(name)
                if value and value[0] in paths:
                    banks[paths[value[0]]] = int(name[4:])

    lines = [f'Model: {(root.strings("model") or ["unknown"])[0]}',
             'IOMUX (Linux default pinctrl state; bank, pin, mux function):']
    gpio_high = []
    count = 0
    for node in sorted(selected, key=lambda n: n.path):
        names = node.strings('pinctrl-names')
        index = names.index('default') if 'default' in names else (0 if not names else None)
        if index is not None:
            for handle in cells(node.props.get(f'pinctrl-{index}', b'')):
                group = handles.get(handle)
                if not group:
                    continue
                for group_node in group.walk():
                    data = cells(group_node.props.get('rockchip,pins', b''))
                    for i in range(0, len(data) - 3, 4):
                        bank, number, function, config = data[i:i + 4]
                        if number >= 32:
                            continue
                        label = pin(bank, number)
                        lines.append(f'  {label}: mux {function}  {node.path} <- {group_node.path}')
                        count += 1
                        cfg = handles.get(config)
                        if cfg and 'output-high' in cfg.props:
                            gpio_high.append(f'  {label}: pinctrl output-high  {node.path} <- {group_node.path}')
        # These bindings mean an enable is asserted during operation. Active-low
        # enables require a low level and are deliberately not reported as high.
        for prop in ('enable-gpios', 'enable-gpio', 'gpio', 'gpios'):
            raw = cells(node.props.get(prop, b''))
            if len(raw) < 3:
                continue
            controller = handles.get(raw[0])
            if controller not in banks or raw[1] >= 32:
                continue
            if prop in ('gpio', 'gpios'):
                if 'regulator-fixed' not in node.strings('compatible') or 'enable-active-high' not in node.props:
                    continue
            elif raw[2] & 1:
                continue
            gpio_high.append(f'  {pin(banks[controller], raw[1])}: asserted enable ({prop})  {node.path}')
    if not count:
        lines.append('  (none found)')
    lines.append('GPIOs explicitly high when enabled (not a power-up sequence):')
    lines.extend(sorted(set(gpio_high)) or ['  (none found)'])
    lines.append('Note: only enabled nodes and selected bindings/dependencies are scanned; '
                 'resets, input GPIOs, timing, pin bias and implicit setup are not inferred.')
    return '\n'.join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dtb', type=Path)
    args = parser.parse_args()
    try:
        print(report(parse_dtb(args.dtb.read_bytes())))
    except (OSError, ValueError, UnicodeDecodeError) as error:
        parser.exit(1, f'{args.dtb}: {error}\n')


if __name__ == '__main__':
    main()
