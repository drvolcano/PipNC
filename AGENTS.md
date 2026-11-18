# PipNC auf dem ESP32-P4

## Arbeitsbereich

Die aktuelle PipNC-Software liegt auf `main`. Der lokale Arbeitsordner ist
`~/Documents/Geräte/CNC/PipNC` mit `PipNC.code-workspace`. Einstieg über
`src/firmware/main/` (Firmware), `src/frontend/` (GUI) und `src/backend/` (gemeinsamer
C-Kern). EtherCAT ist die einzige Maschinenanbindung. Für den aktuellen Stand und
Build-/OTA-Schritte siehe die passenden Abschnitte in [ESP32-P4](docs/ESP32-P4.md).
Der Arbeitskontext umfasst die ESP32-P4-Software. Pi, WinPC-NC, Schaltplan,
Verdrahtung und Schrittmotortreiber nur bei einem ausdrücklichen Bezug laden.

## Software und Bedienung

- [Architektur](docs/ESP32-P4-ARCHITECTURE-AUDIT.md) und [CORE](docs/ESP32-P4-CORE.md)
  beschreiben die Zuständigkeiten. CORE und EtherCAT starten automatisch und
  laufen unabhängig von Browser, Bedienfreigabe und Dateizugriff. EtherCAT
  verbindet sich nach einem Ausfall selbst wieder. CORE verwaltet Bewegungsfreigabe,
  Ursachen und Quittierung. Bediensperre blockiert den Start neuer Bewegungen, der
  laufende Ablauf und STOP bleiben verfügbar.
- In der Zielarchitektur besitzt CORE EtherCAT direkt und tauscht Befehle und Zustände
  intern aus. Der Dateidienst außerhalb des CORE lädt und speichert G-Code,
  Tools und Settings. Tools und POS sollen dort als RAM-Schattenkopien liegen.
  Programmpause rampt geregelt aus und hält den Auftrag zum Fortsetzen.
  Programmstop ist ein harter NC-STOP. Ein NC-STOP bei bestätigtem
  CORE-Leerlauf kann vorhandenes HOLD und den Maschinenbezug erhalten.
- Das Backend liefert Kennungen und Werte. Der Browser übersetzt Meldungen und
  erzeugt GEN/CODE-Vorschauen. Der native Kern plant und fährt die tatsächliche
  Bahn. Basisdaten, Seitenzusätze und große Dateien haben getrennte Datenpfade.
- CAT zeigt Bus- und Klemmenwerte, CORE die Steuerung. Die zentrale Statuszeile
  zeigt Maschinenzustand, Abläufe und die Verbindung zur Maschine in
  Bedienersprache. Ein Seitenwechsel erzeugt dort keine Meldung.
  Dafür gibt es ausschließlich das vorhandene Meldungsfeld neben Online/Offline.
  Ein empfangener, aktueller Maschinenstatus ergibt „Online“ und
  Maschinenstatus. Beim Verbindungsaufbau und bei fehlenden aktuellen Daten
  stehen „Offline“ und „Verbinde …“.
  „Kein Ablauf aktiv“ ist der neutrale Leerlauftext für das sonst leere Feld.
  Bei entsperrter Bedienung zeigt der Platz für „Quittieren“ den Hinweis
  „Störung“, solange die Meldung noch nicht quittiert werden kann. Der
  CORE-Zustand „Maschine ausgeschaltet“ belegt diesen Platz mit dem
  gelben Hinweis „Ausgeschaltet“.
  Programmknöpfe, „Quittieren“ und „Störung“ nutzen denselben Platz.
  Bedienknöpfe und Lock teilen sich die Fläche mit dem Bedienen-Schieber.
  STOP steht unabhängig davon rechts.
  Layout und Brackets bleiben auch bei wechselndem Status stabil. HLP ist eine Befehlsreferenz.
- Bedienereingaben exakt übernehmen oder begründet ablehnen. Referenzschutz,
  Grenzrevision, Achszuordnung und Betriebsparameter bewahren. Gespeicherte
  Diagnosedaten dienen nicht als Maschinenbezug oder Queue. M6 bleibt bis zum
  Messtaster zurückgestellt.
- Einstellungen auf SD: `Network.ini` privat, `Machine.ini` für die Maschine,
  `POS.ini` für POS, je Werkzeug eine Datei unter `/Tools`, Programme unter
  `/GCODE`. Firmware und GUI bilden ein gemeinsames OTA-/Flash-Paket.

## Prüfen und bereitstellen

- Vor Änderungen den aktuellen Git-Stand prüfen. Tests zuerst ohne Maschine.
  `make test` prüft Host-Code und GUI. Für Änderungen am Gerät gilt das
  passende SDK-Buildprofil aus der ESP32-P4-Dokumentation.
- Vor jeder vom Agenten ausgelösten Fahrt die konkrete Fahrt ankündigen und
  eine frische ausdrückliche Anwesenheitsbestätigung abwarten. Eine Frage nach
  dem Softwarestand ist eine Frage an den Agenten. Sie löst keinen Maschinenbefehl aus.
- Vor OTA Zielgerät und Paket prüfen. Release und Feldprüfung getrennt
  dokumentieren. Prüfbelege lokal im Ordner `Codex/` neben diesem Checkout ablegen.
  Zugangsdaten, private INIs, Rohmitschnitte und Firmwarepakete bleiben lokal
  unter `.local/` bzw. `build/`. Fremde Änderungen erhalten.
