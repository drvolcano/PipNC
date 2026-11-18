# PipNC auf ESP32-P4

PipNC steuert die CNC mit dem **Waveshare ESP32-P4-Module-DEV-KIT** über EtherCAT.
Der ESP32-P4 liefert die Bedienoberfläche per WLAN aus und plant und fährt
die Bahnen lokal. Den geprüften Firmware- und Fahrteststand dokumentiert
[ESP32-P4](docs/ESP32-P4.md).

- [Dokumentation](docs/README.md)
- [VS-Code-Workspace](PipNC.code-workspace)
- [Firmware](src/firmware/main/)
- [Build- und Flashwerkzeuge](tools/esp32-p4/)
- [Offline-Prüfungen](tests/esp32-p4/)

```sh
bash tools/esp32-p4/setup.sh
bash tools/esp32-p4/build.sh all
```

Fertige Pakete: `build/ESP32-P4-release/legacy/` und `rev3/`.
Die Chipfamilien <3.0 und ≥3.0 brauchen unterschiedliche Images. Die echten
Image-Kopfzeilen und Prüfsummen werden geprüft; es gibt keinen Force-Flash.

EtherCAT ist die Maschinenanbindung mit EK1100, EL1018, EL2008 und drei
EL7041 für X/Y/Z. USB dient dem Flashen und der Diagnose.
