#!/usr/bin/env bash
set -eu
p4_root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
export IDF_TOOLS_PATH="$p4_root/.local/tools"
mkdir -p "$p4_root/.local"
checkout() {
    p4_url=$1; p4_tag=$2; p4_commit=$3; p4_dest=$4
    if [ ! -d "$p4_dest/.git" ]; then git clone --depth 1 --branch "$p4_tag" "$p4_url" "$p4_dest"; fi
    if [ "$(git -C "$p4_dest" rev-parse HEAD)" != "$p4_commit" ]; then
        echo "Unexpected dependency revision: $p4_dest; existing files were not changed." >&2; exit 1
    fi
}
checkout https://github.com/espressif/esp-idf.git v5.5.4 735507283d5b2f9fb363a1901172dbd9e847945d "$p4_root/.local/esp-idf"
git -C "$p4_root/.local/esp-idf" submodule update --init --recursive --depth 1 --jobs 1
checkout https://github.com/OpenEtherCATsociety/SOEM.git v1.4.0 abbf0d42e38d6cfbaa4c1e9e8e07ace651c386fd "$p4_root/.local/SOEM"
(cd "$p4_root/.local/esp-idf" && ./install.sh esp32p4,esp32c6)
p4_python=
for p4_candidate in "$IDF_TOOLS_PATH"/python_env/*/bin/python; do
    if [ -x "$p4_candidate" ]; then p4_python=$p4_candidate; break; fi
done
if [ -z "$p4_python" ]; then echo 'ESP-IDF Python environment missing.' >&2; exit 1; fi
"$p4_python" -m pip install cmake==3.30.5 ninja==1.11.1.3
echo 'ESP32-P4 toolchain ready. Production Pi and its services were not changed.'
