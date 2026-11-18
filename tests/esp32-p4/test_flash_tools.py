"""Offline flash/OTA package tests; no device, network or SDK is required.

Run: python3 -m unittest discover -s tests/esp32-p4 -p test_flash_tools.py -v
Fixtures are small valid unsigned ESP32-P4 images, not executable firmware.
"""
import contextlib
import hashlib
import importlib.util
import io
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / 'tools' / 'esp32-p4'
sys.path.insert(0, str(TOOLS))


def module(name):
    spec = importlib.util.spec_from_file_location('p4_test_' + name, TOOLS / (name + '.py'))
    value = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(value)
    return value


flash, upload, packager = (module(name) for name in ('flash', 'upload', 'package'))
EXPECTED = {0x2000: 'bootloader.bin', 0x8000: 'partition-table.bin',
            0xf000: 'ota_data_initial.bin', 0x20000: 'pipnc_p4_probe.bin'}
SETTINGS = dict(flash_mode='dio', flash_size='16MB', flash_freq='40m')


def esp_image(*, project='pipnc_p4_probe', chip=18, variant='legacy', boot=False):
    """IDF24-byte header, one256-byte segment, XOR checksum and appended SHA."""
    minimum, maximum = (0, 199) if variant == 'legacy' else (300, 399)
    header = bytearray(24)
    struct.pack_into('<BBBBI', header, 0, 0xe9, 1, 2,
                     0x40 if variant == 'legacy' else 0x4f, 0x40000000)
    header[8] = 0xee
    struct.pack_into('<HBHH', header, 12, chip, minimum // 100, minimum, maximum)
    header[23] = 1
    segment = bytearray(256)
    if not boot:
        struct.pack_into('<I', segment, 0, 0xabcd5432)
        segment[16:16+4] = b'test'
        name = project.encode('ascii')
        segment[48:48+len(name)] = name
        segment[112:112+6] = b'v5.5.4'
    result = bytes(header) + struct.pack('<II', 0x40000000, len(segment)) + segment
    checksum = 0xef
    for byte in segment:
        checksum ^= byte
    result += bytes(15 - (len(result) % 16)) + bytes([checksum])
    return result + hashlib.sha256(result).digest()


def tree_snapshot(root):
    return {str(p.relative_to(root)): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in root.rglob('*') if p.is_file()}


class FlashTools(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix='pipnc-flash-tools-')
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name).resolve()
        self.bundle = self.root / 'bundle'
        self.bundle.mkdir()
        self.images = {
            'bootloader.bin': esp_image(boot=True),
            'partition-table.bin': b'partition-fixture' * 16,
            'ota_data_initial.bin': b'\xff' * 8192,
            'pipnc_p4_probe.bin': esp_image(),
        }
        self.manifest = dict(format='pipnc-p4-flash-v1', chip='esp32p4',
            project_name='pipnc_p4_probe', variant='legacy', idf='5.5.4',
            esptool='4.13.0', flash_settings=SETTINGS.copy(), files=[])
        for offset, name in EXPECTED.items():
            self.manifest['files'].append(dict(offset=offset, filename=name,
                size_bytes=len(self.images[name]), sha256=hashlib.sha256(self.images[name]).hexdigest()))
        self.write_bundle()

    def write_bundle(self):
        for name, data in self.images.items():
            (self.bundle / name).write_bytes(data)
        (self.bundle / 'flash-manifest.json').write_text(json.dumps(self.manifest))
        app = next((x for x in self.manifest['files'] if x['filename'] == 'pipnc_p4_probe.bin'), None)
        if app is None:
            return
        ota = {k: app[k] for k in ('filename', 'size_bytes', 'sha256')}
        ota.update(project_name='pipnc_p4_probe', chip='esp32p4', variant=self.manifest['variant'])
        (self.bundle / 'ota.json').write_text(json.dumps(ota))

    def replace_image(self, name, data):
        self.images[name] = data
        entry = next(x for x in self.manifest['files'] if x['filename'] == name)
        entry.update(size_bytes=len(data), sha256=hashlib.sha256(data).hexdigest())
        self.write_bundle()

    def flash_main(self, *extra):
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            return flash.main(['--bundle', str(self.bundle), *extra])

    def upload_main(self, *extra):
        with mock.patch.object(sys, 'argv', ['upload.py', '--bundle', str(self.bundle), *extra]), \
             contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            return upload.main()

    def test_01_verified_flash_layout_and_explicit_order(self):
        manifest, images = flash.verified_images(self.bundle)
        self.assertEqual(manifest['variant'], 'legacy')
        self.assertEqual(images[::2], [hex(n) for n in EXPECTED])
        self.assertTrue(all(Path(n).parent == self.bundle for n in images[1::2]))

    def test_02_verify_only_does_not_spawn_open_or_mutate(self):
        before = tree_snapshot(self.root)
        with mock.patch.object(flash.subprocess, 'call', side_effect=AssertionError('device access')), \
             mock.patch.object(flash.importlib.metadata, 'version', side_effect=AssertionError('tool lookup')):
            self.assertEqual(self.flash_main('--verify-only'), 0)
        self.assertEqual(tree_snapshot(self.root), before)

    def test_03_explicit_serial_port_is_required_before_tool_or_process(self):
        for port in (None, '', 'auto', 'COM3', 'ttyUSB0'):
            with self.subTest(port=port), mock.patch.object(flash.subprocess, 'call') as call, \
                 mock.patch.object(flash.importlib.metadata, 'version') as version:
                with self.assertRaises(SystemExit):
                    self.flash_main(*([] if port is None else ['--port', port]))
                call.assert_not_called()
                version.assert_not_called()

    def test_04_exact_safe_esptool_command_and_no_retry(self):
        port = '/dev/serial/by-id/explicit-P4-device'
        with mock.patch.object(flash.importlib.metadata, 'version', return_value='4.13.0'), \
             mock.patch.object(flash.subprocess, 'call', return_value=7) as call:
            self.assertEqual(self.flash_main('--port', port, '--baud', '115200'), 7)
        call.assert_called_once()
        args = call.call_args.args[0]
        self.assertEqual(args[:9], [sys.executable, '-m', 'esptool', '--chip', 'esp32p4', '--port', port, '--baud', '115200'])
        self.assertEqual(args.count('write_flash'), 1)
        for unsafe in ('--force', 'erase_flash', 'erase_region', 'burn_efuse', '--erase-all', 'detect'):
            self.assertNotIn(unsafe, args)

    def test_05_wrong_tool_version_never_opens_serial(self):
        with mock.patch.object(flash.importlib.metadata, 'version', return_value='5.0.0'), \
             mock.patch.object(flash.subprocess, 'call') as call:
            with self.assertRaises(SystemExit):
                self.flash_main('--port', '/dev/ttyACM0')
            call.assert_not_called()

    def test_06_corrupt_sha_aborts_before_process(self):
        (self.bundle / 'pipnc_p4_probe.bin').write_bytes(b'corrupt')
        with mock.patch.object(flash.subprocess, 'call') as call:
            with self.assertRaises(ValueError):
                self.flash_main('--port', '/dev/ttyACM0')
            call.assert_not_called()

    def test_07_manifest_identity_and_variant_are_strict(self):
        for key, value in (('format', 'other'), ('chip', 'esp32c6'), ('project_name', 'other'),
                           ('variant', 'auto'), ('esptool', '4.13.1')):
            with self.subTest(key=key):
                original = self.manifest[key]
                self.manifest[key] = value
                self.write_bundle()
                with self.assertRaises(ValueError):
                    flash.verified_images(self.bundle)
                self.manifest[key] = original
        self.write_bundle()

    def test_08_exact_entries_offsets_and_unique_filenames(self):
        originals = json.loads(json.dumps(self.manifest['files']))
        bad = [originals[:-1], originals + [originals[0]],
               [originals[0], originals[0], *originals[2:]]]
        for field, value in (('offset', 0x21000), ('offset', True), ('offset', 8192.0),
                             ('filename', '../bootloader.bin'), ('filename', 'other.bin')):
            entries = json.loads(json.dumps(originals))
            entries[0][field] = value
            bad.append(entries)
        for entries in bad:
            with self.subTest(entries=entries):
                self.manifest['files'] = entries
                self.write_bundle()
                with self.assertRaises((ValueError, KeyError, TypeError)):
                    flash.verified_images(self.bundle)

    def test_09_image_cannot_cross_next_flash_range(self):
        for name, size in (('bootloader.bin', 0x6001), ('partition-table.bin', 0x7001),
                           ('ota_data_initial.bin', 0x11001), ('pipnc_p4_probe.bin', 0x600001)):
            with self.subTest(name=name):
                original = self.images[name]
                self.replace_image(name, bytes(size))
                with self.assertRaises(ValueError):
                    flash.verified_images(self.bundle)
                self.replace_image(name, original)

    def test_10_symlink_image_escape_rejected(self):
        outside = self.root / 'outside.bin'
        outside.write_bytes(self.images['bootloader.bin'])
        image = self.bundle / 'bootloader.bin'
        image.unlink()
        image.symlink_to(outside)
        with self.assertRaises(ValueError):
            flash.verified_images(self.bundle)

    def test_11_noninteger_manifest_size_rejected(self):
        self.manifest['files'][0]['size_bytes'] = float(self.manifest['files'][0]['size_bytes'])
        self.write_bundle()
        with self.assertRaises(ValueError):
            flash.verified_images(self.bundle)

    def test_12_wrong_binary_chip_rejected_even_with_matching_sha(self):
        self.replace_image('pipnc_p4_probe.bin', esp_image(chip=13))
        with self.assertRaises(ValueError):
            flash.verified_images(self.bundle)

    def test_13_wrong_binary_project_rejected_even_with_matching_sha(self):
        self.replace_image('pipnc_p4_probe.bin', esp_image(project='unrelated_firmware'))
        with self.assertRaises(ValueError):
            flash.verified_images(self.bundle)

    def test_14_binary_variant_must_match_manifest(self):
        self.replace_image('pipnc_p4_probe.bin', esp_image(variant='rev3'))
        with self.assertRaises(ValueError):
            flash.verified_images(self.bundle)

    def test_15_internal_checksum_rejected_with_recomputed_package_sha(self):
        image = bytearray(esp_image())
        image[100] ^= 1
        image[-32:] = hashlib.sha256(image[:-32]).digest()
        self.replace_image('pipnc_p4_probe.bin', bytes(image))
        with self.assertRaises(ValueError):
            flash.verified_images(self.bundle)

    def test_16_upload_verify_only_never_prompts_connects_or_mutates(self):
        before = tree_snapshot(self.root)
        with mock.patch.object(upload, 'urlopen', side_effect=AssertionError('network access')), \
             mock.patch.object(upload.getpass, 'getpass', side_effect=AssertionError('credential prompt')):
            self.upload_main('--host', 'http://192.168.4.1', '--verify-only')
        self.assertEqual(tree_snapshot(self.root), before)

    def test_17_invalid_origins_are_rejected_without_network(self):
        for host in ('file:///tmp/image', 'ftp://host', 'http://u:p@host', 'http://host/path',
                     'http://host/?x=1', 'http://host/#f', 'http://'):
            with self.subTest(host=host), mock.patch.object(upload, 'urlopen') as opened:
                with self.assertRaises(SystemExit):
                    self.upload_main('--host', host, '--verify-only')
                opened.assert_not_called()

    def test_18_upload_sha_size_and_project_rejected(self):
        ota_path = self.bundle / 'ota.json'
        good = json.loads(ota_path.read_text())
        for key, value in (('project_name', 'other'), ('filename', '../pipnc_p4_probe.bin'),
                           ('size_bytes', 0), ('sha256', '0'*64)):
            with self.subTest(key=key):
                ota = good.copy()
                ota[key] = value
                ota_path.write_text(json.dumps(ota))
                with self.assertRaises(ValueError):
                    upload.application(self.bundle)

    def test_19_upload_wrong_binary_project_never_sent(self):
        self.replace_image('pipnc_p4_probe.bin', esp_image(project='not_pipnc'))
        with mock.patch.object(upload, 'urlopen') as opened:
            with self.assertRaises(ValueError):
                self.upload_main('--host', 'http://192.168.4.1', '--verify-only')
            opened.assert_not_called()

    def test_20_upload_request_is_one_exact_post(self):
        response = mock.MagicMock()
        response.__enter__.return_value.read.return_value = b'{"ok":true}'
        with mock.patch.object(upload.getpass, 'getpass', return_value='a'*48), \
             mock.patch.object(upload, 'urlopen', return_value=response) as opened:
            self.upload_main('--host', 'http://192.168.4.1/')
        opened.assert_called_once()
        request = opened.call_args.args[0]
        self.assertEqual(request.full_url, 'http://192.168.4.1/api/update')
        self.assertEqual(request.method, 'POST')
        self.assertEqual(request.data, self.images['pipnc_p4_probe.bin'])
        self.assertEqual(request.get_header('Authorization'), 'Bearer '+'a'*48)
        self.assertEqual(request.get_header('X-sha256'), hashlib.sha256(request.data).hexdigest())
        self.assertEqual(opened.call_args.kwargs['timeout'], 125)
        response.__enter__.return_value.read.assert_called_once_with(4096)

    def test_21_server_crc_wrong_app_and_busy_errors_abort_without_retry(self):
        for reason in ('SHA256 mismatch', 'wrong application project', 'wrong chip', 'master busy'):
            response = mock.MagicMock()
            response.__enter__.return_value.read.return_value = json.dumps(dict(ok=False, error=reason)).encode()
            with self.subTest(reason=reason), mock.patch.object(upload.getpass, 'getpass', return_value='b'*48), \
                 mock.patch.object(upload, 'urlopen', return_value=response) as opened:
                with self.assertRaisesRegex(ValueError, reason):
                    self.upload_main('--host', 'https://example.invalid')
                opened.assert_called_once()

    def test_22_invalid_token_never_opens_network(self):
        for token in ('', 'a'*47, 'a'*49, 'G'*48):
            with self.subTest(token=token), mock.patch.object(upload.getpass, 'getpass', return_value=token), \
                 mock.patch.object(upload, 'urlopen') as opened:
                with self.assertRaises(ValueError):
                    self.upload_main('--host', 'http://192.168.4.1')
                opened.assert_not_called()

    def make_build(self):
        build = self.root / 'build'
        build.mkdir(exist_ok=True)
        for name, data in self.images.items():
            (build / name).write_bytes(data)
        config = dict(extra_esptool_args=dict(chip='esp32p4'), flash_settings=SETTINGS.copy(),
                      flash_files={hex(offset): name for offset, name in EXPECTED.items()})
        (build / 'flasher_args.json').write_text(json.dumps(config))
        return build, config

    def test_23_package_good_source_only_bundle(self):
        build, _ = self.make_build()
        output = self.root / 'release'
        fake_repo = self.root / 'source'
        fake_tools = fake_repo / 'tools' / 'esp32-p4'
        fake_tools.mkdir(parents=True)
        for name in ('flash.py', 'upload.py', 'p4_image.py', 'requirements-flash.txt'):
            (fake_tools / name).write_bytes((TOOLS / name).read_bytes())
        license_path = fake_repo / '.local' / 'SOEM' / 'LICENSE'
        license_path.parent.mkdir(parents=True)
        license_path.write_text('Offline fixture license; not an archived dependency.')
        with mock.patch.object(packager.subprocess, 'check_output', return_value='a'*40+'\n') as git, \
             mock.patch.object(packager, '__file__', str(fake_tools / 'package.py')):
            result = packager.package(build, output, 'legacy')
        git.assert_called_once()
        self.assertEqual(result['source_commit'], 'a'*40)
        self.assertEqual(result['files'], self.manifest['files'])
        self.assertEqual(flash.verified_images(output)[0]['variant'], 'legacy')
        self.assertEqual(upload.application(output)[1], self.images['pipnc_p4_probe.bin'])
        self.assertTrue((output / 'flash.py').is_file())
        self.assertTrue((output / 'upload.py').is_file())

    def test_24_package_rejects_build_escape_before_copy(self):
        build, config = self.make_build()
        outside = self.root / 'escape.bin'
        outside.write_bytes(b'outside')
        config['flash_files']['0x2000'] = '../escape.bin'
        (build / 'flasher_args.json').write_text(json.dumps(config))
        output = self.root / 'release'
        with self.assertRaises(ValueError):
            packager.package(build, output, 'legacy')
        self.assertFalse((output / 'escape.bin').exists())

    def test_25_package_rejects_unexpected_offsets_without_partial_images(self):
        build, config = self.make_build()
        config['flash_files']['0x21000'] = config['flash_files'].pop('0x20000')
        (build / 'flasher_args.json').write_text(json.dumps(config))
        output = self.root / 'release'
        with mock.patch.object(packager.subprocess, 'check_output', return_value='a'*40+'\n'):
            with self.assertRaises(ValueError):
                packager.package(build, output, 'legacy')
        self.assertFalse(output.exists() and any(output.iterdir()))

    def test_26_package_rejects_wrong_variant_without_partial_images(self):
        build, config = self.make_build()
        config['flash_settings']['flash_freq'] = '80m'
        (build / 'flasher_args.json').write_text(json.dumps(config))
        output = self.root / 'release'
        with mock.patch.object(packager.subprocess, 'check_output', return_value='a'*40+'\n'):
            with self.assertRaises(ValueError):
                packager.package(build, output, 'rev3')
        self.assertFalse(output.exists() and any(output.iterdir()))


if __name__ == '__main__':
    unittest.main()
