# Bedienseiten

0.3.19/UI9 ist im isolierten ESP-Checkout gesund bereitgestellt. Beide SDK-
Builds,196 Frontendfälle,12 Asset-Sanitizertests und32Routen/61 bytegenaue
Geräteantworten bestanden. Allgemeine Browserzeichnung und SD-Laden sind geprüft;
die auf0.3.18 verlorene Speicherquittung ist korrigiert. Tatsächliches Speichern,
zweiter ausdrücklicher Überschreibklick und Wiederöffnen bestanden mit35Byte.
Die sieben ursprünglichen Programme sind erhalten. Der einmalige Boot-Nullstart
scheiterte bei stromloser Station an PHY-Link-down mit null Buszyklen und
Nullausgängen. Ein erfolgreicher OP-Bootstart, HOME und Achsfahrten fehlen. Die bisherigen Geräte-
nachweise sind in [ESP32-P4](../../../docs/ESP32-P4.md) versionsgebunden beschrieben. Ende: idle/MasterSTOP, kein Owner, REF/Enable/AUX/DO0.

| Ordner | Seite |
| --- | --- |
| `help/` | HLP: sechs Themen mit allen39 Befehls-/Erklärungsinhalten |
| `programs/` | GEN: lokale NC-Erzeugung und nominale2D-Form-/Musterskizze; CODE: Editor, native Compilerprüfung, allgemeine Browser-WASM-Zeichnung, SD-Dateidialog und Programmbedienung |
| `settings/` | PAR: Maschinenparameter und Darstellung |
| `tools/` | TOOL: Werkzeugtabelle |
| `touch/` | TOUCH: XY-Kugel und Z-Fläche |
| `memory/` | POS: A–F, Nullpunkte und zusätzliche Grenzen |
| `ethercat/` | CAT: EtherCAT-/PDO-/LRW-/AL-/WKC-Diagnose und explizite Controlleraktionen |
| `core/` | CORE: Regler, rollierender Planer, GUI-Verbindungen und CPU1-Zyklus mit aggregiertem Buszeitanteil |

Seiteneigene JavaScript- und CSS-Dateien heißen `page.js` und `style.css`.
`programs/generator.js` ist die zusätzliche reine Browserbibliothek für GEN;
`/program-generator.js` wird vor `/program-pages.js` geladen. Der P4 nimmt keine
`program_generate`-RPC mehr an. Erzeugen übergibt NC direkt an CODE; Werkzeug-Ø
und exakte Revision bleiben im Compilekontext erhalten, auch über Epochwechsel.
Dirty-Zeilenentwürfe und überholte asynchrone Ergebnisse dürfen nicht ersetzt werden.

`programs/preview.js` und `preview-worker.js` ergänzen die allgemeine Zeichnung
für unterstützte NC-Quellen. Der Worker lädt denselben C-Interpreter als
`/program-preview-module.js` plus `/program-preview.wasm`. Beide Dateien werden
nur unter `build/browser-preview` erzeugt. Vollständige Werkzeug-/Profilkopie,
Compilekontext, Quelle und exakter nativer Dokument-Key binden das Ergebnis;
die Zeichnung ersetzt keine nativen Bounds, Laufmetadaten oder Startfreigabe.
`programs/files.js` ist der SD-Dialog für Auflisten, Laden und Speichern.
Lokale Dateien werden ausdrücklich importiert/exportiert. Dateiladen kompiliert
oder startet nichts und übernimmt keine Antwort über geänderte Quelle,
Verbindung oder Epoch hinweg; Server und frische Bedienfreigaben bleiben maßgeblich.
Die0.3.19-Korrektur betrifft nur die noch offene Quittung einer bereits
angenommenen eigenen Speicheroperation während ihres temporären UPDATING-Gates.
Ein späterer Freigabeverlust verhindert neue Writes, löscht aber nicht die
faktische Quittung eines bereits angenommenen Commits derselben Verbindung.
Socket-/Epochwechsel, Disconnect oder Schließen verwerfen offene Antworten.

Das Panelgerüst, gemeinsame Instrumente und übergreifende Styles bleiben im
[Frontend-Hauptordner](../). HLP/PAR behalten Master/Detail und mobile Zurück-
navigation, mit gemeinsamen kantigen Bereichsköpfen. Status-/Owner-/Frische-
prüfungen bleiben unabhängig von dekorativ behaltenen Inhalten wirksam.
Die 32 Browser-Routen verwaltet der [ESP-Assetpacker](../../../tools/esp32-p4/assets.py).
