#!/usr/bin/env bash
# Offline only: no sockets, serial devices, Pi or EtherCAT hardware.
set -eu
p4_root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$p4_root"
p4_out="$p4_root/build/p4-host-tests"
mkdir -p "$p4_out"
p4_flags=(-std=c11 -O2 -Wall -Wextra -Werror)
p4_assets_sanitize=0
case "${1:-}" in
  '') :;;
  --sanitize)
    p4_flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    p4_assets_sanitize=1;;
  *) echo 'Usage: test.sh [--sanitize]' >&2; exit 2;;
esac
p4_includes=(-Itests/esp32-p4/stubs -Isrc/firmware/components/soem/port -I.local/SOEM/soem -I.local/SOEM/osal)
"${CC:-cc}" "${p4_flags[@]}" -Isrc/firmware/main tests/esp32-p4/test_wifi_retry.c -o "$p4_out/wifi-retry"
"$p4_out/wifi-retry"
"${CC:-cc}" "${p4_flags[@]}" -Isrc/firmware/main \
  tests/esp32-p4/test_settings.c src/firmware/main/p4_settings.c -lm -o "$p4_out/settings"
"$p4_out/settings"
"${CC:-cc}" "${p4_flags[@]}" -Itests/esp32-p4/storage_stubs \
  tests/esp32-p4/test_storage.c src/firmware/main/p4_settings.c -lm -o "$p4_out/storage"
"$p4_out/storage"
"${CC:-cc}" "${p4_flags[@]}" tests/esp32-p4/test_control.c \
  src/firmware/main/p4_control.c src/firmware/main/p4_stream.c -lm -o "$p4_out/control"
"$p4_out/control"
"${CC:-cc}" "${p4_flags[@]}" tests/esp32-p4/test_stream.c \
  src/firmware/main/p4_stream.c -lm -o "$p4_out/stream"
"$p4_out/stream"
"${CC:-cc}" "${p4_flags[@]}" -pthread tests/esp32-p4/test_stream_threads.c \
  src/firmware/main/p4_stream.c -lm -o "$p4_out/stream-threads"
"$p4_out/stream-threads"
if [[ -d /opt/homebrew/opt/openssl@3 ]]; then
  p4_ssl=/opt/homebrew/opt/openssl@3
else
  p4_ssl=$(pkg-config --variable=prefix openssl)
fi
p4_json=.local/esp-idf/components/json/cJSON
"${CC:-cc}" "${p4_flags[@]}" -Wno-deprecated-declarations -I"$p4_json" -c "$p4_json/cJSON.c" -o "$p4_out/cJSON.o"
"${CC:-cc}" "${p4_flags[@]}" -Isrc/firmware/main -I"$p4_json" \
  tests/esp32-p4/test_diagnostic.c "$p4_out/cJSON.o" -lm -o "$p4_out/diagnostic"
"$p4_out/diagnostic"
p4_diagnostic_command=(python3 tests/native/test_program_diagnostic.py)
if [[ ${1:-} == --sanitize ]]; then p4_diagnostic_command+=(--sanitize); fi
"${p4_diagnostic_command[@]}"
"${CC:-cc}" "${p4_flags[@]}" -Isrc/firmware/main -I"$p4_json" \
  tests/esp32-p4/test_ui_state.c src/firmware/main/p4_ui_state.c \
  src/firmware/main/p4_settings.c "$p4_out/cJSON.o" -lm -o "$p4_out/ui-state"
"$p4_out/ui-state" src/firmware/Machine.example.ini
"${CC:-cc}" "${p4_flags[@]}" -Isrc/firmware/main -I"$p4_json" \
  tests/esp32-p4/test_ui_commands.c src/firmware/main/p4_ui_commands.c \
  src/firmware/main/p4_settings.c "$p4_out/cJSON.o" -lm -o "$p4_out/ui-commands"
"$p4_out/ui-commands" src/firmware/Machine.example.ini
p4_program_flags=(-I"$p4_ssl/include" -Isrc/firmware/main/compat -I"$p4_json")
p4_program_sources=(src/firmware/main/p4_stream.c src/firmware/main/p4_program.c src/firmware/main/p4_config.c \
  src/firmware/main/p4_control.c src/firmware/main/p4_settings.c src/backend/programs.c)
