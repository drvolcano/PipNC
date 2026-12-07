"""Offline source/pack/C-lookup checks; no SDK, sockets, serial or hardware.

python3 -m unittest discover -s tests/esp32-p4 -p test_assets.py -v
P4_ASSETS_SANITIZE=1 adds ASan/UBSan to the actual C lookup test binary.
"""
import gzip
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location('p4_assets_generator', ROOT / 'tools/esp32-p4/assets.py')
assets = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(assets)

# Public URL, source file and content type used by the browser.
EXPECTED_ROUTES = {
    ('/', 'ipad/panel.html+panel-shared', 'text/html; charset=utf-8'),
    ('/controller-page.js', 'pages/settings/controller.js', 'text/javascript; charset=utf-8'),
    ('/core-page.css', 'pages/core/style.css', 'text/css; charset=utf-8'),
    ('/core-page.js', 'pages/core/page.js', 'text/javascript; charset=utf-8'),
    ('/ethercat-page.css', 'pages/ethercat/style.css', 'text/css; charset=utf-8'),
    ('/ethercat-page.js', 'pages/ethercat/page.js', 'text/javascript; charset=utf-8'),
    ('/help-page.css', 'pages/help/style.css', 'text/css; charset=utf-8'),
    ('/help-page.js', 'pages/help/page.js', 'text/javascript; charset=utf-8'),
    ('/icon-180.png', 'static/icon-180.png', 'image/png'),
    ('/icon-192.png', 'static/icon-192.png', 'image/png'),
    ('/icon-512.png', 'static/icon-512.png', 'image/png'),
    ('/ipad', 'ipad/panel.html+panel-shared', 'text/html; charset=utf-8'),
    ('/ipad-motion.css', 'ipad/motion.css', 'text/css; charset=utf-8'),
    ('/ipad-motion.js', 'ipad/motion.js', 'text/javascript; charset=utf-8'),
    ('/ipad-pages.css', 'ipad/pages.css', 'text/css; charset=utf-8'),
    ('/ipad-pages.js', 'ipad/pages.js', 'text/javascript; charset=utf-8'),
    ('/ipad-shell.css', 'ipad/shell.css', 'text/css; charset=utf-8'),
    ('/ipad-shell.js', 'ipad/shell.js', 'text/javascript; charset=utf-8'),
    ('/ipad.webmanifest', 'static/ipad.webmanifest', 'application/manifest+json'),
    ('/lupus.svg', 'static/lupus.svg', 'image/svg+xml'),
    ('/manifest.webmanifest', 'static/manifest.webmanifest', 'application/manifest+json'),
    ('/memory-page.css', 'pages/memory/style.css', 'text/css; charset=utf-8'),
    ('/memory-page.js', 'pages/memory/page.js', 'text/javascript; charset=utf-8'),
    ('/pages.css', 'pages.css', 'text/css; charset=utf-8'),
    ('/panel.css', 'panel.css', 'text/css; charset=utf-8'),
    ('/panel.html', 'panel.html+signal-markup.html', 'text/html; charset=utf-8'),
    ('/panel.js', 'panel.js', 'text/javascript; charset=utf-8'),
    ('/hmi.js', 'hmi.js', 'text/javascript; charset=utf-8'),
    ('/program-files.js', 'pages/programs/files.js', 'text/javascript; charset=utf-8'),
    ('/program-generator.js', 'pages/programs/generator.js', 'text/javascript; charset=utf-8'),
    ('/program-pages.css', 'pages/programs/style.css', 'text/css; charset=utf-8'),
    ('/program-pages.js', 'pages/programs/page.js', 'text/javascript; charset=utf-8'),
    ('/program-preview-module.js', '../build/browser-preview/program-preview-module.js', 'text/javascript; charset=utf-8'),
    ('/program-preview-worker.js', 'pages/programs/preview-worker.js', 'text/javascript; charset=utf-8'),
    ('/program-preview.js', 'pages/programs/preview.js', 'text/javascript; charset=utf-8'),
    ('/program-preview.wasm', '../build/browser-preview/program-preview.wasm', 'application/wasm'),
    ('/settings-page.css', 'pages/settings/style.css', 'text/css; charset=utf-8'),
    ('/settings-page.js', 'pages/settings/page.js', 'text/javascript; charset=utf-8'),
    ('/tool-page.css', 'pages/tools/style.css', 'text/css; charset=utf-8'),
    ('/tool-page.js', 'pages/tools/page.js', 'text/javascript; charset=utf-8'),
    ('/touch-page.css', 'pages/touch/style.css', 'text/css; charset=utf-8'),
    ('/touch-page.js', 'pages/touch/page.js', 'text/javascript; charset=utf-8'),
    ('/volcanonc-icon.png', 'static/volcanonc-icon.png', 'image/png'),
}


class AssetsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix='p4-assets-test-')
        cls.directory = Path(cls.temporary.name)
        cls.frontend = cls.directory / 'frontend'
        shutil.copytree(ROOT / 'src/frontend', cls.frontend)
        cls.generated = cls.directory / 'generated'
        cls.generated.mkdir()
        # Asset tests need no compiler/SDK: the actual WASM compiler has its own
        # executable parity suite. Here a complete empty WASM module tests binary
        # transport and the only two explicitly allowed generated basenames.
        (cls.generated / 'program-preview.wasm').write_bytes(b'\0asm\x01\0\0\0')
        (cls.generated / 'program-preview-module.js').write_text(
            'var createPipNcPreviewModule=()=>({});\n')
        cls.binary, cls.header, cls.manifest = assets.build(cls.frontend, generated=cls.generated)
        assets.write(cls.frontend, cls.directory, generated=cls.generated)
        driver = cls.directory / 'driver.c'
        driver.write_text(r'''
#include "p4_assets.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc,char **argv) {
    P4Asset out;
    assert(p4_assets_count()==43);
    assert(strlen(p4_assets_source_sha256())==64);
    assert(strlen(p4_assets_payload_sha256())==64);
    assert(!p4_assets_find("/",false,NULL));
    memset(&out,0xa5,sizeof(out)); assert(!p4_assets_find(NULL,false,&out));
    assert(!out.data&&!out.size&&!out.route);
    if(argc!=3)return 2;
    if(!p4_assets_find(argv[1],atoi(argv[2])!=0,&out))return 4;
    printf("%s\n%s\n%s\n%s\n%zu\n",out.route,out.content_type,
           out.content_encoding?out.content_encoding:"identity",out.etag,out.size);
    assert(strlen(out.identity_sha256)==64);
    return fwrite(out.data,1,out.size,stdout)==out.size?0:5;
}
''')
        assembly = cls.directory / 'assets.S'
        assembly.write_text('.data\n.globl _binary_pipnc_assets_bin_start\n'
                            '_binary_pipnc_assets_bin_start:\n.incbin "' +
                            str(cls.directory / 'pipnc_assets.bin') + '"\n'
                            '.globl _binary_pipnc_assets_bin_end\n'
                            '_binary_pipnc_assets_bin_end:\n')
        flags = ['-std=c11', '-O2', '-Wall', '-Wextra', '-Werror']
        if os.environ.get('P4_ASSETS_SANITIZE') == '1':
            flags += ['-O1', '-g', '-fsanitize=address,undefined',
                      '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
        cls.flags = flags
        cls.driver, cls.assembly = driver, assembly
        cls.executable = cls.directory / 'lookup'
        cls.compile(cls.executable)

    @classmethod
    def compile(cls, executable):
        subprocess.run([os.environ.get('CC', 'cc'), *cls.flags,
                        '-I' + str(ROOT / 'src/firmware/main'), '-I' + str(cls.directory),
                        str(cls.driver), str(ROOT / 'src/firmware/main/p4_assets.c'),
                        str(cls.assembly), '-o', str(executable)], check=True, capture_output=True)

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()

    def lookup(self, route, gzip_ok=False, executable=None):
        return subprocess.run([str(executable or self.executable), route, str(int(gzip_ok))],
                              capture_output=True, check=False)

    def test_public_route_contract_and_file_allowlist(self):
        entries = {(item['route'], item['source'], item['content_type'])
                   for item in self.manifest['routes']}
        self.assertEqual(entries, EXPECTED_ROUTES)
        self.assertEqual(len(self.manifest['source_files']), 43)
        self.assertNotIn('pages/README.md', {x['path'] for x in self.manifest['source_files']})

    def test_all_payload_bytes_hashes_gzip_and_real_C_lookup(self):
        template = (self.frontend / 'panel.html').read_bytes()
        panel = template.replace(assets.TOKEN, (self.frontend / 'signal-markup.html').read_bytes(), 1)
        for item in self.manifest['routes']:
            if item['route'] == '/panel.html':
                expected = panel
            elif item['route'] in ('/', '/ipad'):
                expected = assets.ipad_panel((self.frontend / 'ipad/panel.html').read_bytes(), panel)
            elif item['route'] == '/panel.js':
                expected = (self.frontend / 'panel.js').read_bytes().replace(
                    assets.GUI_REVISION_TOKEN, self.manifest['source_tree_sha256'].encode('ascii'))
            elif item['route'] == '/hmi.js':
                expected = (self.frontend / 'hmi.js').read_bytes().replace(
                    b'__PIPNC_HMI_LAYOUT__', assets.json.dumps(assets.hmi_definition(), separators=(',', ':')).encode())
            elif item['source'] in assets.GENERATED_SOURCES:
                expected = (self.generated / assets.GENERATED_SOURCES[item['source']]).read_bytes()
            else:
                expected = (self.frontend / item['source']).read_bytes()
            self.assertEqual(hashlib.sha256(expected).hexdigest(), item['sha256'])
            for zipped in (False, True):
                with self.subTest(route=item['route'], gzip=zipped):
                    result = self.lookup(item['route'], zipped)
                    self.assertEqual(result.returncode, 0, result.stderr)
                    route, mime, encoding, etag, size, body = result.stdout.split(b'\n', 5)
                    self.assertEqual(route.decode(), item['route'])
                    self.assertEqual(mime.decode(), item['content_type'])
                    self.assertEqual(len(body), int(size))
                    self.assertEqual(etag.decode(), '"' + hashlib.sha256(body).hexdigest() + '"')
                    self.assertEqual(gzip.decompress(body) if encoding == b'gzip' else body, expected)
                    if item['content_type'] == 'image/png':
                        self.assertEqual(encoding, b'identity')

    def test_query_is_supported_but_paths_are_not_normalized(self):
        for path in ('/?observe=1', '/ipad?observe=1', '/panel.js?v=123', '/panel.html?'):
            self.assertEqual(self.lookup(path).returncode, 0)
        for path in ('/index.html', '/Network.ini', '/Machine.ini', '/runtime/', '/signal-markup.html',
                     '/pages/README.md', '/pages/touch/page.js', '/../panel.js', '//panel.js',
                     '/%70anel.js', '/panel.js/', '/panel.js#fragment', 'panel.js', '/' + 'x'*1024):
            with self.subTest(path=path):
                self.assertEqual(self.lookup(path).returncode, 4)

    def test_ipad_has_own_shell_and_shared_machine_controls(self):
        classic = self.lookup('/panel.html').stdout.split(b'\n', 5)[-1]
        ipad = self.lookup('/ipad').stdout.split(b'\n', 5)[-1]
        self.assertEqual(self.lookup('/').stdout.split(b'\n', 5)[-1], ipad)
        self.assertIn(b'data-interface="ipad"', ipad)
        self.assertIn(b'href="/ipad-shell.css"', ipad)
        self.assertNotIn(b'__PIPNC_SHARED_', ipad)
        for shared in (b'src="/panel.js"', b'id="manual-view"', b'id="memory-view"',
                       b'id="settings-form"', b'id="signal-groups"', b'id="stop"'):
            self.assertEqual(classic.count(shared), 1)
            self.assertEqual(ipad.count(shared), 1)
        for document in (classic, ipad):
            self.assertIn(b'data-settings-tab="appearance"', document)
            before, _, detail = document.partition(b'id="settings-group-appearance"')
            self.assertNotIn(b'data-interface-link=', before)
            self.assertEqual(document.count(b'data-interface-link='), 3)
            detail = detail.partition(b'</section>')[0]
            self.assertIn(b'href="/ipad#settings/appearance" data-interface-link="ipad"', detail)
            self.assertIn(b'href="/panel.html?theme=classic#settings/appearance" data-interface-link="classic"', detail)
            self.assertIn(b'href="/panel.html?theme=light#settings/appearance" data-interface-link="light"', detail)

    def test_deterministic_pack_and_path_free_manifest(self):
        binary, header, manifest = assets.build(self.frontend, generated=self.generated)
        self.assertEqual((binary, header, manifest), (self.binary, self.header, self.manifest))
        self.assertEqual(manifest['payload_sha256'], hashlib.sha256(binary).hexdigest())
        self.assertEqual(manifest['payload_size_bytes'], len(binary))
        self.assertNotIn(str(self.directory), json.dumps(manifest))
        before = {x.name: x.stat().st_mtime_ns for x in self.directory.glob('p4_assets*')}
        assets.write(self.frontend, self.directory, generated=self.generated)
        self.assertEqual(before, {x.name: x.stat().st_mtime_ns for x in self.directory.glob('p4_assets*')})

    def test_unknown_files_and_secret_names_are_never_packed(self):
        with tempfile.TemporaryDirectory() as temporary:
            tree = Path(temporary) / 'frontend'
            shutil.copytree(self.frontend, tree)
            for name in ('Network.ini', 'Machine.ini', 'secret.key', 'README.md'):
                (tree / name).write_text('not-a-GUI-asset')
            (tree / 'unrelated').mkdir()
            (tree / 'unrelated' / 'file.js').write_text('never bundled')
            self.assertEqual(assets.build(tree, generated=self.generated), (self.binary, self.header, self.manifest))

    def test_required_missing_symlink_empty_and_oversize_rejected(self):
        for mode in ('missing', 'symlink', 'directory-symlink', 'empty', 'oversize'):
            with self.subTest(mode=mode), tempfile.TemporaryDirectory() as temporary:
                tree = Path(temporary) / 'frontend'
                shutil.copytree(self.frontend, tree)
                target = tree / 'panel.js'
                if mode == 'directory-symlink':
                    shutil.rmtree(tree / 'pages/touch')
                    (tree / 'pages/touch').symlink_to(self.frontend / 'pages/touch', target_is_directory=True)
                elif mode == 'oversize':
                    target.write_bytes(b'x' * (assets.MAX_FILE+1))
                elif mode == 'empty':
                    target.write_bytes(b'')
                else:
                    target.unlink()
                    if mode == 'symlink':
                        target.symlink_to(self.frontend / 'panel.js')
                with self.assertRaises((OSError, ValueError)):
                    assets.build(tree, generated=self.generated)

    def test_missing_duplicate_template_tokens_and_bad_revision_rejected(self):
        for name, token in (('panel.html', assets.TOKEN), ('panel.js', assets.GUI_REVISION_TOKEN)):
            for tokens in (0, 2):
                with self.subTest(name=name, tokens=tokens), tempfile.TemporaryDirectory() as temporary:
                    tree = Path(temporary) / 'frontend'
                    shutil.copytree(self.frontend, tree)
                    (tree / name).write_bytes(b'content ' + token * tokens)
                    with self.assertRaises(ValueError):
                        assets.build(tree, generated=self.generated)
        for revision in ('0179ac2', '../secret', 'z'*40, ''):
            with self.assertRaises(ValueError):
                assets.build(self.frontend, revision, generated=self.generated)
        revision = '0179ac259f4cf3d0943209ef3f93ffa444197776'
        self.assertEqual(assets.build(self.frontend, revision, generated=self.generated)[2]['source_revision'], revision)

    def test_css_only_change_updates_the_revision_embedded_in_javascript(self):
        with tempfile.TemporaryDirectory() as temporary:
            tree = Path(temporary) / 'frontend'
            shutil.copytree(self.frontend, tree)
            with (tree / 'pages.css').open('ab') as css:
                css.write(b'\n/* changed styles */\n')
            binary, header, manifest = assets.build(tree, generated=self.generated)
            revision = manifest['source_tree_sha256'].encode('ascii')
            self.assertNotEqual(manifest['source_tree_sha256'], self.manifest['source_tree_sha256'])
            self.assertIn(b'P4_ASSETS_SOURCE_SHA256 "' + revision + b'"', header)
            panel = next(item for item in manifest['routes'] if item['route'] == '/panel.js')
            start = panel['offset']
            self.assertIn(b"const pipncGuiRevision='" + revision + b"'", binary[start:start + panel['size_bytes']])

    def test_generated_sources_are_exact_binary_routes_without_general_path_escape(self):
        item = next(x for x in self.manifest['routes'] if x['route'] == '/program-preview.wasm')
        self.assertEqual(item['content_type'], 'application/wasm')
        self.assertEqual(self.lookup('/program-preview.wasm').stdout.split(b'\n', 5)[-1],
                         b'\0asm\x01\0\0\0')
        for path in ('../Network.ini', '/etc/passwd', 'pages/../panel.js'):
            with self.subTest(path=path), self.assertRaises(ValueError):
                assets.read_source(self.frontend, path)
        for mode in ('missing-js', 'missing-wasm', 'bad-wasm', 'symlink-wasm'):
            with self.subTest(mode=mode), tempfile.TemporaryDirectory() as temporary:
                generated = Path(temporary)
                shutil.copytree(self.generated, generated, dirs_exist_ok=True)
                target = generated / ('program-preview-module.js' if mode == 'missing-js'
                                      else 'program-preview.wasm')
                if mode == 'bad-wasm':
                    target.write_bytes(b'not a WebAssembly binary')
                else:
                    target.unlink()
                    if mode == 'symlink-wasm':
                        target.symlink_to(self.generated / 'program-preview.wasm')
                with self.assertRaises((OSError, ValueError)):
                    assets.build(self.frontend, generated=generated)
        for route in ('/../build/browser-preview/program-preview.wasm', '/build/browser-preview/manifest.json',
                      '/program-preview.wasm/../Network.ini', '/program-preview-module.wasm'):
            self.assertEqual(self.lookup(route).returncode, 4)

    def test_extra_generated_files_are_never_bundled(self):
        with tempfile.TemporaryDirectory() as temporary:
            generated = Path(temporary)
            shutil.copytree(self.generated, generated, dirs_exist_ok=True)
            (generated / 'Network.ini').write_text('never bundle secret files')
            (generated / 'manifest.json').write_text('{"private-build-path":"never bundle"}')
            (generated / 'unlisted.js').write_text('never bundle arbitrary build output')
            self.assertEqual(assets.build(self.frontend, generated=generated),
                             (self.binary, self.header, self.manifest))

    def test_actual_generated_build_provenance_and_pack_when_available(self):
        generated = ROOT / 'build/browser-preview'
        if not (generated / 'manifest.json').is_file():
            self.skipTest('optional real WASM products have not been built')
        manifest = json.loads((generated / 'manifest.json').read_text())
        self.assertEqual(manifest['build']['emscripten'], '7.0.0')
        self.assertEqual(set(manifest['products']), {'program-preview-module.js', 'program-preview.wasm'})
        for source, expected in manifest['build']['inputs'].items():
            self.assertFalse(Path(source).is_absolute())
            self.assertNotIn('..', Path(source).parts)
            self.assertEqual(hashlib.sha256((ROOT / source).read_bytes()).hexdigest(), expected)
        notice = (ROOT / 'tools/browser-preview/THIRD-PARTY-NOTICES.txt').read_bytes()
        self.assertNotIn(b'*/', notice)
        prefix = b'/*!\n' + notice + (b'' if notice.endswith(b'\n') else b'\n') + b'*/\n'
        self.assertTrue((generated / 'program-preview-module.js').read_bytes().startswith(prefix))
        _, _, packed = assets.build(self.frontend, generated=generated)
        for name, expected in manifest['products'].items():
            data = (generated / name).read_bytes()
            self.assertEqual(hashlib.sha256(data).hexdigest(), expected)
            route = next(item for item in packed['routes'] if item['route'] == '/' + name)
            self.assertEqual(route['sha256'], expected)

    def test_notice_cannot_terminate_generated_loader_comment(self):
        spec = importlib.util.spec_from_file_location('browser_build', ROOT / 'tools/browser-preview/build.py')
        builder = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(builder)
        with tempfile.TemporaryDirectory() as temporary:
            builder.NOTICES = Path(temporary) / 'notice.txt'
            # Rejected before consulting the SDK or publishing any products.
            builder.SDK = Path(temporary) / 'nonexistent-sdk'
            for content in (b'*/ maliciousJavascript(); /*', b'', b'\xff'):
                with self.subTest(content=content):
                    builder.NOTICES.write_bytes(content)
                    with self.assertRaises(ValueError):
                        builder.build_locked()

    def test_embedded_pack_length_mismatch_fails_closed(self):
        binary = self.directory / 'pipnc_assets.bin'
        try:
            binary.write_bytes(self.binary[:-1])
            truncated = self.directory / 'truncated'
            self.compile(truncated)
            self.assertEqual(self.lookup('/', executable=truncated).returncode, 4)
        finally:
            binary.write_bytes(self.binary)


if __name__ == '__main__':
    unittest.main()
