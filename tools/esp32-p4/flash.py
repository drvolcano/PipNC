#!/usr/bin/env python3
"""Flash an explicitly selected P4 USB device; --verify-only never opens one."""
import argparse
import hashlib
import importlib.metadata
import json
from pathlib import Path
import subprocess
import sys
from p4_image import flash_settings, validate_image


def verified_images(bundle):
    bundle = Path(bundle).resolve()
    manifest = json.loads((bundle / 'flash-manifest.json').read_text())
    if manifest.get('format') != 'pipnc-p4-flash-v1' or manifest.get('chip') != 'esp32p4' or manifest.get('project_name') != 'pipnc_p4_probe':
        raise ValueError('This is not a PipNC P4 firmware package.')
    expected = {0x2000: 'bootloader.bin', 0x8000: 'partition-table.bin',
                0xf000: 'ota_data_initial.bin', 0x20000: 'pipnc_p4_probe.bin'}
    entries = manifest.get('files', [])
    if len(entries) != len(expected):
        raise ValueError('Expected exactly four IDF images.')
    seen, images = set(), []
    for entry in sorted(entries, key=lambda x: x['offset']):
        offset, name = entry['offset'], entry['filename']
        if type(offset) is not int or offset in seen or expected.get(offset) != name:
            raise ValueError('Unexpected, overlapping or duplicate flash target.')
        seen.add(offset)
        path = (bundle / name).resolve()
        if path.parent != bundle:
            raise ValueError('Image path escapes bundle.')
        data = path.read_bytes()
        limit = min((n for n in expected if n > offset), default=0x620000)
        if not data or type(entry['size_bytes']) is not int or len(data) != entry['size_bytes'] or offset + len(data) > limit:
            raise ValueError(f'Invalid image length: {name}')
        if hashlib.sha256(data).hexdigest() != entry['sha256']:
            raise ValueError(f'Image checksum differs: {name}')
        if offset in (0x2000, 0x20000):
            validate_image(data, manifest.get('variant'), application=offset == 0x20000)
        images.extend((hex(offset), str(path)))
    settings = manifest['flash_settings']
    if settings != flash_settings(manifest.get('variant')):
        raise ValueError('Unexpected board flash settings.')
    if manifest.get('variant') not in ('legacy', 'rev3') or manifest.get('esptool') != '4.13.0':
        raise ValueError('Unsupported revision/package tool version.')
    return manifest, images


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bundle', type=Path, default=Path(__file__).resolve().parent)
    parser.add_argument('--port', help='Explicit USB serial device; no automatic port selection.')
    parser.add_argument('--baud', type=int, choices=(115200, 460800), default=460800)
    parser.add_argument('--verify-only', action='store_true')
    args = parser.parse_args(argv)
    manifest, images = verified_images(args.bundle)
    print(f"P4 {manifest['variant']}: four image checksums and address ranges verified.")
    if args.verify_only:
        return 0
    if not args.port or not args.port.startswith('/dev/'):
        parser.error('--port must explicitly name a local /dev/ USB serial device.')
    if importlib.metadata.version('esptool') != manifest['esptool']:
        parser.error('Install requirements-flash.txt in a separate virtual environment first.')
    # esptool checks the connected chip and image silicon revision. No --force,
    # erase_flash, eFuse, Pi GPIO, service change or network operation is used.
    return subprocess.call([sys.executable, '-m', 'esptool', '--chip', 'esp32p4',
        '--port', args.port, '--baud', str(args.baud), '--before', 'default_reset',
        '--after', 'hard_reset', 'write_flash', '--flash_mode', 'dio',
        '--flash_freq', manifest['flash_settings']['flash_freq'], '--flash_size', '16MB', *images])


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, importlib.metadata.PackageNotFoundError) as error:
        print(f'Flash aborted: {error}', file=sys.stderr)
        raise SystemExit(1)
