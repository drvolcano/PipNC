#!/usr/bin/env bash
# Optional ESP32-C6 WLAN co-processor recovery, never a P4/NC image or flasher.
set -eu
c6_root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
export IDF_TOOLS_PATH="$c6_root/.local/tools"
export IDF_PATH="$c6_root/.local/esp-idf"
c6_source="$c6_root/src/firmware/managed_components/espressif__esp_hosted/slave"
c6_vendor="$c6_root/src/firmware/managed_components/espressif__esp_hosted/idf_component.yml"
c6_copy="$c6_root/.local/hosted-c6"
c6_build="$c6_root/build/esp32-c6-hosted"
c6_config="$c6_root/.local/sdkconfig-hosted-c6"
c6_defaults="$c6_root/.local/hosted-c6-wifi.defaults"
c6_package="$c6_root/build/ESP32-C6-hosted-release"
if [ "${1:-}" != '' ]; then echo 'Usage: build-c6.sh (build/package only; never flashes)' >&2; exit 2; fi
if [ ! -d "$IDF_PATH/.git" ] || [ "$(git -C "$IDF_PATH" rev-parse HEAD)" != 735507283d5b2f9fb363a1901172dbd9e847945d ]; then
    echo 'Pinned ESP-IDF v5.5.4 missing; run tools/esp32-p4/setup.sh first.' >&2; exit 1
fi
if [ ! -f "$c6_source/main/esp_hosted_coprocessor_fw_ver.h" ] || [ ! -f "$c6_vendor" ]; then
    echo 'Managed ESP-Hosted 2.12.11 slave sources missing; build the P4 firmware first.' >&2; exit 1
fi
. "$IDF_PATH/export.sh" >/dev/null
python - "$c6_vendor" "$c6_source/main/esp_hosted_coprocessor_fw_ver.h" <<'PY'
from pathlib import Path
import re,sys
manifest,header=map(lambda x:Path(x).read_text(),sys.argv[1:])
if not re.search(r'^version:\s*2\.12\.11\s*$',manifest,re.M):raise SystemExit('ESP-Hosted version is not pinned 2.12.11')
for field,value in [('MAJOR',2),('MINOR',12),('PATCH',11)]:
    if not re.search(r'^#define\s+PROJECT_VERSION_'+field+r'_1\s+'+str(value)+r'\s*$',header,re.M):raise SystemExit('Unexpected ESP-Hosted firmware version header')
PY
mkdir -p "$c6_copy" "$c6_build" "$c6_package"
# main/common is shipped inside this slave source. No vendor source is changed.
cp -R "$c6_source/." "$c6_copy/"
cat > "$c6_defaults" <<'CFG'
CONFIG_ESP_SDIO_HOST_INTERFACE=y
CONFIG_ESP_SPI_HOST_INTERFACE=n
CONFIG_ESP_SPI_HD_HOST_INTERFACE=n
CONFIG_ESP_UART_HOST_INTERFACE=n
CONFIG_ESP_HOSTED_CP_WIFI=y
CONFIG_ESP_HOSTED_CP_BT=n
CONFIG_BT_ENABLED=n
CFG
# Generated build configuration only. Always derive it from the vendor defaults,
# then disable Bluetooth; no saved GPIO guess or menuconfig override is reused.
rm -f "$c6_config"
idf.py -C "$c6_copy" -B "$c6_build" -D IDF_TARGET=esp32c6 -D SDKCONFIG="$c6_config" \
    -D "SDKCONFIG_DEFAULTS=$c6_copy/sdkconfig.defaults;$c6_copy/sdkconfig.defaults.esp32c6;$c6_defaults" build
python - "$c6_root" "$c6_build" "$c6_config" "$c6_package" "$c6_source" <<'PY'
from pathlib import Path
import hashlib,json,shutil,sys
root,build,config,package,source=map(Path,sys.argv[1:])
project=json.loads((build/'project_description.json').read_text())
if project.get('target')!='esp32c6' or project.get('project_name')!='network_adapter' or project.get('project_version')!='2.12.11':
    raise SystemExit('Unexpected target/project/version; no recovery package produced')
settings={}
for line in config.read_text().splitlines():
    if line.startswith('CONFIG_') and '=' in line:
        key,value=line.split('=',1);settings[key]=value
