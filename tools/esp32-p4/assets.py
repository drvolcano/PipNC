#!/usr/bin/env python3
"""Pack the PipNC browser assets offline for the ESP32-P4.

Run from any directory: assets.py --frontend <frontend> --output <build/assets>
No repository/runtime/config directory is recursively copied. See README-assets.md.
"""
import argparse
import gzip
import hashlib
import io
import json
import os
from pathlib import Path
import re
import stat
import sys

MAX_FILE = 1024 * 1024
MAX_TOTAL = 2 * 1024 * 1024
TOKEN = b'__SIGNAL_MARKUP__'
GUI_REVISION_TOKEN = b'__PIPNC_GUI_REVISION__'
# These are the only generated sources allowed outside src/frontend/. Never resolve
# arbitrary ../ paths from the route table or recursively include build output.
GENERATED_SOURCES = {
    '../build/browser-preview/program-preview-module.js': 'program-preview-module.js',
    '../build/browser-preview/program-preview.wasm': 'program-preview.wasm',
}
REPOSITORY = Path(__file__).resolve().parents[2]
DEFAULT_GENERATED = REPOSITORY / 'build/browser-preview'
HMI_LAYOUT = REPOSITORY / 'src/firmware/main/p4_hmi_layout.def'
# Public browser routes. Both panel documents are assembled separately.
ROUTES = (
    ('/panel.css', 'panel.css', 'text/css; charset=utf-8'),
    ('/panel.js', 'panel.js', 'text/javascript; charset=utf-8'),
    ('/hmi.js', 'hmi.js', 'text/javascript; charset=utf-8'),
    *((f'/ipad-{name}.{extension}', f'ipad/{name}.{extension}', mime)
      for name in ('shell', 'motion', 'pages')
      for extension, mime in (('js', 'text/javascript; charset=utf-8'), ('css', 'text/css; charset=utf-8'))),
    ('/ipad.webmanifest', 'static/ipad.webmanifest', 'application/manifest+json'),
    ('/lupus.svg', 'static/lupus.svg', 'image/svg+xml'),
    ('/volcanonc-icon.png', 'static/volcanonc-icon.png', 'image/png'),
    ('/controller-page.js', 'pages/settings/controller.js', 'text/javascript; charset=utf-8'),
    ('/program-generator.js', 'pages/programs/generator.js', 'text/javascript; charset=utf-8'),
    ('/program-files.js', 'pages/programs/files.js', 'text/javascript; charset=utf-8'),
    ('/program-preview.js', 'pages/programs/preview.js', 'text/javascript; charset=utf-8'),
    ('/program-preview-worker.js', 'pages/programs/preview-worker.js', 'text/javascript; charset=utf-8'),
    ('/program-preview-module.js', '../build/browser-preview/program-preview-module.js', 'text/javascript; charset=utf-8'),
    ('/program-preview.wasm', '../build/browser-preview/program-preview.wasm', 'application/wasm'),
    ('/pages.css', 'pages.css', 'text/css; charset=utf-8'),
    *((f'/{alias}.{extension}', f'pages/{page}/{filename}', mime)
      for alias, page in (('touch-page', 'touch'), ('ethercat-page', 'ethercat'), ('core-page', 'core'),
                          ('memory-page', 'memory'), ('settings-page', 'settings'),
                          ('tool-page', 'tools'), ('help-page', 'help'),
                          ('program-pages', 'programs'))
      for extension, filename, mime in
      (('js', 'page.js', 'text/javascript; charset=utf-8'),
       ('css', 'style.css', 'text/css; charset=utf-8'))),
    ('/manifest.webmanifest', 'static/manifest.webmanifest', 'application/manifest+json'),
    *((f'/icon-{size}.png', f'static/icon-{size}.png', 'image/png')
      for size in (180, 192, 512)),
)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def read_source(root, relative):
    path = root
    parts = Path(relative).parts
    if not parts or Path(relative).is_absolute() or any(part in ('.', '..') for part in parts):
        raise ValueError(f'invalid GUI source path: {relative}')
    for index, part in enumerate(parts):
        path /= part
        info = path.lstat()
        if stat.S_ISLNK(info.st_mode):
            raise ValueError(f'symlink is not a GUI source: {relative}')
        if index < len(parts) - 1 and not stat.S_ISDIR(info.st_mode):
            raise ValueError(f'not a source directory: {relative}')
    if not stat.S_ISREG(info.st_mode) or not 0 < info.st_size <= MAX_FILE:
        raise ValueError(f'invalid GUI source size/type: {relative}')
    data = path.read_bytes()
    if len(data) != info.st_size:
        raise ValueError(f'GUI source changed while reading: {relative}')
    return data


