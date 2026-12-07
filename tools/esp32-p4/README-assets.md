# Originale PipNC-Oberfläche als Flash-Assets

Stand17.11.2026:0.3.19/UI9 ist gesund bereitgestellt. Beide SDK-Builds,
196 Frontendfälle,12 Asset-Sanitizertests und32Routen/61 bytegenaue Geräte-
antworten bestanden. Allgemeine keygebundene WASM-Zeichnung und bytegenaues SD-
Öffnen sind geprüft. Der0.3.18-Fehler der verlorenen GUI-Speicherquittung ist
behoben; der tatsächliche35-Byte-Save-/Overwrite-/Open-Roundtrip bestand.
Der einmalige Boot-Nullstart scheiterte bei stromloser Station an PHY-Link-down
mit null Buszyklen und Nullausgängen. Die erfolgreiche OP-Bootabnahme, physisches
HOME und Fahrten bleiben ausstehend. Der letzte komplette
180-s-Nullausgangslastnachweis gehört zu0.3.15, der lesende CAT/CORE-Nachweis zu0.3.16.
Der ESP verwendet die Original-GUI im selben Flash-/OTA-Paket
wie die Firmware. Im isolierten ESP-Zweig entfällt die Hardwareadapterauswahl;
die einzige Anbindung ist EtherCAT.

`assets.py` verpackt ausschließlich feste Browserrouten. Dazu gehören
`/program-generator.js`, `/program-files.js`, `/program-preview.js` und
`/program-preview-worker.js` aus `src/frontend/pages/programs/`. Der Previewmanager
wird vor der GEN-/CODE-Seite geladen. Die beiden festen generierten Routen
`/program-preview-module.js` und `/program-preview.wasm` stammen ausschließlich
aus `build/browser-preview`. Der [Assettest](../../tests/esp32-p4/test_assets.py)
prüft Routen, Dateizuordnungen und MIME-Typen gegen feste Sollwerte.
Quellen sind `src/frontend/` und genau diese beiden generierten Compilerdateien,
keine separate ESP-Oberfläche und kein neuer Layout-Build.
Der bei der Übernahme geprüfte Pi-Referenzstand ist
`0179ac259f4cf3d0943209ef3f93ffa444197776`; dessen `src/frontend/` war bytegleich
mit dem ESP-Ausgangsstand `566c9f201359a39dbb75666c67d4d3bba9ec449f`.
Das ist eine Herkunftsangabe, keine Aussage über spätere Änderungen.

Die HTML-Datei wird wie im Pi-Server mit `signal-markup.html` zusammengesetzt.
Der Assetpacker übernimmt die eingecheckten HTML-/CSS-/JavaScript-/PNG-/Manifest-
Quellen sowie die beiden fertigen WASM-Buildprodukte, minifiziert selbst nichts
und schreibt keine Quelldatei. Die kleinen
ESP-Anpassungen an Transport, Heartbeat, CAT-Metadaten und Wartungssektion sind
normaler Quellcode in `src/frontend/`, kein zweites Layout und keine versteckte
Build-Umschreibung. Er erfasst nur eine feste
Allowlist; Konfiguration, Laufzeitdaten, INIs und beliebige Zusatzdateien gelangen
nicht in das Paket. Fehlende, leere, zu große oder verlinkte Quellen sind Fehler.

```sh
python3 tools/browser-preview/build.py
python3 tools/esp32-p4/assets.py --frontend src/frontend --output build/p4-assets
python3 -m unittest discover -s tests/esp32-p4 -p test_assets.py -v
P4_ASSETS_SANITIZE=1 python3 -m unittest discover -s tests/esp32-p4 -p test_assets.py -v
```

Erzeugnisse liegen ausschließlich im Buildordner:

- `pipnc_assets.bin`: ein Binärpaket mit Identity und optionalem Gzip pro Textdatei;
  PNG bleiben Identity. `/` und `/ipad` teilen die iPad-Oberfläche. `/panel.html`
  liefert die klassische Oberfläche.