"${CC:-cc}" "${p4_flags[@]}" "${p4_program_flags[@]}" tests/native/test_program_ir.c \
  "$p4_out/cJSON.o" -L"$p4_ssl/lib" -lcrypto -lm -o "$p4_out/program-ir"
"$p4_out/program-ir" tests/native/fixtures/programs.jsonl
"${CC:-cc}" "${p4_flags[@]}" "${p4_program_flags[@]}" tests/esp32-p4/test_program.c \
  "${p4_program_sources[@]}" "$p4_out/cJSON.o" -L"$p4_ssl/lib" -lcrypto -lm -o "$p4_out/program"
"$p4_out/program"
"${CC:-cc}" "${p4_flags[@]}" "${p4_program_flags[@]}" tests/esp32-p4/test_plan_benchmark.c \
  src/firmware/main/p4_plan_benchmark.c "${p4_program_sources[@]}" "$p4_out/cJSON.o" \
  -L"$p4_ssl/lib" -lcrypto -lm -o "$p4_out/plan-benchmark"
"$p4_out/plan-benchmark"
"${CC:-cc}" "${p4_flags[@]}" "${p4_program_flags[@]}" tests/esp32-p4/test_examples.c \
  "${p4_program_sources[@]}" "$p4_out/cJSON.o" -L"$p4_ssl/lib" -lcrypto -lm -o "$p4_out/examples"
"$p4_out/examples"
"${CC:-cc}" "${p4_flags[@]}" "${p4_program_flags[@]}" tests/esp32-p4/test_shadow.c \
  src/firmware/main/p4_shadow.c "${p4_program_sources[@]}" "$p4_out/cJSON.o" \
  -L"$p4_ssl/lib" -lcrypto -lm -o "$p4_out/shadow"
"$p4_out/shadow"
"${CC:-cc}" "${p4_flags[@]}" "${p4_program_flags[@]}" -DP4_FILES_TEST_COMPILER tests/esp32-p4/test_files.c \
  src/backend/programs.c "$p4_out/cJSON.o" -L"$p4_ssl/lib" -lcrypto -lm -o "$p4_out/files"
"$p4_out/files"
"${CC:-cc}" "${p4_flags[@]}" -Wno-unused-parameter "${p4_includes[@]}" \
  tests/esp32-p4/test_nicdrv.c src/firmware/components/soem/port/nicdrv.c \
  src/firmware/components/soem/port/osal.c .local/SOEM/soem/ethercatbase.c -o "$p4_out/nicdrv"
"$p4_out/nicdrv"
"${CC:-cc}" "${p4_flags[@]}" -Wno-unused-parameter "${p4_includes[@]}" -Isrc/firmware/main \
  tests/esp32-p4/test_cyclic.c src/firmware/main/p4_cyclic.c \
  src/firmware/components/soem/port/nicdrv.c src/firmware/components/soem/port/osal.c \
  .local/SOEM/soem/ethercatbase.c -o "$p4_out/cyclic"
"$p4_out/cyclic"
"${CC:-cc}" "${p4_flags[@]}" "${p4_includes[@]}" tests/esp32-p4/test_master.c \
  src/firmware/main/p4_settings.c -o "$p4_out/master"
"$p4_out/master"
"${CC:-cc}" "${p4_flags[@]}" -Itests/esp32-p4/bench_stubs \
  tests/esp32-p4/test_benchmark.c src/firmware/main/p4_benchmark.c -lm -o "$p4_out/benchmark"
"$p4_out/benchmark"
python3 -m unittest discover -s tests/esp32-p4 -p test_flash_tools.py -v
P4_ASSETS_SANITIZE="$p4_assets_sanitize" python3 -m unittest discover -s tests/esp32-p4 -p test_assets.py -v
for p4_script in test_hosted_cpu0 test_ui_http test_ui_transport test_ui_queries test_ui_program test_runtime_broker test_runtime_lifecycle test_web_contract; do
  p4_python_command=(python3 "tests/esp32-p4/$p4_script.py")
  if [[ ${1:-} == --sanitize ]]; then p4_python_command+=(--sanitize); fi
  "${p4_python_command[@]}" -v
done
bash -n tools/esp32-p4/setup.sh tools/esp32-p4/build.sh tools/esp32-p4/build-c6.sh