def compress(data):
    # Explicit empty filename/mtime avoid leaking build paths and timestamps.
    stream = io.BytesIO()
    with gzip.GzipFile(filename='', mode='wb', compresslevel=9, mtime=0,
                       fileobj=stream) as output:
        output.write(data)
    return stream.getvalue()


def hmi_definition(version=None):
    if version is None:
        project = (REPOSITORY / 'src/firmware/CMakeLists.txt').read_text()
        version = re.search(r'project\([^()]* VERSION ([0-9.]+)\)', project)[1]
    if not re.fullmatch(r'[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}', version):
        raise ValueError('HMI version requires three unsigned bytes')
    parts = [int(part) for part in version.split('.')]
    if max(parts) > 255:
        raise ValueError('HMI version exceeds byte range')
    layout = HMI_LAYOUT.read_text()
    offsets = {name: int(offset) for name, offset in re.findall(r'P4_HMI_OFFSET\((\w+), (\d+)\)', layout)}
    permissions = re.findall(r'P4_HMI_PERMISSION\(\w+, (\w+)\)', layout)
    return dict(version=parts, offsets=offsets, permissions=permissions)


def ipad_panel(template, classic):
    for name in ('head', 'symbols', 'pages'):
        token = f'__PIPNC_SHARED_{name.upper()}__'.encode()
        start, end = (f'<!-- {prefix}shared:{name} -->'.encode() for prefix in ('', '/'))
        if template.count(token) != 1 or classic.count(start) != 1 or classic.count(end) != 1:
            raise ValueError(f'panel documents require exactly one shared {name} fragment')
        _, _, remainder = classic.partition(start)
        fragment, delimiter, _ = remainder.partition(end)
        if not delimiter or not fragment.strip():
            raise ValueError(f'panel shared {name} fragment is empty or out of order')
        template = template.replace(token, fragment.strip(), 1)
    return template


