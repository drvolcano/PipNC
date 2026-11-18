# Shared-C browser geometry wrapper

`preview.c` calls the unchanged `src/backend/programs.c` compiler once with
`program_compile`. It runs only inside a browser worker. It has no trajectory,
controller, filesystem, network or machine API. The browser result is display
geometry; the native ESP compiler/key remains the authority for execution.

Exports:

- `pipnc_preview(const char *utf8_json)` returns allocated UTF-8 JSON or `NULL`
  when a reply cannot be allocated.
- `pipnc_preview_free(char *)` releases a returned reply, including errors.
- Emscripten additionally exposes `malloc`, `free`, `lengthBytesUTF8`,
  `stringToUTF8`, `UTF8ToString` for the worker bridge.

Input is `{source,compile_context,tools,profile,expected_document_key?}`.
`compile_context` contains only the original optional
`preview_tool_diameter`, `tool_number`, `tool_revision` fields. Explicit
`tools` and `profile` are the exact native `preview_context` snapshots, or
`null` if the native compiler used no snapshot. No defaults are inserted.
The optional expected key is exactly 64 lowercase hexadecimal characters.
Unknown/duplicate envelope/context fields, escaped NUL, malformed numeric
JSON tokens, nesting over 64 and input over 8 MiB are rejected.

Output is `{ok:true,result:<original full native preview>}` or
`{ok:false,error:<reason>}`. Preview includes the original `blocks`, sampled
`segments`, tool diameters and true compiler source/instruction mappings.
A key mismatch returns no drawing. `blocks` carry the corrected analytical
curves for finer browser-only resampling; no new G-code interpretation is
needed. Native run metadata and live coverage must not be replaced by this
local display result. Worker cancellation should terminate the worker rather
than publish an obsolete result.

The SHA implementation is the **unmodified Mbed TLS source** from the pinned
local ESP-IDF dependency, not a new implementation:

- `.local/esp-idf/components/mbedtls/mbedtls/library/sha256.c`
- `.local/esp-idf/components/mbedtls/mbedtls/library/platform_util.c`
- corresponding `include/` and `library/` include directories

`compat/openssl/sha.h` only adapts the API used by shared `programs.c`.
`pipnc_mbedtls_config.h` enables SHA-256 only. Compile with
`-DMBEDTLS_CONFIG_FILE='"pipnc_mbedtls_config.h"'`, the wrapper/compat include
directories and actual cJSON source/header. Mbed TLS retains its
`Apache-2.0 OR GPL-2.0-or-later` license; packaging must include its existing
LICENSE alongside any distributed dependency sources. No TLS, SDK entropy,
hardware crypto or native OpenSSL is required in WASM.

Run the actual wrapper/compiler host tests:

```sh
./tools/browser-preview/test.sh
./tools/browser-preview/test.sh --sanitize
./tools/browser-preview/test.sh --browser-resolution --sanitize
```

Both use private temporary outputs. They compare every preview byte/key
against a direct compiler call, compare legacy and typed-IR keys, exercise
all 96 compile cases in the existing native fixture matrix and all seven
NC examples, and compare the portable SHA build with desktop OpenSSL. OOM
injection covers the wrapper's own JSON/formatter API boundaries, not every
allocation of the unchanged legacy compiler. The temporary `cases.jsonl`
is an independent host oracle for the actual generated WASM:

```sh
node tools/browser-preview/test_wasm.mjs /absolute/generated/preview.js /absolute/temp/cases.jsonl
```

WASM must reproduce the exact document keys; only display floating-point
samples permit a small cross-libc tolerance. No generated bulk preview
fixtures are committed. Build/asset orchestration is separate from this
wrapper, with one worker/module instance and local assets only.

`THIRD-PARTY-NOTICES.txt` records source hashes, cJSON copyright/MIT terms
and the existing Mbed TLS dual-license text. The asset package must include
this notice alongside the generated loader/WASM.

The shared compiler's drawing constants are configurable at build time only.
Default `NP_MAX_SEGMENTS=20000` and `NP_LARGE_DRAWING_BUDGET=8192` preserve
the Pi/ESP behavior. The WASM build uses 131072 for both, retaining all 78370
originally requested samples of the 7948-move sphere example. This changes
only display density, not analytical blocks, correction, limits, metadata
or document identity. No second geometry implementation is introduced.
Use the `cases.jsonl` produced with `--browser-resolution` when checking the
corresponding high-resolution WASM build.
