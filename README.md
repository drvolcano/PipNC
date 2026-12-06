# PipNC

**Eine XYZ-CNC am Tablet oder PC bedienen, G-Code erzeugen und Werkzeugbahnen prüfen.**

PipNC läuft auf dem Waveshare ESP32-P4-Module-DEV-KIT. Der ESP32-P4 liefert die
Weboberfläche über WLAN aus und steuert die Achsen über EtherCAT. Programme
lassen sich im selben Browser vorbereiten, auf der SD-Karte ablegen und an der
Maschine ausführen.

[Funktionsüberblick](#was-pipnc-kann) · [Einrichtung](#einrichtung) · [Aufbau](#wie-die-steuerung-aufgebaut-ist) · [Dokumentation](#dokumentation)

> **Vibe Coding · In Entwicklung**
>
> Anwendung, Tests und Dokumentation entstehen im Vibe Coding mit OpenAI Codex.
> Idee, Anforderungen und Praxistests stammen vom Projektbetreiber. PipNC ist
> experimentell und in aktiver Entwicklung. Funktionsumfang und Bedienung
> können sich ändern. Der am konkreten CNC-Aufbau geprüfte Stand steht in der
> [ESP32-P4-Dokumentation](docs/ESP32-P4.md).

## Was PipNC kann

| Ansicht | Aufgaben |
| --- | --- |
| **MAN und TOUCH** | Achsen im Tippbetrieb per Taste oder mit der virtuellen XY-Kugel und der separaten Z-Fläche bewegen. MAN unterstützt paralleles Tippen mehrerer Achsen und Fahrten um eine eingegebene Distanz. |
| **POS** | Werkstücknullpunkte aus gespeicherten Maschinenpositionen wählen und Fahrgrenzen verwalten. |
| **GEN und CODE** | G-Code für Kreise und Rechtecke erzeugen, Programme importieren oder bearbeiten und die Werkzeugbahn in XY, XZ und YZ ansehen. Bei einem Lauf zeigt CODE die aktuelle Zeile. |
| **CARD und TOOL** | Programme auf der SD-Karte laden, speichern und löschen. Werkzeuge und ihre Durchmesser verwalten. |
| **CORE, CAT und PAR** | Maschinenzustand, EtherCAT-Klemmen und Zykluszeiten einsehen. Achs-, Referenz- und Netzwerkeinstellungen bearbeiten. |

![PipNC MAN mit Maschinenpositionen, Draufsicht und Tasten zum Tippen](docs/images/pipnc-manuell.webp)

### Von Hand einrichten

MAN zeigt die Werkzeugposition und den Werkstücknullpunkt in der Draufsicht.
Über **Ref.** startet die Referenzfahrt. In **POS** lassen sich danach
Werkstücknullpunkte für einzelne Achsen oder für alle drei gemeinsam wählen.
Auf **TOUCH** bewegt die Kugel X und Y, die Fläche daneben Z. Die Kugel kann
nach dem Loslassen auslaufen. Für diagonale Bewegungen gibt es **XY gleichzeitig**.
[Bedienung](docs/manual.md) · [Koordinaten und POS](docs/OPERATOR-COORDINATES.md)

![PipNC TOUCH mit virtueller XY-Kugel, Z-Fläche und Achsanzeigen](docs/images/pipnc-touch.webp)

### Vom Entwurf zum Programmlauf

In **GEN** lassen sich zum Beispiel eine kreisrunde Tasche oder eine
Innenkontur mit Tiefe, Werkzeugdurchmesser und Wiederholungen definieren.
**CODE** zeigt das erzeugte oder importierte Programm mit seiner Werkzeugbahn
und einer Fahrzeitschätzung, sobald sie verfügbar ist. Der ESP32-P4 prüft die
Bahn für die tatsächliche Maschinenposition und die gesetzten Fahrgrenzen.
Beim Fahren lässt sich das Tempo anpassen. Pause bremst kontrolliert ab und
hält den Auftrag zum Fortsetzen bereit. STOP bricht die Bewegung ab.
[Unterstützter G-Code](docs/PROGRAMS.md) · [Beispielprogramme](examples/)

![PipNC CODE mit G-Code-Editor und Werkzeugbahn in drei Ansichten](docs/images/pipnc-gcode.webp)

*Screenshots der ESP32-P4-Weboberfläche mit Beispieldaten.*

## Einrichtung

### 1. Hardware und Firmware vorbereiten

#### Stückliste der Steuerung

| Anzahl | Hersteller | Artikel | Aufgabe im Aufbau |
| ---: | --- | --- | --- |
| 1 | Waveshare | [ESP32-P4-Module-DEV-KIT](https://docs.waveshare.com/ESP32-P4-Module-DEV-KIT), SKU 30560 | PipNC-Steuerung mit ESP32-C6 für WLAN, 16 MB Flash und 32 MB PSRAM |
| 1 | Beckhoff | [EK1100](https://www.beckhoff.com/de-de/produkte/i-o/ethercat-klemmen/ek-ec1xxx-bk1xx0-ethercat-koppler/ek1100.html) | EtherCAT-Koppler für die Klemmenstation |
| 1 | Beckhoff | [EL1018](https://www.beckhoff.com/de-de/produkte/i-o/ethercat-klemmen/el-ed1xxx-digital-eingang/el1018.html) | Acht digitale 24-V-Eingänge für Maschinensignale |
| 1 | Beckhoff | [EL2008](https://www.beckhoff.com/de-de/produkte/i-o/ethercat-klemmen/el-ed2xxx-digital-ausgang/el2008.html) | Acht digitale 24-V-Ausgänge, davon drei für Alive, Spindel und Kühlung |
| 3 | Beckhoff | [EL7041](https://www.beckhoff.com/de-de/produkte/motion/kompakte-antriebstechnik/i-o-komponenten/el7041.html) | Je eine Schrittmotorklemme für X, Y und Z in dieser Reihenfolge |

Der RJ45-Anschluss des Controllers führt zum EK1100. Die Klemmen folgen in
der Reihenfolge der Tabelle. Zum Abschluss der Station gehört eine E-Bus-Endkappe,
zum Beispiel die [Beckhoff EL9011](https://www.beckhoff.com/de-de/produkte/i-o/ethercat-klemmen/el-ed9xxx-system/el9011.html).

![Elektronikfach der CNC mit Beckhoff-EtherCAT-Klemmen und Stromversorgung](docs/images/pipnc-elektronikfach.jpg)

*Der EtherCAT-Strang im Elektronikfach der Testmaschine.*

[Hardware und geprüfter Aufbau](docs/ESP32-P4.md#feste-hardware)

#### Firmware bauen und installieren

```sh
git clone https://github.com/drvolcano/PipNC.git
cd PipNC
bash tools/esp32-p4/setup.sh
bash tools/esp32-p4/build.sh all
```

Die Pakete liegen unter `build/ESP32-P4-release/`. `legacy` ist für
P4-Siliziumrevisionen 0.0 bis 1.99, `rev3` für 3.0 bis 3.99. Für den
Erstflash das Board an **USB TO UART** anschließen. Im passenden Paket eine
Python-Umgebung einrichten und den tatsächlichen Port aus der Liste wählen.
Die Befehle hier verwenden `rev3`.

```sh
cd build/ESP32-P4-release/rev3
python3 -m venv .venv-flash
. .venv-flash/bin/activate
python -m pip install -r requirements-flash.txt
python -m serial.tools.list_ports -v
python flash.py --bundle . --verify-only
```

Anschließend `python flash.py --bundle . --port <Port>` mit dem ermittelten
Port aufrufen. [Toolchain, Flash-Umgebung und Erstinstallation](docs/ESP32-P4.md#bauen-und-erstinstallation)

### 2. SD-Karte konfigurieren

Die Vorlagen in das Wurzelverzeichnis der SD-Karte kopieren und auf den
Aufbau abstimmen.

| Datei auf der SD-Karte | Inhalt |
| --- | --- |
| `Network.ini` | WLAN-Modus, SSID, Passwort, Hostname und privater Admin-Schlüssel mit 48 kleinen Hexzeichen. [Vorlage](src/firmware/Network.example.ini) |
| `Machine.ini` | Achsparameter, Referenzfahrt und EL7041-Konfiguration. Die Werte müssen zur Maschine passen. [Vorlage](src/firmware/Machine.example.ini) |
| `POS.ini` | Optionale Speicherplätze, Werkstücknullpunkte und Fahrgrenzen. [Vorlage](src/firmware/POS.example.ini) |

Programme liegen unter `/GCODE`, Werkzeugdateien unter `/Tools`. Ausgefüllte
Netzwerkdateien und Zugangsdaten gehören in den privaten Arbeitsbereich.
[Konfigurationsdateien und SD-Karte](docs/ESP32-P4.md#getrennte-konfiguration-und-nutzdaten-auf-sd)

### 3. Oberfläche öffnen

Im WLAN `http://pipnc.local/` öffnen, wenn der Beispielhostname `pipnc`
verwendet wird und mDNS verfügbar ist. Alternativ die zugewiesene IP-Adresse
verwenden. Vor dem ersten Programmlauf die Maschinen- und Buszustände in
**CORE** und **CAT** prüfen. Nach dem Quittieren und Referenzieren lässt sich
über **POS** der Werkstücknullpunkt setzen.
[Bedienung](docs/manual.md) · [WLAN und Firmware-Updates](docs/ESP32-P4.md#wlan-und-updates)

## Wie die Steuerung aufgebaut ist

Der **CORE** verarbeitet EtherCAT und führt die Bewegung im 1-ms-Takt aus.
Der Vorlauf berechnet Sollpositionen und stellt sie über einen begrenzten
Puffer bereit. WLAN, Browserkommunikation, G-Code-Aufbereitung und
SD-Dateizugriffe laufen außerhalb des Regelzyklus. Die **Bedienfreigabe**
regelt, welcher Browser neue Bewegungen anstoßen kann.
[Aufgaben und Schnittstelle des CORE](docs/ESP32-P4-CORE.md)

## Dokumentation

- [Dokumentationsübersicht](docs/README.md)
- [Firmware, Konfiguration und Prüfstand](docs/ESP32-P4.md)
- [VS-Code-Workspace](PipNC.code-workspace)
- [Build- und Flashwerkzeuge](tools/esp32-p4/) und [Offline-Tests](tests/esp32-p4/) mit `make test`
