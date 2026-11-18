#!/usr/bin/env bash
set -eu
p4_root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
p4_variant=${1:-all}
case "$p4_variant" in legacy|rev3|all) :;; *) echo 'Usage: build.sh [legacy|rev3|all]' >&2; exit 2;; esac
export IDF_TOOLS_PATH="$p4_root/.local/tools"
export IDF_PATH="$p4_root/.local/esp-idf"
. "$IDF_PATH/export.sh" >/dev/null
if [ "$p4_variant" = all ]; then p4_variants='legacy rev3'; else p4_variants=$p4_variant; fi
for p4_item in $p4_variants; do
    p4_config="$p4_root/.local/sdkconfig-$p4_item"
    # Cached SDK configurations from earlier releases override sdkconfig.defaults.
    python - "$p4_config" <<'PY'
from pathlib import Path
import sys

config = Path(sys.argv[1])
if config.is_file():
    old = config.read_text()
    new = old.replace("\nCONFIG_ESP_HOSTED_TRANSPORT_RESTART_ON_FAILURE=y\n",
                      "\n# CONFIG_ESP_HOSTED_TRANSPORT_RESTART_ON_FAILURE is not set\n")
    if new != old:
        updated = config.with_suffix(".migrating")
        updated.write_text(new)
        updated.replace(config)
PY
    idf.py -C "$p4_root/src/firmware" -B "$p4_root/build/esp32-p4-$p4_item" \
      -D IDF_TARGET=esp32p4 -D SDKCONFIG="$p4_config" \
      -D "SDKCONFIG_DEFAULTS=$p4_root/src/firmware/sdkconfig.defaults;$p4_root/src/firmware/sdkconfig.defaults.$p4_item" build
    python "$p4_root/tools/esp32-p4/package.py" --build "$p4_root/build/esp32-p4-$p4_item" \
      --output "$p4_root/build/ESP32-P4-release/$p4_item" --variant "$p4_item"
done