- `p4_assets_index.h`: kompakter C-Index mit Routen, MIME, Offsets, Längen, ETags.
- `p4_assets_manifest.json`: SHA-256 jedes Quellfiles und jeder Antwortvariante,
  Gesamthash und optional die ausdrücklich übergebene `--source-revision`.
  Tatsächliche Dateihashes sind maßgeblich; ein Revisionslabel prüft keine Git-Historie.

Der Browsercompiler wird mit dem lokal aktivierten Emscripten7.0.0 aus
`.local/emsdk` gebaut; `build.py` verwendet dessen eigenen Python und lädt
nichts herunter. Factory: `createPipNcPreviewModule`, Worker-/Node-Laufzeit,
`DYNAMIC_EXECUTION=0`, Safari-Untergrenze15 und begrenztes Speicherwachstum.
Die fünf C-Quellen sind Wrapper, gemeinsamer Compiler, cJSON und zwei portable
Mbed-TLS-SHA-Dateien. `build/browser-preview/manifest.json` erfasst tatsächliche
Inputhashes einschließlich Headern/Lizenzen, Compiler/Optionen und Artefakthashes,
ohne absolute Quellpfade. Der Loader enthält die vollständigen Third-Party-
Notices als geschützten Kommentar. Die Paarerzeugung ist gegen parallele
Legacy-/Rev3-Konfigurationen verriegelt; unveränderte Inputs bewahren mtimes.
Erzeugnisse gelangen nicht in `src/frontend/` oder Git. Der Packer liest außerhalb
von `src/frontend/` nur zwei feste Dateizuordnungen, kein allgemeines `../` und
keine weiteren Builddateien. WASM wird mit `application/wasm` ausgeliefert.

Dateireihenfolge und Gzip-Metadaten sind fest. Wiederholungen mit derselben
Python-/zlib-Werkzeugkette ergeben dieselben Bytes. Unterschiedliche zlib-Versionen
können andere gültige Gzip-Bytes erzeugen; die Identity-Hashes bleiben gleich.
Der Generator zeichnet keine absoluten Quellpfade oder Dateizeiten auf.

## Integration durch den Firmware-Build

Der neue Lookup `p4_assets.c` benötigt den erzeugten Header im Include-Pfad und
das Paket als **BINARY**, nicht `EMBED_TXTFILES` (keine angehängten NUL-Bytes):

```cmake
# Nach erfolgreicher Asset-Erzeugung, und nachdem COMPONENT_LIB existiert:
target_include_directories(${COMPONENT_LIB} PRIVATE "${asset_output}")
target_add_binary_data(${COMPONENT_LIB} "${asset_output}/pipnc_assets.bin"
                       BINARY RENAME_TO pipnc_assets_bin)
```

`p4_assets.c` wird zusätzlich in `SRCS` aufgenommen. Der Generator muss vor dessen
Kompilierung laufen und von allen Allowlist-Quellen abhängen. Der aktuelle
Main-CMake-Abschnitt baut den lokalen Browsercompiler davor und verfolgt seine
Source-/Header-/Lizenzabhängigkeiten. Neue Browserrouten
erfordern eine ausdrückliche Ergänzung der Allowlist; der Paritätstest vergleicht
sie mit dem Pi-Server. Generatorfehler müssen den Build abbrechen.

`p4_assets_find(uri, accept_gzip, &asset)` liefert nur unveränderliche Flash-Slices,
ohne Heap, Dateisystem oder Dekompression. Der HTTP-Handler handelt Gzip korrekt
aus, setzt gegebenenfalls `Content-Encoding: gzip`, `Vary: Accept-Encoding`, MIME,
ETag und exakte Länge und sendet begrenzte Chunks. Identity ist stets vorhanden.
Ein Query-Suffix wie `/?observe=1` verändert die Route nicht. Unbekannte Pfade
bleiben 404; dynamische API-/WS-Routen behandelt der Server separat.

