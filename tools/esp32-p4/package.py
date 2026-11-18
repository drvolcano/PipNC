#!/usr/bin/env python3
"""Package IDF-produced files without guessing flash offsets. No device access."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
from p4_image import flash_settings, validate_image


def package(build, output, variant):
    build, output = Path(build).resolve(), Path(output).resolve()
    root = Path(__file__).resolve().parents[2]
    config = json.loads((build / 'flasher_args.json').read_text())
    if config['extra_esptool_args']['chip'] != 'esp32p4':
        raise ValueError('Only ESP32-P4 images may be packaged.')
    expected = {0x2000: 'bootloader.bin', 0x8000: 'partition-table.bin',
                0xf000: 'ota_data_initial.bin', 0x20000: 'pipnc_p4_probe.bin'}
    if len(config['flash_files']) != 4 or config['flash_settings'] != flash_settings(variant):
        raise ValueError('Unexpected IDF board layout/settings.')
    entries, payloads, seen = [], [], set()
    for address, name in sorted(config['flash_files'].items(), key=lambda x: int(x[0], 0)):
        source = (build / name).resolve()
        if build not in source.parents:
            raise ValueError('Image path escapes build directory.')
        offset = int(address, 0)
        if offset in seen or expected.get(offset) != source.name:
            raise ValueError('Unexpected IDF image offset/name.')
        seen.add(offset)
        target = output / source.name
        data = source.read_bytes()
        limit = min((n for n in expected if n > offset), default=0x620000)
        if not data or offset + len(data) > limit:
            raise ValueError('IDF image exceeds its flash region.')
        if offset in (0x2000, 0x20000):
            validate_image(data, variant, application=offset == 0x20000)
        payloads.append((target, data))
        entries.append(dict(offset=offset, filename=target.name,
                            size_bytes=len(data), sha256=hashlib.sha256(data).hexdigest()))
    output.mkdir(parents=True, exist_ok=True)
    for target, data in payloads:
        target.write_bytes(data)
    app = next(x for x in entries if x['filename'] == 'pipnc_p4_probe.bin')
    ota = {key: app[key] for key in ('filename', 'size_bytes', 'sha256')}
    ota['project_name'] = 'pipnc_p4_probe'
    (output / 'ota.json').write_text(json.dumps(ota, indent=2) + '\n')
    manifest = dict(format='pipnc-p4-flash-v1', chip='esp32p4', variant=variant,
                    project_name='pipnc_p4_probe', idf='5.5.4', esptool='4.13.0',
                    flash_settings=config['flash_settings'], files=entries,
                    source_commit=subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip())
    (output / 'flash-manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    for name in ('flash.py', 'upload.py', 'p4_image.py', 'requirements-flash.txt'):
        shutil.copyfile(root / 'tools/esp32-p4' / name, output / name)
    shutil.copyfile(root / '.local/SOEM/LICENSE', output / 'SOEM-LICENSE.txt')
    (output / 'README.txt').write_text(
        f'PipNC ESP32-P4 controller firmware ({variant}). EtherCAT starts automatically after the boot check; movement requires native permission.\n'
        'P4: use board USB TO UART. The C6 Wi-Fi firmware is a separate device.\n'
        'USB: install requirements-flash.txt in a separate venv, then:\n'
        '  python flash.py --port /dev/serial/by-id/YOUR-P4 --bundle .\n'
        'Use --verify-only to check every image without opening a serial device.\n'
        'WLAN: python upload.py --host http://192.168.4.1 --bundle .\n'
        'The admin key is read interactively. Firmware updates require the machine to be stationary with work outputs off.\n'
        'Only the matching chip revision is supported. Never use --force.\n'
        'SOEM source: https://github.com/OpenEtherCATsociety/SOEM/tree/'
        'abbf0d42e38d6cfbaa4c1e9e8e07ace651c386fd\n')
    return manifest


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--variant', choices=('legacy', 'rev3'), required=True)
    args = parser.parse_args()
    result = package(args.build, args.output, args.variant)
    print(f"Packaged {len(result['files'])} verified IDF images: {args.output}")
