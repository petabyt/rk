import importlib.util
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest


spec = importlib.util.spec_from_file_location('boot_code_generator', Path(__file__).with_name('boot_code_generator.py'))
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


@unittest.skipUnless(shutil.which('dtc'), 'dtc is required')
class BoardTest(unittest.TestCase):
    def test_summary_and_generated_dts(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            source = tmp / 'board.dts'
            source.write_text('''/dts-v1/;
/ {
    model = "Example";
    compatible = "example,board", "rockchip,rk3588s";
    #address-cells = <2>; #size-cells = <2>;
    i2c@feac0000 {
        compatible = "rockchip,rk3399-i2c";
        reg = <0 0xfeac0000 0 0x1000>;
        #address-cells = <1>; #size-cells = <0>;
        battery@62 { compatible = "cellwise,cw2015"; reg = <0x62>; };
    };
    disabled { status = "disabled"; child { compatible = "example,hidden"; }; };
};
''')
            subprocess.run(['dtc', '-I', 'dts', '-O', 'dtb', '-o', str(tmp / 'board.dtb'), str(source)], check=True)
            root = module.parse_dtb((tmp / 'board.dtb').read_bytes())
            summary = module.summarize(root)
            self.assertEqual(summary['model'], 'Example')
            self.assertEqual(len(summary['devices']), 2)
            self.assertEqual(summary['devices'][1]['reg_hex'], '00000062')
            text = module.minimal_dts(root, 'rk3588.dtsi')
            self.assertIn('i2c@feac0000', text)
            self.assertIn('cw2015@62', text)
            output = tmp / 'out'
            subprocess.run(['python3', str(Path(module.__file__)), '--dtbs', str(tmp), '--output', str(output)], check=True)
            self.assertFalse(list(output.glob('*.json')))
            self.assertIn('manual implementation', (output / 'board-generated.c').read_text())
            subprocess.run(['cpp', '-nostdinc', '-undef', '-x', 'assembler-with-cpp', str(output / 'board-generated.dts'), '-o', str(tmp / 'generated.dts')], check=True)
            subprocess.run(['dtc', '-I', 'dts', '-O', 'dtb', '-o', str(tmp / 'generated.dtb'), str(tmp / 'generated.dts')], check=True, capture_output=True)

    def test_bad_header(self):
        with self.assertRaises(ValueError):
            module.parse_dtb(b'bad')

    def test_genbook_profile(self):
        path = Path(__file__).resolve().parent.parent / 'bin/rk3588-dtbs/rk3588-coolpi-cm5-genbook.dtb'
        root = module.parse_dtb(path.read_bytes())
        self.assertEqual(module.board_name(path, root), 'genbook')
        dts = module.minimal_dts(root, 'rk3588.dtsi')
        self.assertIn('cw2015@62', dts)
        c = module.board_c(root)
        for feature in ('FU_GET_SCREEN_LIST', 'FU_GET_MEM_MAP', 'FU_GET_DEVICE_INFO',
                        'FU_GET_DTB', 'gpio_set_pin', 'rk3588_set_pin_func', 'memcpy(dtb_buffer'):
            self.assertIn(feature, c)
        self.assertNotIn('#error', c)
        self.assertIn('genbook-generated.dtb.out.h', module.board_c(root, 'genbook'))
        self.assertNotIn('rk3588_setup_video_edp1', c)

    def test_coolpi_genbook_profile(self):
        path = Path(__file__).resolve().parent.parent / 'bin/rk3588-dtbs/coolpi/arm64-rockchip-rk3588-cpcm5-genbook.dtb'
        root = module.parse_dtb(path.read_bytes())
        self.assertEqual(module.board_name(path, root), 'genbook')
        self.assertIn('cw2015@62', module.minimal_dts(root, 'rk3588.dtsi'))
        self.assertIn('dt_iomux_configs', module.board_c(root))
        code = module.board_c(root, 'genbook')
        self.assertNotIn('#error', code)
        for call in ('gpio_set_pin(0, 20, 1)', 'gpio_set_pin(4, 3, 1)',
                     'gpio_set_pin(0, 0, 1)', 'gpio_set_pin(1, 29, 1)',
                     'gpio_set_pin(1, 7, 1)', 'rk3588_set_pin_func(1, 3, 9)',
                     'rk3588_set_pin_func(1, 2, 9)', 'rk3588_set_pin_func(4, 17, 11)',
                     'pwm_setup_continuous(6, 10000, 7843)'):
            self.assertIn(call, code)
        self.assertIn('/backlight -> /pwm@febd0020', code)
        self.assertIn('/panel-edp1 connected to /edp@fded0000', code)
        self.assertNotIn('rk3588_setup_video_edp1', code)

    def test_enabled_setup_is_live(self):
        path = Path(__file__).resolve().parent.parent / 'bin/rk3588-dtbs/coolpi/arm64-rockchip-rk3588-cpcm5-genbook.dtb'
        root = module.parse_dtb(path.read_bytes())
        live = module.candidate_setup(root, enabled=True)
        self.assertNotIn('#if 0', live)
        self.assertIn('pwm_setup_continuous(6, 10000, 7843)', live)
        self.assertIn('rk3588_set_pin_func(1, 2, 9)', live)
        draft = module.candidate_setup(root)
        self.assertIn('#if 0', draft)
        self.assertIn('pwm_setup_continuous(6, 10000, 7843)', draft)

    def test_pwm_channel_derivation(self):
        words = lambda *v: struct.pack(f'>{len(v)}I', *v)
        root = module.Node('')
        # Four controllers of four 0x10-strided channels, like the RK3588 DTB.
        nodes, handles = [], {}
        for index, address in enumerate((0xfd8b0000, 0xfebd0000, 0xfebe0000, 0xfebf0000)):
            for channel in range(4):
                node = module.Node(f'pwm@{address + channel * 0x10:x}', root)
                node.props = {'compatible': words(0x6b636f72, 0x69702c00 + 0),  # placeholder bytes
                              'reg': words(0, address + channel * 0x10, 0, 0x10),
                              'phandle': words(index * 4 + channel + 1),
                              'status': words(0x79616c6f)}
                node.props['compatible'] = b'rockchip,rk3588-pwm\0'
                nodes.append(node)
                handles[index * 4 + channel + 1] = node
        root.children = nodes
        self.assertEqual(module.pwm_channel_index(nodes, handles[7]), 6)
        self.assertEqual(module.pwm_channel_index(nodes, handles[1]), 0)
        self.assertEqual(module.pwm_channel_index(nodes, handles[16]), 15)

    def test_setup_tracks_dtb_gpio_changes(self):
        path = Path(__file__).resolve().parent.parent / 'bin/rk3588-dtbs/coolpi/arm64-rockchip-rk3588-cpcm5-genbook.dtb'
        root = module.parse_dtb(path.read_bytes())
        regulator = next(n for n in root.walk() if n.path == '/vcc5v0-keyboard-regulator')
        handle, _, flags = struct.unpack('>III', regulator.props['gpios'])
        regulator.props['gpios'] = struct.pack('>III', handle, 6, flags)
        code = module.candidate_setup(root)
        self.assertIn('gpio_set_pin(1, 6, 1)', code)
        self.assertNotIn('gpio_set_pin(1, 7, 1)', code)

    def test_unsupported_pin_and_gpio_are_retained(self):
        words = lambda *v: struct.pack(f'>{len(v)}I', *v)
        root = module.Node('')
        provider = module.Node('gpio@0', root)
        group = module.Node('group', root)
        config = module.Node('config', root)
        device = module.Node('device', root)
        root.children = [provider, group, config, device]
        provider.props = {'phandle': words(1), '#gpio-cells': words(2)}
        config.props = {'phandle': words(3), 'bias-pull-up': b''}
        group.props = {'phandle': words(2), 'rockchip,pins': words(7, 31, 42, 3)}
        device.props = {'pinctrl-names': b'default\0', 'pinctrl-0': words(2),
                        'reset-gpios': words(1, 31, 1)}
        text = module.pin_configs(root)
        self.assertIn('{7u, 31u, 42u,', text)
        self.assertIn('bias-pull-up=', text)
        self.assertIn('"reset-gpios", "000000010000001f00000001"', text)
        self.assertIn('/gpio@0 args=0x1f,0x1', text)

    def test_selected_boards(self):
        boards = ('rk3588s-orangepi-5', 'rk3588-orangepi-5-plus',
                  'rk3588-rock-5b', 'rk3588s-rock-5a', 'rk3588-nanopc-t6',
                  'rk3588s-nanopi-r6s', 'rk3588s-khadas-edge2',
                  'rk3588s-odroid-m2', 'rk3588-quartzpro64', 'rk3588-mnt-reform2')
        dtbs = Path(__file__).resolve().parent.parent / 'bin/rk3588-dtbs'
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            for name in boards:
                with self.subTest(board=name):
                    path = dtbs / (name + '.dtb')
                    root = module.parse_dtb(path.read_bytes())
                    self.assertEqual(module.board_name(path, root), name)
                    c = module.board_c(root, name)
                    self.assertIn('#error "Board initialization requires manual implementation', c)
                    self.assertIn('FU_GET_MEM_MAP', c)
                    self.assertIn('GPIO', c)
                    self.assertIn(name + '-generated.dtb.out.h', c)
                    subprocess.run(['python3', str(Path(module.__file__)), '--dtb', str(path),
                                    '--output', str(tmp)], check=True, capture_output=True)
                    dts = tmp / (name + '-generated.dts')
                    preprocessed = tmp / 'preprocessed.dts'
                    subprocess.run(['cpp', '-nostdinc', '-undef', '-x', 'assembler-with-cpp',
                                    str(dts), '-o', str(preprocessed)], check=True)
                    subprocess.run(['dtc', '-I', 'dts', '-O', 'dtb', '-o', str(tmp / 'out.dtb'),
                                    str(preprocessed)], check=True, capture_output=True)


if __name__ == '__main__':
    unittest.main()