Die Originalseite braucht in der CSP mindestens lokale Scripts/Styles, lokale
PNG/Manifest-Dateien, SVG/Inline-Styles gemäß dem Pi-Vertrag und lokale WebSockets.
Die lokale Vorschau ergänzt gezielt `script-src 'wasm-unsafe-eval'` und
`worker-src 'self'`; ein allgemeines JavaScript-`unsafe-eval` wird dafür nicht benötigt.

## Backendvertrag und begrenzte ESP-Ergänzungen

Die Firmware stellt einen echten WebSocket unter `/ws` mit dem ursprünglichen
PipNC-Nachrichtenformat bereit. Große Datei-/Compiler-RPCs und genau die
angebotenen persistenten POS-Aktionen nutzen `/api/ui-request` mit privatem,
sitzungsgebundenem Request-Token. Die native Ownerkennung wird nicht an den
Browser ausgegeben. Bewegungsbefehle, Heartbeats und `state_barrier` bleiben
auf dem geordneten WebSocket; kein Browser-WebSocket wird vorgetäuscht.
Socket-/Epochwechsel, Frische, Ergebnis-/ACK-Korrelation und ungewisse
Start-/Fortsetzenantworten bleiben an die jeweiligen Sitzungen gebunden.

Ab0.2.17 ist der normale GUI-/WS-/Dateikanal wie beim Pi ohne zusätzlichen
HTTP-Basic-Login erreichbar. `/?observe=1` und `/ws?observe=1` sind weiterhin
reine Beobachter. Bedienhoheit und aktuelle Sitzung/Epoch/Frische bleiben
Voraussetzungen für Bedienaktionen. Privilegierte Wartungs-/Update-REST-APIs
behalten ihren Adminschutz. Schlüssel und private INIs gelangen nicht ins Paket.
Eine spätere ins Design integrierte optionale PIN steht nur auf der TODO-Liste.

Ab0.3.1 nutzt `program_compile` am ESP die gemeinsame analytische IR ohne
obligatorische Zeichnung. Quelle, kanonischer Dokument-Schlüssel und exakter
`compile_context` bleiben gebunden. Die Oberfläche zeigt ausdrücklich, wenn
keine Bahnzeichnung vorhanden ist; das verhindert keinen validierten Start.
GEN erzeugt NC lokal im Browser und zeigt eine nominale Live-2D-Skizze mit
nummerierten Musterpositionen1…N. Erzeugen übergibt direkt an CODE; nur dort
laufen native Compilerprüfung und die separat gebundene Browserzeichnung. Ein
unabhängiger C-Referenzsatz enthält48 Fälle (16 gültig/32 Fehler). Der P4-
`program_generate`-RPC und seine Referenz auf den C-Generator sind entfernt;
ungebrauchte Generatorsektionen können beim Firmwarelink entfallen. Die native
Pi-Laufzeit bleibt unverändert; nur die statische JS-Route wurde im isolierten
Checkout ergänzt, nicht am produktiven Pi. Der früher erwogene externe PNG-Weg
ist nicht implementiert; die allgemeine Vorschau nutzt stattdessen den
gemeinsamen C-Interpreter als WASM im lokalen Worker. Unterstützte importierte
oder editierte NC-Quellen erhalten denselben Zeichenweg wie GEN. Der ESP liefert
die vollständige Werkzeug-/Profilkopie; der Wrapper verlangt den identischen
nativen Dokument-Key, bevor Segmente, Werkzeugbreiten und echte Instruction-
Zuordnungen übernommen werden. Native Bounds, Key und Laufsteuerung bleiben
maßgeblich. Fehler oder unpassender Kontext zeigen keine erfundene Zeichnung.
Quelltext, wirksamer Werkzeug-Ø und exakte Revision bleiben im Compilekontext
gebunden, auch nach Epochwechsel. Dirty-Zeilenentwürfe und überholte asynchrone
Ergebnisse werden nicht überschrieben oder neu zugeordnet.
Die ganze Quelle und analytische Geometrie werden vor RUN geprüft, anschließend
plant CPU0 kleine Fenster für CPU1 voraus. Eine Fensterdauer ist keine Gesamt-ETA.

