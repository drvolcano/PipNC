#!/usr/bin/env python3
"""Upload the application over Wi-Fi. No Pi dependency or automatic retries."""
import argparse
import getpass
import hashlib
import json
from pathlib import Path
import sys
from urllib.parse import urlsplit
from urllib.request import Request, urlopen
from p4_image import validate_image


def application(bundle):
    root = Path(bundle).resolve()
    manifest = json.loads((root / 'ota.json').read_text())
    if manifest.get('project_name') != 'pipnc_p4_probe' or manifest.get('filename') != 'pipnc_p4_probe.bin':
        raise ValueError('Not a P4 application package.')
    image = (root / manifest['filename']).read_bytes()
    if not image or len(image) > 0x600000 or type(manifest['size_bytes']) is not int or len(image) != manifest['size_bytes'] or hashlib.sha256(image).hexdigest() != manifest['sha256']:
        raise ValueError('Application checksum/size mismatch.')
    validate_image(image, application=True)
    return manifest, image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bundle', type=Path, default=Path(__file__).resolve().parent)
    parser.add_argument('--host', required=True, help='P4 HTTP(S) address, e.g. http://192.168.4.1')
    parser.add_argument('--verify-only', action='store_true')
    args = parser.parse_args()
    parts = urlsplit(args.host)
    if parts.scheme not in ('http', 'https') or not parts.hostname or parts.username or parts.password or parts.query or parts.fragment or parts.path not in ('', '/'):
        parser.error('--host must be a plain HTTP(S) origin without credentials or a path.')
    manifest, image = application(args.bundle)
    if args.verify_only:
        print('P4 application checksum/size verified; no connection opened.');return
    token = getpass.getpass('P4 admin key: ').strip()
    if len(token) != 48 or any(c not in '0123456789abcdef' for c in token):
        raise ValueError('Invalid admin key format.')
    request = Request(args.host.rstrip('/') + '/api/update', data=image, method='POST',
        headers={'Authorization': 'Bearer ' + token, 'Content-Type': 'application/octet-stream',
                 'X-SHA256': manifest['sha256']})
    with urlopen(request, timeout=125) as response:
        result = json.loads(response.read(4096))
        if not result.get('ok'):
            raise ValueError(result.get('error', 'Update rejected.'))
    print('Update accepted. P4 restarts, checks boot health and starts its EtherCAT base service automatically. No previous job or reference is restored.')


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, KeyError) as error:
        print(f'Update aborted: {error}', file=sys.stderr)
        raise SystemExit(1)
