import struct
import unittest

from boot_code_generator import Node, parse_dtb
from rk3588_pins import report
from pathlib import Path


def words(*values):
    return struct.pack(f'>{len(values)}I', *values)


class PinReportTest(unittest.TestCase):
    def test_genbook(self):
        path = Path(__file__).parent.parent / 'bin/rk3588-dtbs/rk3588-coolpi-cm5-genbook.dtb'
        text = report(parse_dtb(path.read_bytes()))
        self.assertIn('GPIO1_A3: mux 9', text)
        self.assertIn('GPIO4_A3: asserted enable', text)
        self.assertNotIn('/touchpad@', text)

    def test_active_low_and_disabled(self):
        root = Node('')
        aliases = Node('aliases', root)
        gpio = Node('gpio@0', root)
        panel = Node('panel', root)
        disabled = Node('backlight', root)
        root.children = [aliases, gpio, panel, disabled]
        aliases.props['gpio0'] = b'/gpio@0\0'
        gpio.props['phandle'] = words(1)
        panel.props.update({'compatible': b'panel-simple\0', 'enable-gpios': words(1, 3, 1)})
        disabled.props.update({'compatible': b'pwm-backlight\0', 'status': b'disabled\0',
                               'enable-gpios': words(1, 4, 0)})
        text = report(root)
        self.assertNotIn('GPIO0_A3', text)
        self.assertNotIn('GPIO0_A4', text)


if __name__ == '__main__':
    unittest.main()
