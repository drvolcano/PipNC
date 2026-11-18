#!/usr/bin/env bash
# Offline geometry only; never opens a socket, serial device or machine.
set -euo pipefail
preview_root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
preview_out=$(mktemp -d "${TMPDIR:-/tmp}/pipnc-browser-preview.XXXXXX")
cd "$preview_root"
preview_flags=(-std=c11 -O2 -Wall -Wextra -Werror)
for preview_argument in "$@"; do
  case "$preview_argument" in
    --sanitize) preview_flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer);;
    --browser-resolution) preview_flags+=(-DNP_MAX_SEGMENTS=131072 -DNP_LARGE_DRAWING_BUDGET=131072);;
    *) echo 'Usage: test.sh [--sanitize] [--browser-resolution]' >&2; exit 2;;
  esac
done
preview_mbed=.local/esp-idf/components/mbedtls/mbedtls
preview_json=.local/esp-idf/components/json/cJSON
preview_shared=(-Itools/browser-preview/compat -Itools/browser-preview -I"$preview_json" -DCJSON_NESTING_LIMIT=64)
# The unmodified vendor cJSON uses sprintf; retain strict checks for our code.
"${CC:-cc}" "${preview_flags[@]}" -Wno-deprecated-declarations "${preview_shared[@]}" \
  -c "$preview_json/cJSON.c" -o "$preview_out/cJSON.o"
"${CC:-cc}" "${preview_flags[@]}" "${preview_shared[@]}" \
  -I"$preview_mbed/include" -I"$preview_mbed/library" \
  '-DMBEDTLS_CONFIG_FILE="pipnc_mbedtls_config.h"' \
  tools/browser-preview/test_preview.c src/backend/programs.c "$preview_out/cJSON.o" \
  "$preview_mbed/library/sha256.c" "$preview_mbed/library/platform_util.c" \
  -lm -o "$preview_out/preview-test"
"$preview_out/preview-test" "$preview_root" "$preview_out/cases.jsonl" | tee "$preview_out/mbedtls.log"
# Independent existing desktop SHA implementation: canonical keys must match.
if [[ -d /opt/homebrew/opt/openssl@3 ]]; then
  preview_ssl=/opt/homebrew/opt/openssl@3
else
  preview_ssl=$(pkg-config --variable=prefix openssl)
fi
"${CC:-cc}" "${preview_flags[@]}" -I"$preview_ssl/include" "${preview_shared[@]}" \
  -DOPENSSL_API_COMPAT=0x10100000L tools/browser-preview/test_preview.c \
  src/backend/programs.c "$preview_out/cJSON.o" -L"$preview_ssl/lib" -lcrypto -lm \
  -o "$preview_out/preview-openssl-test"
"$preview_out/preview-openssl-test" "$preview_root" "$preview_out/openssl-cases.jsonl" | tee "$preview_out/openssl.log"
diff -u "$preview_out/openssl.log" "$preview_out/mbedtls.log"
diff -u "$preview_out/openssl-cases.jsonl" "$preview_out/cases.jsonl"
printf 'Logs and Node/WASM cases: %s\n' "$preview_out"