Der separate SD-Dialog `/program-files.js` verwendet vorhandene List-/Load-/
Save-RPCs; er löscht oder repariert keine Dateien. Lokale Öffnen-/Speichern-
Funktionen heißen Importieren/Exportieren. Laden ist kein Compile oder Start;
geänderte Quelle, Socket oder Epoch entwerten offene Antworten. Save bleibt
an aktuelle Bedien-/Stillstandsbedingungen und die native Dateisperre gebunden.
Die0.3.19-Korrektur trennt die noch offene Quittung einer bereits angenommenen
eigenen Speicheroperation vom zugehörigen temporären UPDATING-Gate. Ein späterer
Freigabeverlust derselben Verbindung darf den bestätigten Commit anzeigen,
erteilt aber keine neue Schreibfreigabe. Socket-/Epochwechsel, Disconnect oder
Schließen verwerfen offene Antworten. Die0.3.18-Abnahme hatte den Dateicommit
bytegenau bestätigt, aber die GUI-Quittung verworfen; der erneute vollständige
Speichern-/Überschreiben-/Öffnen-Roundtrip bestand auf0.3.19 mit35Byte. Eigene
Testdatei entfernt, sieben ursprüngliche Programme unverändert; kein AutoRetry
oder AutoSTOP des Masters.

Signalnamen, Beschreibungen, Einheiten, Bit-/SDO-Erklärungen, die erwartete
Sechsteilnehmerbelegung und die GPTimer-Bezeichnung liegen statisch in den
bereits geladenen Browserdateien. Der ESP sendet echte Werte und tatsächliche
Vendor-/Produkt-/Revisions-/AL-Daten. Die CAT-Seite kennzeichnet die erwartete
Belegung ausdrücklich und ordnet einer fehlenden/falschen Karte keine PDO-Werte
zu. Aus Roh-DI wird keine Not-Halt-Funktion erfunden. Die vom ESP angegebene
Heartbeatperiode beträgt50ms; der alte Pi-Pfad bleibt bei200ms.

Der aktuelle ESP-Vertrag hat UI-Version9. Alte UI8-Tabs verlieren über das
vorhandene Mismatch-Gate ihre Bedienbindung und erhalten einen Reloadhinweis;
das ist keine Maschinenstörung. Die neue Browserdatei kennt UI5…9, bestätigt
Zustände nur bei explizit bekannter UI8/9 und nie bei unbekannter Future10.
Der seit UI8 vorhandene Ein-Frame-/Zustands-ACK-Vertrag bleibt unverändert,
einschließlich ACK vor READY und einmaligem Reloadhinweis trotz offenem Bootstrap.
`type:view` mit `page`, monotonem `view_id` und `controller_epoch` bestellt nur
den Zusatz einer Seite; dieselbe Basis bleibt für alle Seiten erhalten.
MAN/TOUCH/GEN/HLP brauchen keinen Zusatz. Alle anderen verwenden POS-/CODE-/
TOOLS-/PAR-/CAT-/CORE-Zusätze. Die Sichtwahl hat keine Bewegungsautorität.
Socket-/Epoch-/Owner-/Frische- und Gestenprüfungen bleiben erhalten. Die
Major-Prüfung ist kein Vergleich jedes einzelnen Asset-Buildhashes; Assetformat1
und vorhandene Kommandos/Fristen ändern sich durch UI9 nicht.