if settings.get('CONFIG_ESP_SDIO_HOST_INTERFACE')!='y' or settings.get('CONFIG_ESP_HOSTED_CP_WIFI')!='y':
    raise SystemExit('C6 build is not the vendor SDIO/WLAN slave')
if any(settings.get(key)=='y' for key in ('CONFIG_BT_ENABLED','CONFIG_ESP_HOSTED_CP_BT','CONFIG_ESP_SPI_HOST_INTERFACE','CONFIG_ESP_SPI_HD_HOST_INTERFACE','CONFIG_ESP_UART_HOST_INTERFACE')):
    raise SystemExit('Unexpected Bluetooth or non-SDIO transport enabled')
# The SDIO peripheral's vendor Kconfig fixes CMD/CLK/D0..D3 for ESP32-C6.
# These are read back for evidence, not selected or invented by this script.
pins={key:settings[key] for key in ('CONFIG_ESP_SDIO_PIN_CMD','CONFIG_ESP_SDIO_PIN_CLK','CONFIG_ESP_SDIO_PIN_D0','CONFIG_ESP_SDIO_PIN_D1','CONFIG_ESP_SDIO_PIN_D2','CONFIG_ESP_SDIO_PIN_D3')}
args=json.loads((build/'flasher_args.json').read_text());entries=[]
for offset,name in args['flash_files'].items():
    path=Path(name);path=path if path.is_absolute() else build/path
    if not path.is_file():raise SystemExit('Missing C6 flash artifact: '+str(path))
    relative=path.resolve().relative_to(build.resolve());target=package/relative
    target.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(path,target)
    data=target.read_bytes();entries.append(dict(offset=offset,file=relative.as_posix(),size_bytes=len(data),sha256=hashlib.sha256(data).hexdigest()))
shutil.copy2(build/'flasher_args.json',package/'flasher_args.json')
shutil.copy2(config,package/'sdkconfig')
if (build/'dependencies.lock').is_file():shutil.copy2(build/'dependencies.lock',package/'dependencies.lock')
elif (root/'.local/hosted-c6/dependencies.lock').is_file():shutil.copy2(root/'.local/hosted-c6/dependencies.lock',package/'dependencies.lock')
digest=hashlib.sha256()
for path in sorted(p for p in source.rglob('*') if p.is_file()):
    digest.update(path.relative_to(source).as_posix().encode()+b'\0'+hashlib.sha256(path.read_bytes()).digest())
manifest=dict(target='esp32c6',project='network_adapter',esp_hosted='2.12.11',idf='v5.5.4',idf_commit='735507283d5b2f9fb363a1901172dbd9e847945d',
    transport='SDIO (vendor 4-data-line peripheral defaults)',wifi=True,bluetooth=False,source_tree_sha256=digest.hexdigest(),
    sdkconfig_sha256=hashlib.sha256(config.read_bytes()).hexdigest(),vendor_fixed_sdio_pins=pins,flash_files=entries,
    optional=True,p4_ota_compatible=False,hardware_tested=False)
(package/'ESP32-C6-HOSTED.json').write_text(json.dumps(manifest,indent=2)+'\n')
(package/'README-ESP32-C6.txt').write_text('OPTIONAL: ESP32-C6 WLAN-Coprozessor, ESP-Hosted 2.12.11\n\n'
    'Dieses Paket ist NICHT fuer den ESP32-P4 und NICHT fuer den Raspberry Pi.\n'
    'Nicht mit tools/esp32-p4/flash.py und nicht ueber die P4-OTA-Seite verwenden.\n'
    'Kein automatisches Flashen. Die vorhandene C6-Firmware kann bereits passen.\n'
    'Nur bei bestaetigtem Recoverybedarf ueber den getrennten C6-Flashzugang und\n'
    'nach der passenden Board-Dokumentation verwenden. Offsets/Artefakte stehen\n'
    'in flasher_args.json und ESP32-C6-HOSTED.json. Keine GPIOs wurden geraten.\n'
    'Der Build wurde ohne Hardware erzeugt; die Waveshare-WLAN-Funktion ist damit\n'
    'noch nicht am Board nachgewiesen. Bluetooth ist deaktiviert.\n')
print(json.dumps(manifest,indent=2))
print('Optional ESP32-C6 package: '+str(package))
PY
