#!/usr/bin/env python3
"""Build the shared C preview compiler with the repository-local Emscripten SDK.

No download, SDK activation, global environment change or source generation is
performed. Install/activate Emscripten 7.0.0 in .local/emsdk first. Outputs are
limited to build/browser-preview; unchanged inputs preserve output mtimes.
"""
import ast
import fcntl
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
OUTPUT = ROOT / 'build/browser-preview'
SDK = ROOT / '.local/emsdk'
MBEDTLS = ROOT / '.local/esp-idf/components/mbedtls/mbedtls'
CJSON = ROOT / '.local/esp-idf/components/json/cJSON'
VERSION = '7.0.0'
PRODUCTS = ('program-preview-module.js', 'program-preview.wasm')
NOTICES = ROOT / 'tools/browser-preview/THIRD-PARTY-NOTICES.txt'
SOURCES = (
    ROOT / 'tools/browser-preview/preview.c', ROOT / 'src/backend/programs.c',
    CJSON / 'cJSON.c', MBEDTLS / 'library/sha256.c',
    MBEDTLS / 'library/platform_util.c',
)
OPTIONS = (
    '-std=c11', '-O3', '-Wall', '-Wextra', '-Werror',
    '-DNP_MAX_SEGMENTS=131072', '-DNP_LARGE_DRAWING_BUDGET=131072',
    '-DMBEDTLS_CONFIG_FILE="pipnc_mbedtls_config.h"',
    '-sMODULARIZE=1', '-sEXPORT_NAME=createPipNcPreviewModule',
    '-sENVIRONMENT=worker,node', '-sALLOW_MEMORY_GROWTH=1',
    '-sMIN_SAFARI_VERSION=150000',
    '-sINITIAL_MEMORY=33554432', '-sMAXIMUM_MEMORY=536870912',
    '-sSTACK_SIZE=1048576', '-sDYNAMIC_EXECUTION=0', '-sFILESYSTEM=0',
    '-sEXPORTED_FUNCTIONS=["_pipnc_preview","_pipnc_preview_free","_malloc","_free"]',
    '-sEXPORTED_RUNTIME_METHODS=["UTF8ToString","stringToUTF8","lengthBytesUTF8"]',
)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def inputs():
    paths = set(SOURCES) | {Path(__file__).resolve(), NOTICES, ROOT / 'src/backend/programs.h',
                           ROOT / 'src/backend/program_ir.h', ROOT / 'src/backend/diagnostic.h', ROOT / 'src/backend/diagnostic_json.h', CJSON / 'cJSON.h'}
    paths.update((ROOT / 'tools/browser-preview').rglob('*.h'))
    paths.update((MBEDTLS / 'include').rglob('*.h'))
    paths.update((MBEDTLS / 'library').glob('*.h'))
    return {str(path.relative_to(ROOT)): digest(path) for path in sorted(paths)}


def sdk_python():
    # Use the activated SDK's own interpreter, including when build.py itself
    # was launched by macOS's older system Python. Read one literal; do not
    # execute the toolchain config or search a global Python installation.
    for node in ast.parse((SDK / '.emscripten').read_text()).body:
        if isinstance(node, ast.Assign) and any(isinstance(target, ast.Name) and target.id == 'PYTHON'
                                                for target in node.targets):
            value = ast.literal_eval(node.value)
            if not isinstance(value, str):
                break
            path = Path(value.replace('$CFGDIR', str(SDK))).resolve(strict=True)
            if not path.is_relative_to(SDK.resolve()) or not path.is_file() or not os.access(path, os.X_OK):
                break
            return path
    raise ValueError('activated local Emscripten SDK must provide its bundled Python')