CAT enthält Adapterstatuskopf und Hardware-/Protokollwerte einschließlich des
nur für CAT übertragenen `ethercat.receive_timing`. CORE zeigt Regler, Planer,
GUI-Verbindungen und CPU1-Gesamtzyklus mit aggregiertem Buszeitanteil. Alte sichtbare Werte bleiben bei
Transportlücken dekorativ stehen; ein gemeinsamer, um100ms verzögerter Toast
„Verbinde…“ zeigt Seitenwartezeit/Timeout an. Korrekte neue null-/REF-Verlust-
Daten bleiben ungültig. Die sichtbare Darstellung ist keine Befehlsautorität.

Live-JSON wird direkt in einen einmalig angelegten PSRAM-Sendepuffer geschrieben;
Objektschlüssel haben statische Lebensdauer, Werte bleiben eigene Kopien.
Zu große Antworten behalten den vorhandenen begrenzten Fallback. WebSocket-
Sendungen verwenden MSG_DONTWAIT und einen absoluten100-ms-Gesamttermin mit
begrenztem Warten auf Schreibbarkeit. Positive Teilsendungen werden exakt
fortgesetzt; nach Fehler/Fristablauf folgt keine zweite Nachricht oder Wiederholung
auf derselben Sitzung. Die synchrone lwIP-Task-Übergabe ist kein harter
Echtzeitnachweis des Webservers. EtherCAT bleibt unabhängig auf CPU1.

`/controller-page.js` bindet `src/frontend/pages/settings/controller.js` ein. Das
Modul bietet nur beim ESP in CAT die expliziten Start-/Nullprüf-/STOP-Aktionen;
PAR bleibt für Parameter. Es liest sichtbar höchstens mit1Hz und löst selbst
keinen automatischen Start, HOME oder Owneranspruch aus. Der separate native
Bootpfad darf ab0.3.17 nach gesundem Init/OTA-Bestätigung einmal Nullausgänge
starten. STOP/Fehler/neue Lifecycleabsicht verwerfen ihn; kein Retry oder
Bezugrestore. Dieser echte Bus-OP-Bootnachweis steht noch aus. OTA gehört nicht
zu dieser CAT-Sektion und erfolgt weiterhin über den geprüften Upload-Helfer.

Header und Seitenköpfe zeigen Status/Owner/konkrete Ursache ohne redundante
Hinweisblöcke. CORE sowie HLP/PAR verwenden die gemeinsamen kantigen
Randmarkierungen. HLP hat sechs Themen für alle39 erhaltenen Einträge;
Auswahl und mobile Zurücknavigation verändern keine Parameter oder Fahrbefehle.
Parken/Antasten sowie M6 sind keine behaupteten Fähigkeiten der ESP-Fassade;
M6 wartet auf den Messtaster.

Unter0.2.16 bestanden der echte
Sechsteilnehmerbus180s mit Nullausgängen und CPU1-Shadow einschließlich
virtuellem HOME/Programm. Die große GUI-Kugelvorschau wurde während realem
Busbetrieb vollständig und quellenidentisch beantwortet; größter Gesamtzyklus
698µs. Eine weitere Prüfung mit Bedienübernahme und großem GUI-Auftrag bestand
bei maximal189,925ms Owner-State-Abstand. Tatsächliche ESP-Achsfahrten fehlen.
Der Aufbau nutzt eigene5V und EtherCAT;48V bleibt bis zur Benutzerreferenzfahrt aus.
Unter0.3.1 bestand die große öffentliche GUI-Kompilierung ohne Zeichnung in
17,125s:493161 Antwortbytes, exakte Quelle und derselbe Dokument-Schlüssel,
Owner-Zustandsabstand maximal124,237ms. Der separate Offline-Planerbenchmark
erreichte READY nach105,318s mit14s erstem Vorlauf; daraus folgt noch kein
vollständiger Nachschub-/Bus-/Fahrnachweis dieser Firmware.
