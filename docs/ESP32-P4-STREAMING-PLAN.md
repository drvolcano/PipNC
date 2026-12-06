# ESP32-P4: analytische IR und rollierende Bewegungsplanung

Für die Abarbeitung ab Version 0.3.71 gilt die Beschreibung des
[CORE-Sollwertpuffers](ESP32-P4-CORE.md#zuständigkeit-des-core). Dieses
Dokument beschreibt den früheren Stand mit rollierenden Geometriefenstern
bis in die Abarbeitung.

Stand17.11.2026:0.3.19/UI9 ist gesund per OTA bereitgestellt. Beide SDK-Builds,
196 Frontendfälle,12 Asset-Sanitizertests und32Routen/61 bytegenaue Geräte-
antworten bestanden. Allgemeine keygebundene WASM-Zeichnung und bytegenaues SD-
Laden sind geprüft. Die auf0.3.18 verlorene GUI-Speicherquittung im eigenen
UPDATING-Zustand ist korrigiert; tatsächliches Speichern, ausdrückliches
Überschreiben und Wiederöffnen mit35Byte bestanden. Alle sieben ursprünglichen
Programme bleiben erhalten. Zehn lesende Seitenwechsel und das UI8→UI9-Gate
sind ohne Owner-/Maschinenbefehle geprüft; reale Fehler behalten Diagnosevorrang.
Der einzige Boot-Nullstart scheiterte bei stromloser
EtherCAT-Station an PHY-Link-down: ein Versuch, null Buszyklen,
Ausgänge/REF/Enable/AUX0 und kein Owner bei diesem Versuch. Der Benutzer hat
die Maschine noch nicht eingeschaltet; die erfolgreiche OP-Bootabnahme fehlt.
Ende der0.3.19-Prüfung: idle/MasterSTOP, kein Owner, REF/Enable/AUX/DO0.
GEN erzeugt NC lokal mit nominaler nummerierter2D-Skizze; nur CODE verwendet
den nativen Compilerweg. Eine allgemeine lokale CODE-Zeichnung aus demselben
C-Interpreter als Browser-WASM ergänzt seit0.3.18 die Anzeige; native Geometrie,
Bounds und Laufsteuerung bleiben auf dem ESP. Der P4-Generator-RPC entfällt, UI9
verlangt das bestehende Reload-Gate für alte UI8-Tabs. Der Bootstart enthält
keinen Shadow, HOME, Owner, Enable, Fahrbefehl oder Bezugrestore und wiederholt
sich nach STOP/Fehler nicht. Der0.3.16/UI8-Beleg beschreibt weiterhin den
damaligen lesend geprüften kleinen UI-Projektionswechsel:
Adapterstatuskopf und EtherCAT-Detailphasen wandern nach CAT, einschließlich
subscriptiongebundenem `ethercat.receive_timing`; CORE behält CPU1-Buszeitanteil,
Regler, Planer und GUI-Verbindungen. Mapper509453 Strict- und ebenso viele
Sanitizerprüfungen,147 Frontendfälle, beide vollständigen SDK-Builds,
OTA/Freshboot, zehn lesende Seitenwechsel,26Routen/49Antworten und die
Original-GUI-Sichtprüfung bestanden.
Für0.3.16 kein Busstart, Shadow, HOME oder Fahrversuch; Endzustand MasterSTOP,
kein Owner, REF0, Ausgänge0. Der letzte vollständige180-s-Lastpass bleibt
0.3.15/UI8:180,132s,180342Buszyklen, WKC12, sechs Teilnehmer,
25+25Byte, alle Ausgänge0, keine nativen Fehler oder ausgelassenen Alarme.
RT-Gesamtmaximum725µs (getrennte Maxima Bus500/Control385/Publikation109µs).
CORE:1424 Frames samt jeder Hostliste geprüft, größte Lücke232,329ms<250ms,
maximal drei Verbindungen (zweimal CORE, einmal CAT), alle ohne Bedienhoheit.
Shadow14973Zyklen/506µs/sieben Fensterübergaben, bytegenaues SD-Laden und
vollständiger GUI-Compile bestanden. Endzustand: MasterSTOP, kein Owner, REF0,
Ausgänge0. Das ist ein bestandener180-s-Versionslauf, kein WCET-/allgemeiner
WLAN-Dauerlastbeweis; physisches HOME und Achsfahrten bleiben ungeprüft.

Die früheren Fehlversuche bleiben getrennt:0.3.14 scheiterte vor dem HTTP-Versand:
letzter CORE-Frame bei+1,433s, Ladeanfrage+1,494s, Frischefehler+1,695s,
erste HTTP-Header erst+2,303s. Die809ms vor den Headern liegen vor der Wirkung
der neu eingeführten Body-Sendepausen.0.3.13 hatte zuvor trotz korrigierter
Pump-Priorität4 nach1,616s mit250,18ms CORE-Lücke abgebrochen; Wake36,5ms,
Queue67,8ms, Sendefehler0 und RT-Gesamtmaximum551µs waren getrennte Messwerte.
Keiner dieser Versuche ist ein180-s-Gesamtlastpass.
Die ab0.3.12 vorhandene CORE-Verbindungsliste ist am Gerät geprüft. Der damalige
Lauf scheiterte nach1,665s an256ms CORE-Lücke; alle drei Sitzungen waren UI8-
bereit und ohne Bedienhoheit. Alte Tabs erklären diesen Befund nicht.
Der frühere0.3.11-Teillauf bestand Shadow und180s realen Nullausgangsbus mit
paralleler CAT-/Datei-/Compilerlast:180120Zyklen, Gesamtmaximum739µs. Dessen
zusätzlicher CORE-Abbruch über500ms bleibt ein gesonderter ungeklärter Befund.
Sechs Hosted-Tasks sind aufCPU0 nachgewiesen. Der bestandene0.3.15-Lauf
ändert weder diese früheren Ergebnisse noch die ausstehende physische Abnahme.

Historische Messung: Der0.3.2-Gerätebenchmark erreichte mit der
484618-Byte-Kugel initial READY nach105,172s:12,033s IR/Schlüssel,1,021s
Übernahme und92,084s Geometrieprüfung/erster Vorlauf. Der erste Vorlauf umfasst
13,977s; das erste Nachfolgefenster benötigte469158µs über43 Producer-Batches.
Das ist kein vollständiges Geschwindigkeitsprofil des Gesamtprogramms.

Unter0.3.5 bestanden CPU1-Shadow mit sieben realen Fensterübergaben und ein
180-s-Nullausgangslauf am Sechsteilnehmerbus unter paralleler GUI-/HTTP-Last.
Der größte Gesamtzyklus lag bei714µs. Das ist **keine physische ESP-Fahrabnahme**
und kein allgemeiner Echtzeit-/Endurancebeweis für beliebige Programme.
Der0.3.7-Lastlauf wurde bei Zyklus3066 wegen Überschreitung des gemeinsamen
700-µs-Empfangsbudgets abgebrochen. Der gesonderte0.3.8-Lauf mit zusätzlichen
Phasenmessungen bestand180s mit Nullausgängen und paralleler GUI-/SD-/Compilerlast;
sein größter Gesamtzyklus betrug890µs. Beide Ergebnisse bleiben versionsgebunden,
die Ursache des0.3.7-Ausreißers ist nicht nachgewiesen.0.3.9 bindet Hosted/lwIP
aufCPU0; ein GUI-Großcompileversuch verlor die Bedienverbindung. Die weitere
0.3.10-Diagnose wies einen partiell übertragenen Zustandsframe mit anschließender
Sendefristverletzung nach.0.3.11 begrenzt mit UI8 die ausstehenden normalen
Zustände je Socket. Der bestandene Nullausgangs-/CAT-Teillauf erklärt den
zusätzlichen CORE-Beobachterabbruch nicht; ein alter GUI-Client ist bisher
nur ein Verdacht. Der Benutzer hat den Browserreload inzwischen bestätigt;
wegen der zuerst beauftragten0.3.12-Verbindungsanzeige begann kein0.3.11-Rerun.
Die Ursache bleibt offen; die damalige Browserinspektion war gesperrt.
Keine dieser Softwareänderungen ersetzt die
noch fehlende Gesamt- und physische Maschinenabnahme. Einzelheiten:
[Firmwarestand](ESP32-P4.md#implementierung-und-bereitstellung-unterscheiden).
Der ursprüngliche Analyseplan ist im
[historischen Ausgangspunkt](#historischer-ausgangspunkt-der-analyse) eingeordnet.

## Produktgrenze und vorhandene GUI

Editor, Geometrieeingaben, Generatoranbindung, Werkzeugkontext, Quellanzeige und
Istpunkt bleiben Teil der vorhandenen GUI. Die verbindliche G-Code-Auslegung
und Bewegungsplanung laufen auf dem ESP. Der Browser stellt dar; er erzeugt
keine autorisierte Fahrqueue und übernimmt keinen zusätzlichen Vollplaner.

UI9 überträgt gemeinsame Live-/Safety-/Laufdaten an jede Seite und nur ausdrücklich
bestellte Zusätze für POS, CODE, TOOLS, PAR, CAT und CORE. `view_id`, Socket und
Epoch binden ihre Übernahme. Ein verstecktes CODE löst nach Epochwechsel keine
große Hintergrundkompilierung aus; Quelltext bleibt erhalten, alte Compiler-
und Bedienautorität wird verworfen. Dekorativ behaltene Werte bei einer
Transportlücke ersetzen keine aktuellen REF-/Owner-/Freigabedaten.
Pro Socket bleibt höchstens ein normaler Zustand unbestätigt. Ein rein lesendes
`state_ack` quittiert die angenommene Sequenz mit deren Frame-Epoch; es ist
keine Bewegungs-/Ownerlease und keine Freigabe eines Planfensters. Die CPU0-/CPU1-
Fensterübergabe bleibt ein eigener nativer Vertrag mit eigenen Generationen und
ACKs. Browserzustands-ACK und Producer-/Executor-ACK dürfen nicht vermischt werden.
UI9-READY ist für die aktuelle P4-Firmware erforderlich; alte UI8-Tabs erhalten
Reload und keine Bedienbindung. Die neue Browserdatei kennt UI5…9, sendet
Zustands-ACKs nur für ausdrücklich bekannte8/9 und bestätigt keine Future10.

Die0.3.16-Projektion trennt die Diagnosebereiche: Adapterstatuskopf, LRW-/AL-
Empfangsphasen und WKC sind CAT-Inhalte. `ethercat.receive_timing` wird nur mit
passend bestelltem CAT-Zusatz übertragen. CORE behält die aggregierte Buszeit
im CPU1-Gesamtzyklus sowie Regler-/Planer-/GUI-Diagnose. Gemeinsame Safetydaten,
Befehls-/Owner-/Epoch- und native Fensterverträge bleiben unverändert.
Der0.3.15-Nullausgangslastbeleg bleibt versionsgebunden;0.3.16 hat einen
getrennten lesenden Projektions-/Darstellungsnachweis, keinen neuen Buslasttest.

Die ab0.3.12 implementierte CORE-Liste zeigt ausschließlich aktive WebSocket-
Sitzungen des ESP mit öffentlicher Verbindungskennung, IP/kurzer Browserkennung,
Rolle und unabhängig davon tatsächlicher Bedienhoheit, Datensicht sowie
Heartbeat-/Zustands-ACK-Alter. Sie wird nur mit bestellter CORE-Datensicht
übertragen, ohne LAN-Suche, Tokens oder neue Metadatenroute. MAN/TOUCH/GEN/HLP
bleiben in der Datensicht „Basis“. Die Liste ändert weder native Fensterübergabe
noch Befehls-, Lease-, Fristen- oder Ownershipvertrag und beweist keine Ursache
des0.3.11-Beobachterabbruchs. Im0.3.12-Lastlauf belegte sie die drei tatsächlich
UI8-bereiten Sitzungen ohne Bedienhoheit; dessen256-ms-Lücke wird nicht auf alte Tabs
zurückgeführt.0.3.13 hob den periodischen GUI-Anstoßtask aufCPU0 von Priorität2
auf4; Bulk-Worker3 und HTTPD4 blieben erhalten. Aufwachintervall und Queuewartezeit
werden jeweils als letzter Wert und Maximum in begrenzten POD-Feldern erfasst.
Der erneute250,18-ms-Abbruch zeigt, dass die korrigierte Priorität allein nicht
genügte.0.3.14 begrenzt nur GUI-RPC-Antworten auf4096-Byte-Stücke mit nominal
32ms Pause nach erfolgreichen nichtletzten Stücken. Das ergibt rechnerisch
etwa125KiB/s vor weiterem Aufwand, keinen belegten Durchsatz. Der instrumentierte
Fehllauf lokalisierte die Lücke aber vor diese HTTP-Ausgabe. SD-Karte an Slot0
und WLAN-SDIO an Slot1 teilen im SDK einen globalen Transaktionsmutex; eine
große Dateileseanfrage kann mehrere FAT-/SD-Transaktionen aneinanderreihen.
0.3.15 begrenzt `read_raw` auf4096Byte und gibt zwischen vollen Blöcken per
beim Start gesetztem Callback einen echten RTOS-Tick ab. Dateisperre, Limits,
Fehlerbehandlung und Byteidentität bleiben erhalten. Der kombinierte0.3.15-
Gerätelauf bestand damit. GUI-Priorität4 und RPC-Sendepausen bleiben.
Status/WS/andere Raw-APIs
bleiben ohne Sendepause;8997Byte Status bei ungefähr5Hz bleiben rund45kB/s
zusätzliche Prüflast. Die native CPU0-Bahnproduktion,CPU1-Ausführung,
250-ms-Anzeigefrische,700-µs-Empfangsbudget und1-ms-Gesamtguard bleiben
unverändert. Im bestandenen Lauf kamen492718Byte SD-Ladeantwort in4,890s
und493161Byte vollständige Vorschau-/Compileantwort in20,957s; CAT-Lücke
maximal154,029ms. Der kanonische Dokumentschlüssel mit Präfix `fa59` blieb
unverändert. GUI-Pump-Wake/Queue/Sendemaxima:32448/14225/1283µs,
alle Sende-/Transportfehlerzähler0. Ein180-s-Pass beweist weder beliebige
WLAN-Dauerlast noch die physische Nachlieferfähigkeit bei realer Fahrt.

Ein Endgerät oder externes CAM kann normalen G-Code liefern. Seit0.3.18
zeichnet unterstützte Quellen allgemein im Browser aus demselben C-Compiler.
Der früher erwogene externe PNG-Weg ist nicht implementiert und gehört nicht
zur aktuellen Fahrvorbereitung; dafür besteht kein Bildcache-/Uploadvertrag.

## Implementierter Vorbereitungsweg auf CPU0

1. [programs.c](../src/backend/programs.c) und
   [program_ir.h](../src/backend/program_ir.h) stellen eine besitzende, typisierte
   `NativeProgramIR` bereit. Sie verwenden denselben begrenzten Parser,
   Unterprogramm-/Expansionsschutz und dieselbe G41/G42-Korrektur wie die
   bisherige Kompilierung. Die **gesamte aufgelöste analytische IR** bleibt vor
   RUN vorhanden: Geraden, G17/G18/G19-Kreise und Helices, XYZ-Endpunkte,
   Vorschub, G61/G64-P, Ereignisse sowie echte Instruktions-, Quellzeilen- und
   Aufrufkennungen. Das ist kein zeilenweise nachladender SD-Parser.
2. Der Dokument-Schlüssel wird aus der gleichen kanonischen Identität aus
   Quelle, aufgelösten Anweisungen, Werkzeugtabelle, Profil und initialem
   Werkzeugkontext gebildet. Die IR benötigt dafür weder obligatorische
   Zeichnungssehnen noch einen großen `preview.blocks`-JSON-Baum. Die
   Schlüsselgleichheit zur bisherigen Kompilierung ist durch Vergleichstests
   geprüft; weder `SHA256(struct)` noch ein neuer Parser ersetzt diesen Vertrag.
3. [p4_program.c](../src/firmware/main/p4_program.c) übernimmt die IR in
   einen stabilen, eigenen Heap-Kontext. Er hält IR, Bewegungsindex-Abbildung
   und eingefrorene Koordinatenverschiebung. Segment-Callbacks liefern auf
   **CPU0** POD-Kopien; sie leihen keine Zeiger aus einem gelöschten JSON-Dokument
   oder einem verschiebbaren Taskstack-Objekt. Der Nullpunkt wird genau einmal
   in den Maschinenrahmen übersetzt.
4. [p4_stream.c](../src/firmware/main/p4_stream.c) prüft vor READY die
   **gesamte analytische Geometrie**, Grenzen, G64-Übergänge und das bestehende
   Dichtezertifikat bei ursprünglichem 100-%-Vorschub. Bekannte Fehler am
   Programmende werden dadurch vor RUN abgewiesen. Erst danach wird das erste
   begrenzte Geschwindigkeitsfenster für den angeforderten Override vorbereitet.
5. `ready` bedeutet somit: gebundene IR, vollständige analytische Vorprüfung
   und ein fertig vorbereiteter, zum Stillstand führender Erstvorlauf. Es
   bedeutet **nicht**, dass sämtliche Geschwindigkeitsprofile des ganzen
   Programms fertig vorliegen. CPU0 muss während des Laufs weiter produzieren.

Die Quoten bleiben 512 KiB Quelle und höchstens 8192 aufgelöste Anweisungen;
Bewegungen und ausführbare Ereignisse teilen ebenfalls die 8192er-Grenze.
Passive Werkzeug-/Korrekturmetadaten bleiben quellengebunden. Die geordnete
Ereignistabelle ist zunächst weiterhin vollständig vorhanden, maximal
8192 Einträge; sie wird nicht als Ereignis-Ring ausgegeben.

Der Runtimecache hält Quelle, Schlüssel und kompakte Programmdaten als
unveränderlichen JSON-Text für CODE/Leser. Nach der Serialisierung wird der
zusätzliche Dokument-AST freigegeben. Die analytische IR besitzt ihre Daten
unabhängig davon. `program_compile` liefert am ESP das kompakte Dokument ohne
obligatorische Zeichnung. GEN erzeugt NC ausschließlich im Browser; die lokale
Skizze zeigt nominale Form und1…N-Musterpositionen. Direkt übergebene Quelle,
wirksamer Werkzeug-Ø und Revision werden exakt an den CODE-Compilekontext
gebunden, auch über Epochwechsel. Dirty-Zeilenentwürfe und überholte asynchrone
Ergebnisse bleiben geschützt. Der unabhängige C-Referenzsatz enthält48 Fälle
(16 gültig/32 Fehler); er ersetzt keinen nativen Compiler im Produktpfad.
Der P4 nimmt kein `program_generate` mehr an und referenziert den bisherigen
C-Generator nicht, sodass ungenutzte Sektionen beim Link entfallen können.
Zeichnungssehnen steuern die Maschine nicht und
sind keine Voraussetzung für native RUN-Vorbereitung.

Seit0.3.18 entsteht die allgemeine CODE-Zeichnung lokal in einem
Browser-Worker. Der WASM-Build verwendet denselben `src/backend/programs.c` mit cJSON
und portabler SHA256, keinen zweiten JS-Interpreter. Das gilt für unterstützte
importierte/editierte NC-Quellen ebenso wie GEN-Quellen. Der ESP liefert den
exakten Werkzeug-/Profilkontext mit; der Wrapper verlangt denselben nativen
Dokument-Key. Erst danach werden Zeichnungssegmente, Werkzeugbreiten und echte
Quell-/Instruction-Zuordnungen übernommen. Native Metadaten, vollständiger
analytischer Vorcheck und CPU0/CPU1-Handoff ändern sich dadurch nicht.
Überholte Worker-Ergebnisse werden bei Quell-/Kontext-/Socket-/Epochwechsel
verworfen. Zeichnungsfehler verhindern keine unabhängig gültige native Prüfung.
Der131072-Sampledeckel gilt nur im Browserbuild;78370 Samples der gespeicherten
Kugel bei7948Motions und unverändertem Key sind per tatsächlichem WASM geprüft.
Das ist keine Gesamtprogramm-ETA und kein neuer Bus-/Bewegungsnachweis.

## Rollierende Fenster und Übergabe an CPU1

Der opaque [P4Stream](../src/firmware/main/p4_stream.h) enthält **drei
Fensterslots mit je höchstens 64 Quellbewegungen**. Generierte G64-Blendstücke
sind gesonderte native Stücke innerhalb dieser begrenzten Fenster. Die
bewährten analytischen Kurven, Trims, Krümmungs-/Achsgrenzen, Profile und der
Vektorregler werden mit dieser kleineren Speicherkapazität wiederverwendet.
Der alte vollständige `TrajectoryState` ist nicht der Runtime-Programmpfad.

- Ein CPU0-Produzent baut zukünftige Fenster mit begrenztem Arbeitsbudget
  (`prepare_step`, höchstens 32 Arbeitsschritte pro Aufruf). Ein CPU1-Ausführer
  übernimmt nur vollständig veröffentlichte Fenster. CPU1 macht dabei keine
  SD-, JSON-, Hash-, Heap- oder Lookahead-Arbeit.
- Planungstabellen eines veröffentlichten Fensters werden von CPU0 nicht mehr
  verändert. CPU1 besitzt dessen Ausführungszustand. Die SPSC-Übergabe verwendet
  Release/Acquire-Publikation, Slotzustände sowie eigene Generationen und ACKs.
  Ein alter Slot wird erst nach Freigabe durch CPU1 wiederverwendet.
- Überlappende Quellen und der exakt verglichene Übergang erhalten die
  vereinbarte Kurve, G64-Trims und Eintrittsgeschwindigkeit. Eine Fenstergrenze
  ist weder ein neuer Job noch ein eigener G61-Halt. Quell-, Bewegungs-, Stück-
  und Ereignisgrenzen bleiben global; sie beginnen beim Slotwechsel nicht bei 0.
- Jedes veröffentlichte Fenster enthält ein bekanntes Ende mit geplanter
  Bremsmöglichkeit. Ein fertiger Nachfolger darf den Vorlauf verlängern;
  unbekannte Geometrie darf die bestehende Bremsmöglichkeit nicht ersetzen.
  Das ursprüngliche 31-Stücke-Dichtezertifikat wird auch über die überlappenden
  Fenster und tatsächlich veröffentlichten Übergänge geprüft.
- Der Producer läuft parallel zu Bewegung und Pause weiter. Ein fehlender
  Nachfolger wird nicht als EOF oder Erfolg behandelt. Der bekannte Vorlauf
  begrenzt die Bewegung; Unterlauf ist ein sichtbarer Fehler mit bestehender
  STOP-/DO0-Politik. Später eintreffende Daten starten diesen Lauf nicht neu.

Die feste Größe 3×64 ist eine implementierte Softwaregrenze, kein Nachweis,
dass ein beliebiger G-Code-Vorschub auf dem Gerät dauerhaft nachlieferbar ist.
Producer-Vorlauf, WLAN-/SD-Last und reale 1-ms-Zyklen müssen zusammen geprüft
werden. Ein CPU0-Mittelwert allein belegt keine Echtzeitfähigkeit.
Ab0.3.9 liegen auch die Hosted-SDIO-/RPC-Tasks und lwIP aufCPU0; CPU1 behält
EtherCAT-Ausführung und Ethernet-RX. Dies ändert keine Fenster-, Brems- oder
Fristenverträge. Cache-Synchronisierung, Heap und DMA sind weiterhin gemeinsame
SDK-Ressourcen; die Kernbindung allein garantiert keine Empfangsobergrenze.

## Äußere Runtime-Bindung und Speicherbesitz

[p4_main.c](../src/firmware/main/p4_main.c) und
[p4_control.c](../src/firmware/main/p4_control.c) binden jeden Auftrag an
Jobkennung, Quelle/Werkzeugkontext, Controller-Epoch, Owner/Lease, Konfiguration,
bestätigte Grenzrevision sowie eingefrorene Ursprung-/Startzähler.
Vollständige REF, frisches OP-Prozessbild, tatsächliches XYZ-HOLD und DO0 werden
vor einer neuen Programmausführung weiterhin verlangt.

Ein aus der Mailbox entnommener PROGRAM-/ACK-Auftrag hält einen eigenen Claim,
bevor das Pending-Flag verschwindet. Die Runtime prüft dessen Generation,
Owner, Lease, Epoch und ID vor und nach dem nativen Aufruf. Dadurch kann CPU0
keinen Plan freigeben, während CPU1 einen bereits entnommenen Auftrag noch
anhängt. Ein Queue-Reset allein ist keine Freigabe eines solchen Zeigers.

STOP, Owner-/Epochverlust und Abbruch invalidieren die Veröffentlichung und
alle späteren alten Aufträge. Speicherfreigabe verlangt zusätzlich **beides**:
CPU1 hat den Ausführer wirklich abgehängt, und CPU0 hat die Cancellation bzw.
seine Producer-Arbeit bestätigt. `producer_done` allein genügt nicht: Der
letzte Vorlauf kann bereits fertig produziert sein, während CPU1 noch fährt.
Der stabile Quellkontext lebt bis zum Ende dieser Pins.

Auch der virtuelle Shadowlauf besitzt einen solchen CPU0-Producer. CPU1
publiziert nur revisionsgebundenes Detach/Cancel; derselbe CPU0-Actor entsorgt
nach Producer-ACK und Detach. Ein verspäteter alter Task darf weder einen
neuen Versuch freigeben noch dessen Daten entsorgen.

## Bewahrte Fahr-, Ereignis- und Override-Semantik

- **Grenzen und Bezug:** harte Maschinenbox, bestätigte POS-Box/Z-Sperre,
  Zähler-/HOLD-Driftprüfung, REF-Kanten, Drive-/WKC-/Fristenschutz bleiben
  bestehen. Fangpunkte `Min=Max` werden nicht aufgeweitet. Die unabhängige
  Startbindung bleibt bei zwei Counts und wird auch unmittelbar vor dem
  ersten Geometriestart nach einer Boundary0-Wartephase erneut geprüft.
  Die geometrische Starttoleranz des Kurvenkerns ersetzt diese äußere Prüfung
  nicht. Es gibt keine automatische Anfahrt oder Verschiebung von Slotwerten.
- **G41/G42 und Unterprogramme:** Der Compiler löst weiterhin den vollständigen
  relevanten XY-Korrekturabschnitt mit Anfahrt, Nachbarn und G40-Abfahrt auf.
  Rekursion, Tiefe, Expansion und Modalzustand bleiben Compileraufgaben.
  Weder Browser noch Lauf-Snapshot liefern einen ersatzweisen Compilerzustand.
- **M3/M5/M8/M9/G4/M0:** Die vollständige Tabelle ordnet Ereignisse globalen
  Bewegungsgrenzen zu; vor der Vorbereitung werden die zugehörigen Barrieren
  markiert. Kein G64 über diese Grenze. Boundary0 liegt vor der ersten Fahrt.
  M0 benötigt ausdrücklich Job/Index/Nonce; gewöhnliche RUN-Erneuerungen sind
  kein ACK. PDO-AUX-Echo, pausierbare Verweilzeit und EOF erst bei DO0/XYZ-HOLD
  bleiben erhalten. HOLD/Pause bewahren die bestätigte Planmaske; ausstehendes
  OFF darf dabei nicht erneut ON werden.
- **Pause und Override:** 1–100 %, ursprüngliches F unverändert, G0 unskaliert.
  Ein Laufzeit-Override verlangt einen bestätigten Bewegungshalt und wird an
  Job/Epoch/Grenzrevision sowie angeforderte/angewendete Revision gebunden.
  CPU0 plant zukünftige Fenster neu; CPU1 übernimmt die neue Generation bei
  Ausgabe null und bleibt pausiert. Kein automatisches Resume und kein
  Override durch eine erreichte M0-/G4-/Ereignisbarriere. Eine bloße zukünftige
  Barriere sperrt einen davor bestätigten Bewegungshalt nicht.
- **Fehler:** Echte Producer-/Nativefehler bleiben Jobfehler. Eine reine
  Operator-Cancellation erfindet keinen neuen Drivefehler. Eine abgelehnte
  Override-Anforderung ist separat `program_override_error`, kein fingierter
  Jobabbruch; sie löst die Pause nicht.
- **Weiterhin zurückgestellt:** M6/Antasten bis zum Messtaster, kein geregeltes
  S-Drehzahlinterface, kein automatisches HOME, RECOVER oder Replay.

## Zeiten, Status und CPU0-Kooperation

Der Status trennt IR-Kompilierung, analytische Gesamtprüfung/Übernahme und den
ersten vorbereiteten Vorlauf. `total_known=false` kennzeichnet eine noch nicht
bekannte vollständige Laufzeit; `buffered_seconds` bezeichnet nur den aktuellen
Vorlauf. Diese Fensterzeit wird **nicht als Vollprogramm-ETA** ausgegeben.
Erst wenn der verbleibende Programmrest tatsächlich vollständig im finalen
Fenster bekannt ist, kann der Stream eine gebundene Gesamtprognose liefern.
Manuelle M0-Wartezeit bleibt unbekannte Bedienzeit.

0.3.1 ersetzt die feste Pause nach jeweils 64 Kooperationaufrufen durch ein
CPU0-Zeitbudget: Jeder Task prüft die Uhr nach jeweils 64 geeigneten Aufrufen
und gibt nach mindestens etwa 1 ms vergangener Arbeit einen Scheduler-Tick ab.
Der neue Zeitbezug wird **nach** dieser Pause gelesen. CPU1, ISR und Tasks ab
Priorität 4 sind ausgenommen; der priorisierte HTTP-Kontrollpfad wird dadurch
nicht künstlich verzögert. Die Kooperation zerlegt keine monolithische Arbeit
ohne Callback und ersetzt weder Watchdog noch 1-ms-Guard. Die oben genannten
0.3.2-Zeiten sind historische Versionsmessungen; daraus wird keine bestätigte
Startzeit des0.3.11-Standes abgeleitet.

## Historischer Vorschlag: externe PNG-Darstellung — nicht umgesetzt

Die frühere Entscheidung erwog eine vom Endgerät/CAM/Browser erzeugte
8-Bit-Graustufen-PNG mit diskreten Bahnklassen, optional zusammen mit G-Code.
Seit0.3.18 besteht stattdessen die allgemeine lokale C-/WASM-Zeichnung;
ein Browser-Vollplaner für die Echtzeitbewegung ist damit nicht eingeführt.
Der nicht implementierte PNG-Ansatz sah vor, dass der ESP nur begrenzte Bytes
speichert, prüft und ausliefert und das Bild weder erzeugt noch vor RUN lädt.

Die damaligen offenen Vertragspunkte bleiben hier als historische Analyse:

- Manifest mit Quellhash, IR-/Werkzeugkontextschlüssel, Bildhash,
  Format-/Klassenlegenden-Version, Ebene, eindeutiger Achsenorientierung,
  Programmbounds, Pixelmaßen und Koordinatenrahmen; Größen-/Dimensionslimits.
  Ein Quellhash allein beweist bei G41/G42 keine Werkzeugkontextgleichheit.
- Der Browser färbt Klassen und legt nur den tatsächlich passend gebundenen
  Istpunkt darüber; Ursprung genau einmal abziehen. Eine Transportlücke darf
  die letzte Darstellung ausdrücklich als veraltet behalten. Epoch-/Run-/Key-
  Mismatch, fehlender Bezug oder gebundene Nullwerte dürfen daraus keinen
  aktuellen Istpunkt machen. Ein Bild besitzt keine Bedienautorität.
- Fehlendes, veraltetes oder defektes PNG ersetzt keine analytische Prüfung.
  Klassenüberlagerung, Rundung und Clipping müssen deklariert werden; ein Pixel
  bewahrt nicht beliebige Quellhistorien oder überlagerte Bahnklassen verlustfrei.
- Falls das Bild die korrigierte NC-Bahn vor G64-Verrundung zeigt, dies so
  kennzeichnen. Keine mechanische Genauigkeit oder exakte native Blendkontur
  aus Pixeln ableiten. Quelle, Fehlerzeile und globaler Laufstatus bleiben
  unabhängig verfügbar.

## Historischer Ausgangspunkt der Analyse

Die ursprüngliche Quelltextanalyse vom 16.11.2026 beschrieb den
0.2.16/0.2.17-Vollplaner als Ausgangspunkt, nicht die heutige Architektur:
`native_program_request()` erzeugte verpflichtend Zeichnung und
`preview.blocks`; `p4_program` las dieselben Daten zurück in vollständige
Segment-/Ereignistabellen. Danach wurden sämtliche Geschwindigkeitsprofile und
gegebenenfalls der Override vor READY vorbereitet. Die großen
`segments/meta/pieces/node`-Arrays waren kein Ringplaner; budgetierte
Vorbereitungsschritte allein machten daraus kein Streaming.

Die Benutzerentscheidung war, direkt analytische IR und parallele rollierende
Planung umzusetzen und keine weitere Vollplaner-RAM-Zwischenlösung vorzuziehen.
Diese beiden Softwarestufen sind inzwischen implementiert. Die frühere
Reihenfolge „messen → IR → Fenster → Geräteabnahme“ beschreibt den damaligen
Plan. Sie ist keine aktuelle Behauptung, die Geräteabnahme oder externe
PNG-Stufe sei abgeschlossen.

## Nachweise und verbleibende Gerätequalifikation

Die Softwaretests prüfen Compiler-/Schlüsselparität, Ebenen/Helices,
G41/G42/G52, Aufruf- und Ereignisreihenfolge, Fenstersäume und Dichte,
quantisierte/verzögerte Modelle, Pause/Override/M0, Grenzen/Fangpunkte,
Unterlauf, Cancellation und SPSC-/Lebensdauer-Rennen. Der virtuelle Shadowlauf
enthält mehr als 64 Bewegungen und verlangt mehrere wirkliche Fensterübergaben;
physische Ausgänge dieses Tests bleiben null. Relevante Prüfungen liegen unter
[tests/esp32-p4](../tests/esp32-p4/).

Gerätezeiten, Speicherreserven, echte1-ms-Fristen und Nachlieferfähigkeit
werden in getrennten Nullausgangs-/Shadow-/GUI-Lastläufen gemessen; aktuelle
Belege stehen oben. Die dauerhafte Produktion für beliebige echte Programme
und die physische Maschinenabnahme bleiben separat nachzuweisen.
Frühere Nulltests, Mittelwerte oder Tests anderer Firmwareversionen ersetzen
diesen Nachweis nicht.