def build_locked():
    notices = NOTICES.read_bytes()
    notices.decode('utf-8')
    if not notices.strip() or b'*/' in notices:
        raise ValueError('third-party notices must be nonempty UTF-8 without a JS comment terminator')
    notice_prefix = b'/*!\n' + notices + (b'' if notices.endswith(b'\n') else b'\n') + b'*/\n'
    version_file = SDK / 'upstream/emscripten/emscripten-version.txt'
    if json.loads(version_file.read_text()) != VERSION or not (SDK / '.emscripten').is_file():
        raise ValueError('activate repository-local Emscripten 7.0.0 in .local/emsdk first')
    environment = os.environ.copy()
    environment['EM_CONFIG'] = str(SDK / '.emscripten')
    # Keep Emscripten's cache local; never use a global/user toolchain cache.
    environment['EM_CACHE'] = str(SDK / 'upstream/emscripten/cache')
    python = sdk_python()
    # SDK helper scripts use /usr/bin/env python3 when emcc spawns them.
    environment['PATH'] = str(python.parent) + os.pathsep + environment.get('PATH', os.defpath)
    compiler = [str(python), str(SDK / 'upstream/emscripten/emcc.py')]
    version = subprocess.check_output([*compiler, '--version'], env=environment,
                                      text=True).splitlines()[0]
    if not version.startswith('emcc (Emscripten gcc/clang-like replacement + linker emulating GNU ld) 7.0.0 '):
        raise ValueError('unexpected Emscripten compiler version: ' + version)
    identity = dict(format=1, emscripten=VERSION, compiler=version,
                    options=list(OPTIONS), inputs=inputs())
    manifest_path = OUTPUT / 'manifest.json'
    if manifest_path.is_file():
        previous = json.loads(manifest_path.read_text())
        if previous.get('build') == identity and all(
                (OUTPUT / name).is_file() and digest(OUTPUT / name) == previous.get('products', {}).get(name)
                for name in PRODUCTS):
            return previous
    OUTPUT.mkdir(parents=True, exist_ok=True)
    includes = [ROOT / 'tools/browser-preview/compat', ROOT / 'tools/browser-preview',
                MBEDTLS / 'include', MBEDTLS / 'library', CJSON]
    # Both files are first built together privately. Never pack a partial build.
    with tempfile.TemporaryDirectory(prefix='.compile-', dir=OUTPUT) as temporary:
        directory = Path(temporary)
        command = [*compiler, *OPTIONS, *('-I' + str(path) for path in includes),
                   *(str(path) for path in SOURCES), '-lm',
                   '-o', str(directory / PRODUCTS[0])]
        subprocess.run(command, check=True, env=environment, cwd=ROOT)
        # Emscripten derives the binary basename from the JS output basename.
        emitted_wasm = directory / 'program-preview-module.wasm'
        javascript = directory / PRODUCTS[0]
        data = javascript.read_bytes()
        old = b'program-preview-module.wasm'
        if old not in data:
            raise ValueError('generated loader does not reference its expected WASM binary')
        javascript.write_bytes(notice_prefix + data.replace(old, PRODUCTS[1].encode()))
        emitted_wasm.rename(directory / PRODUCTS[1])
        if (directory / PRODUCTS[1]).read_bytes()[:8] != b'\0asm\x01\0\0\0':
            raise ValueError('compiler output is not a WebAssembly 1 binary')
        if inputs() != identity['inputs']:
            raise ValueError('preview compiler inputs changed during the build; rerun after source freeze')
        result = dict(build=identity, products={name: digest(directory / name) for name in PRODUCTS})
        for name in PRODUCTS:
            target = OUTPUT / name
            if not target.is_file() or target.read_bytes() != (directory / name).read_bytes():
                os.replace(directory / name, target)
        temporary_manifest = OUTPUT / 'manifest.json.tmp'
        temporary_manifest.write_text(json.dumps(result, sort_keys=True, indent=2) + '\n')
        os.replace(temporary_manifest, manifest_path)
    return result


def build():
    # legacy/rev3 configure passes may run concurrently. Serialize the pair's
    # validation/publication; each caller packs only after this function returns.
    OUTPUT.mkdir(parents=True, exist_ok=True)
    with (OUTPUT / '.build.lock').open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        return build_locked()


if __name__ == '__main__':
    try:
        result = build()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit('Browser preview build failed: ' + str(error))
    print(json.dumps({'emscripten': VERSION, 'products': result['products']}, sort_keys=True))