def build(frontend, source_revision=None, generated=None, version=None):
    if source_revision is not None and not re.fullmatch(r'[0-9a-f]{40,64}', source_revision):
        raise ValueError('source revision must be a full hexadecimal Git object ID')
    root = Path(frontend).resolve(strict=True)
    if not root.is_dir():
        raise ValueError('frontend must be a directory')
    generated_root = Path(generated if generated is not None else DEFAULT_GENERATED).resolve(strict=True)
    if not generated_root.is_dir():
        raise ValueError('generated preview sources must be a directory')
    names = sorted({p for _, p, _ in ROUTES} | {'panel.html', 'signal-markup.html', 'ipad/panel.html'})
    sources = {name: read_source(generated_root, GENERATED_SOURCES[name])
               if name in GENERATED_SOURCES else read_source(root, name) for name in names}
    if sources['../build/browser-preview/program-preview.wasm'][:8] != b'\0asm\x01\0\0\0':
        raise ValueError('generated preview binary is not WebAssembly 1')
    if sum(map(len, sources.values())) > MAX_TOTAL:
        raise ValueError('GUI sources exceed total bound')
    template = sources['panel.html']
    if template.count(TOKEN) != 1:
        raise ValueError('panel.html must contain exactly one signal markup token')
    if sources['panel.js'].count(GUI_REVISION_TOKEN) != 1:
        raise ValueError('panel.js must contain exactly one GUI revision token')
    hmi = hmi_definition(version)
    placeholder = b'__PIPNC_HMI_LAYOUT__'
    if sources['hmi.js'].count(placeholder) != 1:
        raise ValueError('hmi.js must contain exactly one HMI layout token')
    sources['hmi.js'] = sources['hmi.js'].replace(placeholder, json.dumps(hmi, separators=(',', ':')).encode(), 1)
    panel = template.replace(TOKEN, sources['signal-markup.html'], 1)
    documents = {'panel.html+signal-markup.html': panel,
                 'ipad/panel.html+panel-shared': ipad_panel(sources['ipad/panel.html'], panel)}
    source_files = [{'path': name, 'size_bytes': len(sources[name]),
                     'sha256': sha(sources[name])} for name in names]
    source_hash = sha(json.dumps(source_files, sort_keys=True, separators=(',', ':')).encode())
    sources['panel.js'] = sources['panel.js'].replace(GUI_REVISION_TOKEN, source_hash.encode('ascii'), 1)
    entries, payloads, binary = [], {}, bytearray()
    routes = (('/', 'panel.html+signal-markup.html', 'text/html; charset=utf-8'),
              ('/panel.html', 'panel.html+signal-markup.html', 'text/html; charset=utf-8'),
              ('/ipad', 'ipad/panel.html+panel-shared', 'text/html; charset=utf-8')) + ROUTES
    for route, source, mime in sorted(routes):
        if source not in payloads:
            raw = documents[source] if source in documents else sources[source]
            offset = len(binary)
            binary.extend(raw)
            packed = compress(raw) if mime != 'image/png' else b''
            # A gzip variant is optional; identity always remains available.
            if len(packed) >= len(raw):
                packed = b''
            gzip_offset = len(binary) if packed else 0
            binary.extend(packed)
            payloads[source] = dict(offset=offset, size_bytes=len(raw), sha256=sha(raw),
                                    gzip_offset=gzip_offset, gzip_size_bytes=len(packed),
                                    gzip_sha256=sha(packed) if packed else None)
        entries.append(dict(route=route, source=source, content_type=mime, **payloads[source]))
    manifest = dict(version=1, source_revision=source_revision, source_tree_sha256=source_hash,
                    source_files=source_files, routes=entries, payload_size_bytes=len(binary),
                    payload_sha256=sha(binary))
    lines = ['/* Generated by tools/esp32-p4/assets.py; do not edit. */',
             '#ifndef PIPNC_P4_ASSETS_INDEX_H', '#define PIPNC_P4_ASSETS_INDEX_H',
             f'#define P4_ASSETS_BLOB_SIZE {len(binary)}u',
             '#define P4_ASSETS_HMI_VERSION ' + ','.join(map(str, hmi['version'])),
             f'#define P4_ASSETS_SOURCE_SHA256 "{source_hash}"',
             f'#define P4_ASSETS_BLOB_SHA256 "{sha(binary)}"',
             'static const P4AssetIndex p4_asset_index[] = {']
    for item in entries:
        q = lambda text: json.dumps(text, ensure_ascii=True)
        lines.append('    {%s,%s,%du,%du,%du,%du,%s,%s,%s},' %
                     (q(item['route']), q(item['content_type']), item['offset'],
                      item['size_bytes'], item['gzip_offset'], item['gzip_size_bytes'],
                      q('"' + item['sha256'] + '"'),
                      q('"' + item['gzip_sha256'] + '"') if item['gzip_sha256'] else 'NULL',
                      q(item['sha256'])))
    lines.extend(('};', '#endif', ''))
    return bytes(binary), '\n'.join(lines).encode(), manifest


def write(frontend, output, source_revision=None, generated=None, version=None):
    binary, header, manifest = build(frontend, source_revision, generated, version)
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    files = {'pipnc_assets.bin': binary, 'p4_assets_index.h': header,
             'p4_assets_manifest.json': (json.dumps(manifest, indent=2) + '\n').encode()}
    for name, data in files.items():
        target = output / name
        # Preserve build dependency mtimes when input bytes did not change.
        if target.is_file() and target.read_bytes() == data:
            continue
        temporary = output / (name + '.tmp')
        temporary.write_bytes(data)
        os.replace(temporary, target)
    return manifest


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--frontend', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--generated', type=Path, default=DEFAULT_GENERATED,
                        help='only the two fixed browser-preview outputs are read from this directory')
    parser.add_argument('--version', help='firmware release as major.minor.revision')
    parser.add_argument('--source-revision', help='optional explicit provenance; hashes always identify actual bytes')
    args = parser.parse_args(argv)
    try:
        manifest = write(args.frontend, args.output, args.source_revision, args.generated, args.version)
    except (OSError, ValueError) as error:
        parser.exit(1, f'GUI asset generation failed: {error}\n')
    print(json.dumps({key: manifest[key] for key in
                      ('source_tree_sha256', 'payload_size_bytes', 'payload_sha256')}))
    return 0


if __name__ == '__main__':
    sys.exit(main())
