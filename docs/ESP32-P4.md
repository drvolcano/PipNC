# PipNC auf dem ESP32-P4

[Dokumentationsübersicht](README.md) · [Hardware](#feste-hardware) · [Erstinstallation](#bauen-und-erstinstallation) · [SD-Karte](#getrennte-konfiguration-und-nutzdaten-auf-sd) · [WLAN und Updates](#wlan-und-updates)

## Implementierung und Bereitstellung unterscheiden

**0.4.3 ist per WLAN-OTA auf dem Rev3 installiert.** Die iPad-Navigation hat
farbige Symbole. Im Dunkelmodus sind Arbeitsflächen graphitgrau, Eingabefelder
mittelgrau und aktive Schalter blau. Ein echter Farbwechsel in einem isolierten
macOS-WebKit-Fenster und die Darstellung am Controller im Beobachtermodus sind
geprüft. Nach dem Update dauerte es über zwei Minuten, bis der Controller wieder
per WLAN antwortete. Der Boot-Selbsttest war erfolgreich, der EtherCAT-Link bei
der Prüfung inaktiv. Der Prüfbeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261207-graphit/release-0.4.3.json`.

<details>
<summary>Frühere Firmwarestände und Prüfungen</summary>

**0.4.2 war zuvor per WLAN-OTA auf dem Rev3 installiert.** Die iPad-Ansicht ist beim
ersten Aufruf der Standard. **Parameter → Oberfläche** bietet iPad, Klassisch
dunkel und Klassisch hell. Der Browser merkt sich die Auswahl. Das iPad-Farbschema
steht auf Hell, Dunkel oder Auto und folgt in Auto der Systemeinstellung. Der
Browsertest am Gerät bestätigte die Wechsel im Beobachtermodus und ein laufendes
Umschalten der Systemfarben. Bei der Geräteprüfung war der EtherCAT-Link inaktiv.
Der Prüfbeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261207-oberflaeche/release-0.4.2.json`.

**0.4.1 war zuvor per WLAN-OTA auf dem Rev3 installiert.** Die VolcanoNC-Ansicht unter
`/ipad` bietet das Lupus-Logo, eine einklappbare Seitennavigation für alle elf
Bereiche sowie die Wahl zwischen Werkstück- und Maschinenkoordinaten. Die
klassische Ansicht unter `/` verwendet zusammen mit der neuen Ansicht dieselben
Bedienfreigaben, Maschinenbefehle und Diagnosequellen. Hosttests und der
Browsertest mit simulierter Bewegung waren erfolgreich. Am Controller sind der
Boot-Selbsttest, die ausgelieferten GUI-Dateien und der binäre HMI-Datenstrom als
Beobachter bestätigt. Bei der Geräteprüfung war der EtherCAT-Link inaktiv und
die Startquittierung offen. Der Prüfbeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261207-volcanonc-ipad/release-0.4.1.json`.

**0.4.0 war zuvor per WLAN-OTA auf dem Rev3 installiert.** In TOUCH drehen die
gemeldeten X- und Y-Bewegungen eines G-Code-Laufs die Kugel. Z verschiebt die
Marken der Schiene. Auch im Beobachtermodus folgt die Darstellung den
Istpositionen beim Ausrampen und hält bei Pause oder Verbindungsverlust an.
Der Browsertest mit simuliertem Programm prüfte alle drei Achsen und den
Wiedereinstieg nach einer Unterbrechung. Am Gerät sind der Boot-Selbsttest,
EtherCAT OP mit WKC 12 und die ausgelieferte GUI bestätigt. Die Startquittierung
war bei der Prüfung offen. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261206-touch-programm/release-0.4.0.json`.

**0.3.75 war zuvor per WLAN-OTA auf dem Rev3 installiert.** Der Browser bindet den
Quittierklick an das angezeigte Ereignis und aktiviert die Taste im ersten
Status mit bestätigter Bedienfreigabe. Bis zur Antwort zeigt die Taste
„Quittieren …“. Die Firmware liest bei Status und Quittierung die Zeit unter
derselben Sperre wie die aktuellen Prozessdaten. Nach dem Neustart waren
EtherCAT OP mit WKC 12 und die neue GUI bestätigt. Die Startmeldung war vor
dem Bedienertest offen und danach quittiert. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261205-start-quittieren/release-0.3.75.json`.

**0.3.74 war zuvor per WLAN-OTA auf dem Rev3 installiert.** Die Statuszeile zeigt den
aktuellen Maschinenzustand und den laufenden G-Code. Bedienfehler erscheinen
bei der betreffenden Seite und laufen ab. Erfolgreiche Speicherungen
erzeugen keine Meldung in der Statuszeile. Das globale Geschwindigkeitsfeld
entfällt. MAN prüft die eingegebene Geschwindigkeit für die gewählte Achse.
Unter POS aktualisiert das Überschreiben des aktiven Slots im Stillstand die
darauf verweisenden Werkstücknullpunkte. Die Haltebestätigung dauert eine
Sekunde. Als Fahrgrenze verwendete Slots bleiben gegen Überschreiben gesperrt.
Nach dem Neustart sind EtherCAT OP mit WKC 12 und die ausgelieferte GUI
bestätigt. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261205-status-pos/release-0.3.74.json`.

**0.3.73 war zuvor per WLAN-OTA auf dem Rev3 installiert.** Ein vor der Übergabe an
den CORE abgelehnter Programmstart erhält eine eigene Rückmeldung. Nur der
auslösende Browser zeigt den OK-Dialog. Bei einer Fahrgrenze enthält er
die G-Code-Zeile und bei einem außerhalb liegenden Endpunkt die Achse, das
Maschinenziel und die Grenze. OK schließt den Dialog. Eine Ablehnung oder
ein verworfener vorbereiteter Auftrag gibt die Browser-Bedienfreigabe nicht
frei. Die Statuszeile zeigt währenddessen den Maschinenzustand. Beim ersten
OTA-Versuch brach die Übertragung ab. Nach einem manuellen Neustart gelang
die Wiederholung mit 128 KiB/s. EtherCAT OP mit WKC 12 und ausgeschaltete
Achsfreigaben sind nach dem Neustart bestätigt. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261205-gen-startmeldung/release-0.3.73.json`.

**0.3.72 war zuvor per WLAN-OTA auf dem Rev3 am Mac installiert.** Die WLAN-Task
startet eine unerwartet gestoppte Station mit Wartezeit zwischen den
Versuchen erneut. Sie fragt die WLAN-Verbindung am C6 alle 20 Sekunden ab
und veranlasst bei bestätigtem Verbindungsverlust einen Neuaufbau.
`/api/status` enthält dazu `network.link_checks`,
`network.last_link_check_result` und `network.station_restart_attempts`.
Der neue Start wurde am Mac ohne EtherCAT-Link bestätigt. Die Ursache des
Ausfalls an der Maschine ist offen. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261205-wlan-wiederanlauf/release-0.3.72.json`.

**0.3.71 war zuvor per WLAN-OTA auf dem Rev3 installiert.** Der Vorlauf liefert
XYZ-Sollpunkte im 1-ms-Raster. Der CORE startet mit 100 ms im Puffer oder
mit einem vollständig vorbereiteten kürzeren Auftrag. Die Abspielrate ist
im laufenden und pausierten Auftrag zwischen 1 und 100 % einstellbar. Der
Faktor wirkt auf den gesamten Auftrag einschließlich G0. Die nominale
Planung verwendet 75 % des Beschleunigungsbudgets für Reserve beim Ändern
der Abspielrate. Im Modell erreichte der aufgezeichnete 218-Bewegungen-
Auftrag auch nach einer 80-ms-Nachfüllpause und mit Override, Pause und
Fortsetzen den Endpunkt. Am Gerät sind EtherCAT OP mit WKC 12 und die
GUI nach dem Neustart bestätigt. WLAN erhielt die IP nach rund 80 Sekunden.
Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261205-sollwertpuffer/release-0.3.71.json`.

**0.3.70 war lokal für Rev3 gebaut.** Der Vorlauf erzeugt die XYZ- und
Tangentenstützpunkte für G64-Übergänge in jedem Bahnfenster. Der CORE
interpoliert sie nach Wegstrecke. Die zeitliche Abtastung der Bahn liegt
weiter im CORE. Im Offline-Lauf des betroffenen Auftrags erreichte die
Version denselben Endpunkt. Die größte Abweichung der Sollposition
gegenüber 0.3.69 betrug 0,019 µm pro Achse.

**0.3.69 war zuvor per WLAN-OTA auf dem Rev3 installiert.** Im Regeltakt
berechnet der CORE G64-Übergänge mit weniger Aufwand. Der Offline-Lauf
mit dem betroffenen Programm lieferte über 328.481 Zyklen dieselben
quantisierten Antriebswerte. Bei einem Zeitfehler 3004 erfasst
`realtime_timing.last_control_overrun` in `/api/status` die einzelnen
Abschnitte vor dem Abbruch samt Programmzeile und Kurventyp. Am Gerät
wurden der Neustart, EtherCAT OP mit WKC 12 und die GUI im Stillstand
bestätigt. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261205-g64-reglerzeit/release-0.3.69.json`.

**0.3.68 war zuvor per WLAN-OTA auf dem Rev3 installiert.** CARD erlaubt
Speichern und Löschen aus der regulären GUI im Stillstand auch bei
aktivem „Sperren“. Der Beobachtermodus bleibt lesend. Nach dem Neustart
waren EtherCAT OP mit WKC 12 und die Schreibfreigabe ohne reservierte
Steuerung bestätigt. Speichern und Löschen wurden mit Testdateien im
Browser geprüft. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261205-card-ohne-bedienen/release-0.3.68.json`.

**0.3.67 war zuvor per WLAN-OTA auf dem Rev3 installiert.** CARD zeigt
Dateien mit feinen Trennlinien und hebt die Auswahl in Amber hervor.
„Löschen“ öffnet eine separate Bestätigung für die gewählte SD-Datei.
Neustart, EtherCAT OP mit WKC 12 und die ausgelieferte GUI wurden
bestätigt. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261205-card-loeschen/release-0.3.67.json`.

**0.3.66 war zuvor per WLAN-OTA auf dem Rev3 installiert.** GEN nutzt beim
Fräsen `G64 P0.002` und schaltet vor dem Rückzug auf `G61`. CARD
zeigt die SD-Dateien mit Laden und Speichern. Nach erfolgreichem Laden
öffnet sich die Datei in CODE. Import und Export bleiben die
Dateifunktionen in CODE. Der Neustart, EtherCAT OP mit WKC 12 und
die ausgelieferte GUI wurden bestätigt.
Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261205-gen-g64-card/release-0.3.66.json`.

**0.3.65 war zuvor per WLAN-OTA auf dem Rev3 installiert.** Kugel und
Z-Schiene haben eigene Kontakte und lassen sich gleichzeitig bedienen.
Loslassen, Auslauf und Eingabefrist wirken auf die jeweilige Fläche.
Die andere Fläche bleibt sichtbar und bedienbar. „XY gleichzeitig“
betrifft weiterhin nur die Achsauswahl der Kugel. Nach dem Neustart
waren EtherCAT OP mit WKC 12 und die ausgelieferte GUI bestätigt.
Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261205-parallel-touch/release-0.3.65.json`.

**0.3.64 war zuvor per WLAN-OTA auf dem Rev3 installiert.** Die Checkboxen
verwenden eine gemeinsame kantige Darstellung. Grün steht für aus,
Amber für an und gedämpftes Grün für gesperrt. Die Beschriftung bleibt
Teil der Tippfläche. Nach dem Neustart waren EtherCAT OP mit WKC 12
und die ausgelieferten GUI-Dateien bestätigt.
Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261205-checkboxen/release-0.3.64.json`.

**0.3.63 war zuvor per WLAN-OTA auf dem Rev3 installiert.** Im MAN-Dauertippbetrieb
haben X, Y und Z eigene Tastenkontakte. Beim Loslassen bremst die
zugehörige Achse. Unter TOUCH schaltet „XY gleichzeitig“ auf zwei
Geschwindigkeitskomponenten pro Kugelgeste einschließlich Auslauf um.
Die Option startet ausgeschaltet und speichert die Auswahl im Browser.
An einer Fahrgrenze endet der Vorschub in der gesperrten Richtung je Achse.
Nach dem Neustart waren EtherCAT OP mit WKC 12 und fortlaufende
Prozessdaten bestätigt. Der CORE wartete mit ausgeschalteten
Antriebsfreigaben auf „Start quittieren“. Fünf binäre Statusframes
und die ausgelieferten GUI-Dateien wurden im Beobachtermodus geprüft.
Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261205-parallel-tippen/release-0.3.63.json`.

**0.3.62 ist lokal für Rev3 vorbereitet.** MAN und TOUCH verwenden
dieselbe Richtungsmaske für die bestätigten Maschinen- und POS-Grenzen.
Am Anschlag endet ein gehaltenes MAN-Tippen. Die Kugel verwirft dort
weitere Bewegung in dieselbe Richtung, auch im Auslauf. Ein Umkehren
an der Kugel braucht keinen neuen Kontakt.

**0.3.61 ist lokal für Rev3 vorbereitet.** Die Kugel berechnet die
Bewegung samt Auslauf im GUI. TOUCH überträgt die Sollgeschwindigkeit
und nutzt die konfigurierten Rampenobergrenzen der jeweils gewählten Achse.
Der Faktor × bleibt in der Kugel. Die vier P/V/D/F-Drehregler entfallen.
Die Statuskorrektur aus 0.3.60 ist enthalten.

**0.3.60 ist lokal für Rev3 vorbereitet.** Die Statuszeile behandelt
die Ablehnung eines Tippbefehls (20040) als vorübergehenden Hinweis.
Der nächste bestätigte Tippbefehl blendet den Hinweis aus.

**0.3.59 war zuvor per WLAN-OTA auf dem Rev3 installiert.** Nach bestätigtem
Neustart erreichte EtherCAT OP mit WKC 12 und weiterlaufenden gültigen
Zyklen. Die Antriebsfreigaben waren aus, der CORE wartete auf
„Start quittieren“. Fünf binäre HMI-Statusframes und die ausgelieferten
GUI-Dateien wurden im Beobachtermodus geprüft. Der Legacy-Build liegt lokal.
Der [Telegrammaufbau](ESP32-P4-CORE.md#befehlsformat) beschreibt das Format.
Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261205-hmi/release-0.3.59.json`.

**0.3.58 ist lokal für Rev3 vorbereitet.** Die Handrad-GUI sendet
Gesamtweg und Geschwindigkeit je Eingabeprobe. Der WebSocket verwendet
einen gemeinsamen Puffer für Ein- und Ausgabe.

**0.3.57 ist lokal für Rev3 vorbereitet.** Eine Lücke bei den Statusdaten
beendet nach der bisherigen Frischefrist den Touchkontakt. Die Webapp
verbindet sich erst nach einer Sekunde ohne Statusdaten neu. Bei einem
temporär vollen TCP-Sendepuffer kann der ESP32 einen noch ungesendeten
Status durch einen frischen ersetzen. `/api/status` zählt diese Fälle unter
`ui_transport.states_skipped`. Die Kugelgrafik zeichnet höchstens einmal
pro Bildschirmbild. Abgelaufene, ungesendete Fingerwege werden verworfen.

**0.3.56 war zuvor per WLAN-OTA auf dem Rev3 installiert.** TOUCH startet mit
P=5, V=0,60, D=0,50 und F=0 ms bei ×10 und ×100. Die vier Regler bleiben
verfügbar. Boot-Selbsttest, GUI und EtherCAT OP mit WKC 12 wurden verifiziert.
Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.56.json`.
Die Auswahl beruht auf der X-Testreihe unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/touch-tuning-x-0.3.55.json`.

**0.3.55 war zuvor auf dem Rev3 installiert.** TOUCH zeigt P, V, D und
F im 2×2-Raster rechts neben Z. Die Regler
sind etwa anderthalbmal so groß, haben mehr Abstand und lassen sich auch
knapp außerhalb des sichtbaren Rings greifen. F stellt die Filterzeit
von 0 bis 50 ms ein. Der Filter wirkt im Handradbetrieb auf die
Geschwindigkeitsanteile V und D. Bei 0 ms bleibt der Filter aus.
Boot-Selbsttest, GUI und EtherCAT OP mit WKC 12 wurden verifiziert. Der
iPad-Fahrtest steht aus. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.55.json`.

**0.3.54 war zuvor auf dem Rev3 installiert.** TOUCH zeigte drei
Drehregler rechts neben Z. P reicht von 0 bis 30 pro Sekunde, V und D
von 0 bis 2. Ein Vollkreis entspricht jeweils
dem Maximum. Auf dem Touchscreen werden die Regler mit zwei Fingern gedreht.
D multipliziert die Differenz zwischen Handrad- und geplanter Geschwindigkeit.
Die Werte gelten für den nächsten Griff. Die Ausgangswerte bleiben P=0,
V=1 und D=0. Nach dem Neustart waren der Boot-Selbsttest und EtherCAT in OP
mit WKC 12 bestätigt. CORE stand in STOP ohne Maschinenbezug. Der iPad-Fahrtest
steht aus. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.54.json`.

**0.3.53 wurde lokal für Rev3 vorbereitet.** Erkennt die Webapp eine andere
GUI-Revision, lädt sie im Stillstand einmal automatisch dieselbe Ansicht neu.
Bei aktiver Bedienfreigabe, Änderungen in PAR, TOOLS oder GEN sowie geladenem
oder bearbeitetem G-Code steht „Neu laden“ zur Verfügung. Normale Anzeigetexte
lassen sich durch langes Tippen nicht mehr markieren. Eingabefelder und der
G-Code-Editor bleiben auswählbar.

**0.3.52 war zuvor als TOUCH-Teststand auf dem Rev3 installiert.**
P (0–10 pro Sekunde)
und V (0–1) stehen direkt auf der TOUCH-Seite. Ein Griff übernimmt die
aktuellen Werte. P=0/V=1 ist die direkte Geschwindigkeitsvorgabe, V=0 lässt
den Positionsanteil wirken. Beim Greifen gibt der kumulierte Fingerweg
die Sollposition vor. Beim Loslassen läuft dieselbe Referenz linear bis zu
1,5 Sekunden aus. Wiederaufsetzen hält die Referenz fest. STOP,
gesperrte Bedienung und ausbleibende Kontakt-Heartbeats brechen den Auslauf ab.
Nach dem Neustart war EtherCAT in OP mit WKC 12. Der iPad-Fahrtest steht
aus. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.52.json`.

**0.3.51 war zuvor auf dem Rev3-ESP32 an der Maschine installiert.**
Die gültige Sollgeschwindigkeit gilt bis zur kürzeren Frist aus
Eingabeticket und dem 100-ms-Budget abzüglich Ereignisalter. CPU1 prüft
diese Frist im Buszyklus. Loslassen und explizite Stopps lösen nach
Annahme die Bremsung direkt aus. Nach dem Neustart war EtherCAT
in OP mit WKC 12. Die Feldprüfung am iPad steht aus. Der Gerätebeleg
liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.51.json`.

**0.3.50 war zuvor auf dem Rev3-ESP32 an der Maschine installiert.**
Frische TOUCH-Werte werden direkt gesendet, sobald der 25-ms-Sendeabstand
es zulässt. Wiederholungen alter Werte belegen diesen Sendeplatz nicht mehr.
Reine Querbewegungen steuern die gewählte Achse nicht. Touchfaktor, Rampen
und Bremsfrist bleiben gleich. Bei „Veraltet“ lädt der mittige Button
„Neu laden“ die aktuelle Seite erneut. Nach dem Neustart war EtherCAT in
OP mit WKC 12. Die ausgelieferte GUI und der Versionsabgleich wurden
geprüft. Die Feldprüfung am iPad steht aus. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.50.json`.

**0.3.49 wurde als Paket vorbereitet.** Der Reload-Button wurde zusammen
mit der TOUCH-Änderung in 0.3.50 auf der Maschine installiert.

**0.3.48 war zuvor auf dem Rev3-ESP32 an der Maschine installiert.**
Läuft die Eingabefrist ab, bremst die Achse mit der bisherigen Frist.
Bleibt der Finger auf der Fläche, kann eine
frische Bewegung nach bestätigtem HOLD weiterfahren. Verspätete Touchdaten
werden verworfen und erscheinen nicht als Maschinenstörung. Nach dem Neustart
war EtherCAT in OP mit WKC 12. Die Feldprüfung am iPad steht aus. Der
Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.48.json`.

**0.3.47 war zuvor auf dem Rev3-ESP32 an der Maschine installiert.**
Bei gleichzeitig offenen CORE-Meldungen haben Hardwarestörungen und offene
EtherCAT-Ausfälle Vorrang. Es folgen der offene Abschaltzweig, „Start
quittieren“ und „Maschine ausgeschaltet“. Der gemeinsame Quittieren-Button
übernimmt die Ereignis-ID der angezeigten, quittierbaren Meldung.
Nach dem Neustart stand bei ausgeschalteter Maschine „Start quittieren“ in
der Statuszeile. EtherCAT war in OP mit WKC 12. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.47.json`.

**0.3.46 war zuvor auf dem Rev3-ESP32 an der Maschine installiert.**
Online/Offline und das Meldungsfeld haben dieselbe Schrifthöhe und Ausrichtung.
Offline, Veraltet und Störung verwenden dieselben Rottöne. Bei der CORE-Meldung
„Maschine ausgeschaltet“ erscheint im Bedienfeld „Ausgeschaltet“ in Amber.
Die Farben und Ausrichtung wurden im Browser geprüft. Nach dem Neustart war
EtherCAT in OP mit WKC 12. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.46.json`.

**0.3.45 war zuvor auf dem Rev3-ESP32 an der Maschine installiert.**
Die Statuszeile übernimmt den aktuellen CORE-Schritt mit Achse. Wiederholtes
Referenzieren zeigt Z, Y und X in der jeweiligen Phase. Tippen, Bremsen,
Fahrgrenze, G-Code-Pause und Störung sind eigene Schritte. Der G-Code-Fortschritt
wird separat aus der ausgeführten Planzeit berechnet. Abgewiesene Tipps an
einer Softwaregrenze erscheinen vier Sekunden lang.
Der ESP32 nahm das Update aus dem bestätigten HOLD mit laufendem Bus an.
Nach dem Neustart erreichte EtherCAT automatisch OP mit WKC 12. Die
Bewegungsanzeige wurde mit simulierten Zuständen geprüft. Der Gerätebeleg
liegt unter `Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.45.json`.

**0.3.44 war zuvor auf dem Rev3-ESP32 an der Maschine installiert.**
Eine veraltete GUI zeigt das rote Badge „Veraltet“ und einen anklickbaren
Neuladehinweis in der Statuszeile. Während OTA steht dort „Firmware wird
aktualisiert …“ in Amber. Der ESP32 nahm das Update aus dem laufenden
EtherCAT-Betrieb bei stillstehenden, ausgeschalteten Achsen direkt an.
Ein erster Upload brach während der Übertragung ab. Mit 384 KiB/s war die
Übertragung erfolgreich. Nach dem Neustart erreichte der Bus automatisch OP
mit WKC 12 und ausgeschalteten Antriebsfreigaben. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.44.json`.

**0.3.43 war zuvor auf dem Rev3-ESP32 an der Maschine installiert.**
Die GUI zeigt die Referenzphase und
aktive Abläufe in Amber. Der Schieber heißt „Bedienen“ und bleibt bei
Verbindungsverlust als „Verbindung fehlt“ ausgegraut. Bei gesperrter
Bedienung bleibt Pause sichtbar, solange ein G-Code-Lauf pausiert werden kann.
Die OTA-Freigabe akzeptiert bestätigten Stillstand auch mit laufendem
EtherCAT. Für den Wechsel von 0.3.42 wurde der Bus einmal vorab gestoppt.
Nach dem Neustart erreichte EtherCAT automatisch OP mit WKC 12 und
ausgeschalteten Antriebsfreigaben. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.43.json`.

**0.3.42 wurde zuvor per WLAN-OTA auf dem Rev3-ESP32 am Mac installiert.**
„Störung“ hat dieselbe Größe und Position wie „Quittieren“ und ist mittig
rot auf dezent rotem Grund gesetzt. Die GUI erkennt eine abweichende
Paketkennung und bietet in der Statuszeile das Neuladen an. Ein über das
Update hinweg offener Tab mit 0.3.41 zeigte „Offline“ mit dem Tooltip
„Seite neu laden.“ Nach dem Neuladen zeigte er 0.3.42 und „Online“.
Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.42.json`.

**0.3.41 war zuvor auf demselben Gerät installiert.**
Start/Pause, „Quittieren“ und „Störung“ teilen sich einen Container. Dieser
Bereich liegt mit Lock in derselben Fläche wie der Bedienen-Schieber.
STOP bleibt rechts. Im Browser waren Container und Schieber im gesperrten
Zustand jeweils 232 Pixel breit.
Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.41.json`.

**0.3.40 war zuvor auf demselben Gerät installiert.** „Quittieren“ bestätigt
eine aktuelle CORE-Ereignis-ID. Der native Antriebsreset ist in CAT
erreichbar. Beim NC-STOP der bedienenden Sitzung bleiben die Sitzung und
ihr Sperrzustand erhalten. Hosttests prüften die Sitzungslogik und den
harten STOP mit ausgeschalteten Freigaben. Am Mac war EtherCAT abgesteckt.
Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.40.json`.

**0.3.39 ist per WLAN-OTA auf dem Rev3-ESP32 am Mac installiert.**
Ein aktueller Maschinenstatus ergibt „Online“ und die Maschinenmeldung.
Bei fehlenden aktuellen Daten zeigt das Feld „Offline“ und „Verbinde …“.
Die zusätzliche Wartezeit der Anzeige entfällt. Nach dem Neuladen zeigte
der Browser „Online“ zusammen mit der Kabelstörung.
Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.39.json`.

**0.3.38 ist per WLAN-OTA auf dem Rev3-ESP32 am Mac installiert.**
Die ersten aktuellen Maschinendaten ersetzen den neutralen Hinweis
„Verbinde …“. Nach dem Neuladen zeigte die Statuszeile die Kabelstörung
einzeln, während die Verbindungsanzeige noch von „Offline“ auf „Online“
wechselte. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.38.json`.

**0.3.37 ist per WLAN-OTA auf dem Rev3-ESP32 am Mac installiert.**
Die Statuszeile zeigt weiterhin die Verbindung und den Maschinenzustand.
Im Browser blieb beim Wechsel zwischen MAN, CORE und PAR die Kabelstörung
sichtbar. Die Seitenwechsel selbst erzeugten keine Meldung.
Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.37.json`.

**0.3.36 ist per WLAN-OTA auf dem Rev3-ESP32 am Mac installiert.**
Nach dem Neuladen zeigte der Browser „Online“ und als einzige Meldung
„EtherCAT-Kabelverbindung fehlt.“ Die Meldung behält die Einstufung als
Störung. „Kein Ablauf aktiv“ steht neutral im sonst leeren Meldungsfeld.
Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.36.json`.

**0.3.35 ist per WLAN-OTA auf dem Rev3-ESP32 am Mac installiert.**
Der Boot-Selbsttest bestand. Der bereits offene Browser zeigte wieder
„PipNC 0.3.35“ und „Online“. Sieben Abfragen über 30 Sekunden ergaben
einen Verbindungsversuch seit dem Start und null WLAN-Trennungen oder
SDIO-Transportfehler. Die Hosttests decken den Wiederaufbau nach zwölf
fehlgeschlagenen Versuchen ab. EtherCAT war abgesteckt. Ein echter
Funkabbruch mit laufendem Bus bleibt zu prüfen. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.35.json`.

**0.3.34/UI12 ist per WLAN-OTA auf dem Rev3-ESP32 bereitgestellt.**
In PAR stehen Navigation und gewählter Gruppentitel in eigenen Brackets.
Die bestehende Statuszeile übernimmt Ablauf, Verbindungs- und Ladehinweise.
CORE zeigt vier feste OK-Zeilen. Der gemeinsame Knopf „Quittieren“ nutzt
die vom Server freigegebene Ereignis-ID. Chrome prüfte das Layout bei
1280 und 390 Pixel, den Leerlauftext, die Ansicht CODE, die OK-Tabelle und
einen Verbindungsabbruch ohne Einblendung. Die Zuordnung der Quittierung
wurde offline geprüft. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.34.json`.

**0.3.32/UI12 ist per WLAN-OTA auf dem Rev3-ESP32 bereitgestellt.**
Chrome zeigte **Netzwerk** als Gruppe in PAR neben **Achsen** und **Referenz**.
Der Tab lud und erlaubte Eingaben in einer Sitzung ohne Bewegungsfreigabe.
Die Firmware wies eine veraltete Speicherrevision zurück. Der technische
Endpunkt blieb ohne Admin-Schlüssel gesperrt. Der ESP32 stand zur
Prüfung im Büro bei abgestecktem EtherCAT. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.32.json`.

**0.3.31/UI12 ist per WLAN-OTA auf dem Rev3-ESP32 bereitgestellt.** Der
ESP32 stand dabei im Büro mit USB und WLAN. Der Boot-Selbsttest bestand.
Der Hostname wurde über den neuen Netzwerk-Endpunkt auf `pipnc` gespeichert
und nach einem kontrollierten Neustart unter `http://pipnc.local/` geprüft.
Chrome zeigte „PipNC 0.3.31“ und das Netzwerkmenü. Die RAM-Stände ließen sich
zurücklesen. Die sechs POS-Slots und die Grenzzuordnung stimmten mit der
Laufzeit überein, der Werkzeugbestand enthielt einen Eintrag. EtherCAT war
physisch abgesteckt. Die Busprüfung sowie Pause und NC-STOP an der Maschine
stehen für diesen Stand aus. Der Gerätebeleg liegt unter
`Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.31.json`.

**0.3.29/UI12 ist per WLAN-OTA an der Maschine bereitgestellt.** Bei Maschine
aus wurden Bedienhoheit, Sitzungssperre und Browserabbruch in dieser Reihenfolge
geprüft. CORE-Bits und Controller-Epoch blieben gleich. Über 6.728 weitere
EtherCAT-Zyklen blieb der Bus in OP mit WKC 12, null Terminfehlern und null
Linkverlusten. Das gemeldete Ausgangsabbild enthielt ausschließlich Alive.
HOLD, Programmannahme und Jog-Bremsung bei ablaufender Bedienhoheit sind
zusätzlich im Hosttest abgedeckt. Die [CORE-Schnittstelle](ESP32-P4-CORE.md#fachliche-schnittstelle)
dokumentiert den Ist-/Soll-Abgleich.

**0.3.28/UI12 ist per WLAN-OTA an der Maschine bereitgestellt.** Der Rev3 lief
in sechs Statusabfragen über 22,17 s mit Working Counter 12, 22.171 weiteren
Buszyklen und null Terminfehlern oder Linkverlusten. Das Ausgangsabbild enthielt
Alive und null Aktorausgänge. Alle 32 Browser-Routen entsprachen dem Paket
bytegenau. Im Hosttest behalten der Abbruch der Bedienverbindung nach dem
Timeralarm und der Ablauf des Heartbeats ihren fälligen EtherCAT-Zyklus.
Der Gerätebeleg liegt unter `Codex/ESP32-P4-Prüfbelege/esp32-p4-20261118/release-0.3.28.json`.

**0.3.27/UI12 lief nach WLAN-OTA an der Maschine.** EtherCAT startete ohne
automatische virtuelle Fahrt und ohne pauschale Wartezeit. Der Wartungstest
bleibt separat verfügbar. Beim ersten per WLAN erfassten OP-Status nach 8,323 s
waren der WKC 12 und das Alive-Bit im Ausgangsabbild gesetzt. Über 22,168 s
lief der Zykluszähler mit einer einzigen Initialisierung weiter. Die Beobachtung
erfasste das gemeldete Ausgangsabbild.

**0.3.26/UI12 bereitgestellt und am ESP im Büro geprüft.**
Die [strukturellen Verträge](ESP32-P4-ARCHITECTURE-AUDIT.md) und
[CORE/Alive](ESP32-P4-CORE.md) sind implementiert. BeideSDK-Builds,
254Pythonfälle samt vollständigen C-/Sanitizerprüfungen und269Frontendfälle
bestanden. USB-Installation und anschließendes WLAN-OTA mit gesundem Software-
Neustart sind belegt; alle32GUI-Routen wurden bytegenau zurückgelesen.
Der tatsächliche0.3.25-Stackfehler bei der automatischen Prüfung ist in0.3.26
behoben: Compilerarbeitsdaten besitzen einen festen Heapkontext, und der Build
begrenzt einzelne Compilerframes auf4096Byte.
EtherCAT war im Büro abgesteckt. Keine Agentenfahrt und keine neue physische
Bus-/Alive-/Bewegungsabnahme daraus ableiten. Frühere Versionsbelege unten
beschreiben ihren jeweiligen historischen Quellstand.

Der aktuelle Quellstand umfasst feste zyklische EtherCAT-Telegramme,
einen wiederverwendeten JSON-/WebSocket-Sendepuffer, EtherCAT als einzige
Anbindung und getrennte SD-Dateien für Maschine, POS und einzelne Werkzeuge.
GUI-Beschreibungen stehen statisch im Browser; der Controller liefert Werte,
wirkliche Teilnehmeridentitäten und Zustände. Firmware und Browser werden
weiter gemeinsam als geprüftes Flash-/OTA-Paket bereitgestellt. Eine SD-Webseite
ist nicht beauftragt und verspricht allein keinen Performancegewinn.

**0.3.23/UI10 ist gesund per OTA bereitgestellt und in der Original-GUI geprüft.**
Der automatische Shadow→START-Pfad bestand mit13500 virtuellen Zyklen,
499µs Maximum und anschließend sechs Teilnehmern/WKC12 bei Nullausgängen.
Vier echte GUI-Parameterspeicherungen auf0.3.22 mit identischen nativen C-Quellen
bestanden ohne Busneustart:90,868s/87 Stichproben,89861 zusätzliche Buszyklen,
Commission2 und30 SDO-Schreibvorgänge unverändert. Tempo-/Rampenwerte sowie
X-Maximum/Referenzposition wurden geändert und anschließend die vollständigen
Maschinenparameter exakt wiederhergestellt. Speicherquittungen über den eigenen
Epochwechsel kamen an; der Koordinatenwechsel gab die Bedienhoheit zurück.
Der Benutzer bestätigte seine erste echte ESP-Referenzfahrt als erfolgreich.
Der anschließend ausdrücklich freigegebene Firmwarewechsel verwirft diesen Bezug.
Agenten-Fahrten, Bahn-/Burn-in-Abnahme und mechanische Präzisionsmessung sind
damit nicht belegt.

CAT nutzt die gemeinsamen Brackets und enthält nur Bus-/Klemmendiagnose plus
Wartung. Unbekannte Achsen zeigen „—“. TOOL meldet ausschließlich in der
vorhandenen Statuszeile „TOOL nicht gespeichert“; diese führt auf anderen Seiten
zurück zu TOOL. Der Anzeige-Testentwurf wurde verworfen, kein Werkzeug gespeichert.
„Verbinde…“ erscheint nach100ms und endet erst nach500ms stabiler Erholung;
die250-ms-Bediensperre bleibt unverändert. Ein Versionskonflikt hält „Seite neu
laden“ ohne Reconnectschleife. PAR/TOOL warten vor dem ersten Abruf auf ihre
bestätigte Sicht; die Demo wird erst auf sichtbarem CODE geprüft.219 Frontendfälle,
12 Asset-Sanitizertests und61 bytegenaue Geräteantworten auf32 Routen bestanden.

Historischer0.3.20/UI10-Bootbeleg:13504 virtuelle Shadowzyklen,499µs Maximum,
sechs Teilnehmer/WKC12 und Commission2.0.3.21 enthielt einen bei der Liveprüfung
erkannten Zugriff auf den entfernten USB-Slider;0.3.22 behebt ihn und ergänzt
eine Regression durch den tatsächlichen Diagnose-Cleanup und `controls()`.

Historischer0.3.19/UI9-Stand vom17.11.2026: Beide SDK-Builds,196 Frontend-
fälle,12 Asset-Sanitizertests und32Routen/61 bytegenaue Geräteantworten bestanden.
GEN und die allgemeine keygebundene Browserzeichnung sind geprüft; die auf0.3.18
verlorene GUI-Speicherquittung ist in0.3.19 behoben. Tatsächliches SD-Speichern,
ausdrückliches Überschreiben und bytegenaues Wiederöffnen bestanden. Der einzige
automatische EtherCAT-Nullstart traf bei stromloser Station auf PHY-Link-down:
ein Versuch, null Buszyklen, Ausgänge/REF/Enable/AUX0 und kein Owner bei diesem
Versuch. Die Maschine blieb bei dieser Prüfung ausgeschaltet; ein echter
OP-Bootnachweis sowie physisches HOME und Achsfahrten standen damals aus.
Der0.3.16/UI8-Beleg betrifft ausschließlich die lesende CAT/CORE-Trennung;
für diese Version gab es keinen Busstart, Shadow, HOME oder Fahrversuch.
Der letzte vollständig bestandene180-s-Nullausgangslastlauf gehört zu0.3.15:
180,132s mit CORE-Beobachtung, SD-Laden und großer GUI-Compileanfrage.
Die250-ms-Anzeigefrische und alle nativen Guards wurden eingehalten.
Dies ist ein einzelner bestandener Versionslauf, keine allgemeine WCET- oder
WLAN-Dauerlastgarantie. Physisches HOME und Achsfahrten bleiben ungeprüft;
Endzustand dieses historischen Laufs: MasterSTOP, kein Owner, REF0, Ausgänge0.
Die Versionen dürfen nicht zu einem gemeinsamen Pass
zusammengezogen werden:

- **0.3.7:** Shadow bestanden, anschließend Abbruch des Nullausgangslaufs bei
  Zyklus3066 mit „Process/state receive budget exceeded 700 us“. WKC12,
  keine WKC-/RX-/Sendefehler und keine ausgelassenen Timeralarme; alle Ausgänge
  null. Die LRW-Teilmessung lag bei551µs. Die Zyklusmessung1162µs schließt den
  Fehlerpfad ein und ist kein Beleg einer reinen LRW-Drahtlaufzeit. Die konkrete
  Ursache dieses Ausreißers ist nicht nachgewiesen.
- **0.3.8:** Nur zusätzliche LRW-/AL-Phasenmessung, keine veränderten Guards
  oder Taskbindungen. Shadow mit14972Zyklen und sieben Fensterübergaben
  bestanden; anschließend180,213s Nullausgangslauf unter GUI-/SD-/Compilerlast
  mit180383Zyklen am Laufende, WKC12, keinen WKC-/RX-/Fristfehlern und keinen
  ausgelassenen Alarmen. Größter Gesamtzyklus890µs. Die484618-Byte-Kugel wurde
  bytegenau von SD geladen; die große GUI-Compileanfrage dauerte rund17,36s
  einschließlich Dateikanal-Roundtrip, nicht als isolierte Compiler-CPU-Zeit.
  Danach explizitSTOP. Dieser bestandene Versionslauf widerlegt den
  vorangegangenen0.3.7-Fehler nicht und erklärt dessen Ursache nicht.
- **0.3.9:** Hosted-/lwIP-Bindung aufCPU0 und begrenzter Tasknachweis sind
  implementiert. Der Bootnachweis bestätigt sechs gestartete Hosted-Tasks
  mit Affinität und tatsächlichem Kern0. Ein anschließender GUI-Großcompiletest
  verlor jedoch den bedienenden WebSocket; der Beobachter blieb verbunden,
  die HTTP-Anfrage wurde wegen geschlossener Bedienverbindung abgewiesen.
  Endzustand: Master gestoppt. Ursachenklärung und abschließender
  Nullausgangs-/GUI-Lastnachweis dieses Standes bleiben offen.
- **0.3.10:** Zusätzliche Sendepfaddiagnostik ohne Änderung der Frist oder
  Sendesemantik. Beim bedienenden Zustandskanal wurden729 von3419 Paketbytes
  übertragen, danach endete der Versand mit EAGAIN/errno11 an der bestehenden
  Socket-Sendefrist. Der Master war anschließend gestoppt. Das ist ein
  dokumentierter Transportabbruch, kein bestandener Großcompile-Lasttest.
- **0.3.11:** UI8 begrenzt die ausstehenden normalen Zustände pro Socket mit
  einem ausdrücklichen, rein lesenden Zustands-ACK. Beide SDK-Builds, die
  vollständige Sanitizerprüfung und143 Frontendfälle sind bestanden. Der
  erste reine GUI-Lastlauf mit bedienendem und beobachtendem Client bestand:
  vollständiger Kugel-Compile-Roundtrip15,391s/493161Antwortbytes, größte
  Zustandslücke beim Bediener113,639ms, längster gemessener Sendepfad971µs,
  keine Sende-/Transportfehler. Zehn Seitenwechsel bestanden die Basis-/Zusatz-
  Trennung;26 Assetrouten mit49Antworten wurden geprüft. Anschließend bestanden
  Shadow und180s Nullausgangsbus mit180120Zyklen, Gesamtmaximum739µs
  (Bus517/Control376/Publikation112µs) und ohne Sendefehler. Gleichzeitig
  bestand der CAT-Dateikanal: Kugelquelle bytegenau von SD in1,182s geladen,
  Compile-Roundtrip16,104s, größte Zustandslücke163,832ms. Sechs Hosted-Tasks
  sind aufCPU0 nachgewiesen.

  **Begrenzung dieses Ergebnisses:** Der zusätzliche CORE-Beobachter beendete
  sich lokal nach einer Zustandslücke über500ms. Die Ursache ist unbekannt;
  daraus wird kein nachgewiesener Server-Sendeabbruch abgeleitet. Der
  kumulierte Diagnosezähler `client_frees` lag nach Idle bei22, bis47s bei68,
  deutlich über der Zahl der bewusst gestarteten Testfenster. Eine alte GUI
  mit Wiederverbindungen ist plausibel, aber nicht bewiesen. Der Benutzer
  bestätigte anschließend das Neuladen der GUI. Vor diesem Nachtrag war der
  Mac für die Browserinspektion gesperrt; der Einfluss konnte nicht am Browser
  geprüft werden. Nach der Reloadbestätigung wurde kein0.3.11-Wiederholungslauf
  begonnen, weil zuerst die beauftragte CORE-Verbindungsliste für0.3.12 umgesetzt
  wird. Der alte Client ist damit weder nachgewiesen noch als Ursache beseitigt.
  Das Ergebnis bleibt **keine vollständige Lastabnahme**.

  Der damalige Endzustand war MasterSTOP, kein Owner, REF0 und Ausgänge0.
  Es gab keine physische Bewegung oder HOME-Abnahme. Dieser Versionslauf
  bleibt ein Teilergebnis, kein automatischer Wiederholungs- oder Fahrversuch.
- **0.3.12:** CORE zeigt die begrenzte Liste aller aktuell aktiven GUI-WebSocket-
  Verbindungen dieses ESP. IP, Browserkennung, öffentliche Verbindungskennung,
  Rolle, wirkliche Bedienhoheit, Datensicht und Zustands-ACK-Zeiten kommen aus
  den tatsächlichen Sitzungen, ohne LAN-Suche oder neue Metadatenroute. Die
  Anzeige wurde am echten Browser geprüft; im kombinierten Lauf wurden13 CORE-
  Frames mit Verbindungsliste geprüft. Der Lastlauf brach nach1,665s bei einer
  CORE-Zustandslücke von256ms ab: Die unveränderte Anzeigefrische verlangt
  strikt weniger als250ms. Gleichzeitig lief das SD-Laden der Kugel mit rund
  492kB-Dateikanalantwort und1,737s Roundtrip. Alle drei Verbindungen waren
  UI8-bereit, ohne Bedienhoheit und ihrer CORE-/CAT-Datensicht zugeordnet;
  ein alter oder nicht bereiter Tab ist für diesen Lauf keine Erklärung.
  Der Echtzeitteil blieb bis zum Abbruch fehlerfrei, größter Gesamtzyklus559µs;
  daraus wird kein bestandener180-s-Lastlauf abgeleitet. Automatisches
  Fehlercleanup stoppte den Master. Keine physische Bewegung oder HOME-Abnahme.
- **0.3.13:** Der periodische `p4_ui_pump` läuft aufCPU0 mit Priorität4 statt2;
  Bulkantwort-Worker3 und HTTPD4 bleiben unverändert. Damit wurde der konkrete
  Prioritätskonflikt zwischen GUI-Anstoß und durchgehender Bulk-Sendeschleife
  korrigiert. Vier begrenzte POD-Werte messen den tatsächlichen Aufwachabstand
  (`pump_wake_last_us`/`pump_wake_max_us`, erster Wake ausgeschlossen) und die
  Zeit von vor `httpd_queue_work` bis zum Callback-Einstieg
  (`pump_queue_last_us`/`pump_queue_max_us`, ursprünglicher Pending-Zeitstempel
  bleibt erhalten). Beide Messungen enthalten Scheduling und sättigen bei
  UINT32_MAX. Host-/Sanitizerprüfung und beide SDK-Objekte bestanden.
  **Der Geräte-Lastlauf scheiterte erneut:** nach1,616s bei250,18ms CORE-Lücke
  während des SD-Ladens mit1,345s Roundtrip. Gemessene Maxima: Pump-Aufwachabstand
  36,5ms, Queuewartezeit67,8ms; keine Sendefehler. Der Echtzeitteil blieb ohne
  RT-Fehler, Gesamtmaximum551µs. Die korrigierte Priorität allein genügte nicht;
  dies ist kein bestandener180-s-Gesamtlastlauf und keine physische HOME-Abnahme.
- **0.3.14:** Nur `send_rpc` für GUI-RPC-Antworten erhält ein
  begrenztes Sendetempo: höchstens4096Byte pro Stück, nach jedem erfolgreichen
  nichtletzten Stück nominal32ms Pause. Kleine beziehungsweise letzte Stücke
  bekommen keine zusätzliche Pause; ein blockierter Versand wird nicht durch
  nachfolgende Bursts aufgeholt. Das entspricht rechnerisch ungefähr125KiB/s;
  RTOS-Tickphase und weiterer Aufwand machen daraus keine harte Rate oder
  gemessene Mindestdatenrate.57 Host-/Sanitizerfälle mit3583 C-Prüfungen und
  beide SDK-Objekte sind bestanden.
  Bei einer fehlgeschlagenen unvollständigen Chunkantwort wird der HTTP-Socket
  geschlossen. Statusantworten, WebSockets und andere Raw-APIs werden dadurch
  nicht verzögert. Der Prüfhelfer bleibt unverändert:8997Byte rohe Statusantwort
  bei ungefähr5Hz ergeben rund45kB/s zusätzliche Statuslast. Pump-Priorität4,
  UI8-ACK-Vertrag,250-ms-Anzeigefrische,700-µs-Empfangsbudget und1-ms-Gesamtguard
  bleiben erhalten. **Der instrumentierte Geräte-Wiederholungslauf scheiterte
  vor dem HTTP-Versand:** Relativ zum Laufbeginn kam der letzte CORE-Frame bei
  +1,433s, die Ladeanfrage begann bei+1,494s, der Frischefehler wurde bei+1,695s
  erkannt. Erste HTTP-Antwortheader kamen erst bei+2,303s,809ms nach der Anfrage.
  Die mit Pausen versehene Bodyübertragung folgte erst danach. Damit liegt die
  belegte CORE-Lücke zeitlich vor der Wirkung dieser Sendepausen; die Pausen
  lösen diesen Fehler nicht. Dieser0.3.14-Versuch ist kein bestandener
  kombinierter Lastlauf.
- **0.3.15:** Im gepinnten SDK teilen SD-Karte an Slot0/5MHz
  und WLAN-SDIO an Slot1/20MHz einen globalen SDMMC-Transaktionsmutex. Eine große
  `fread`-Anfrage kann mehrere Transaktionen auslösen; FAT-Cluster und Ausrichtung
  bestimmen deren Aufteilung. Daraus wird kein einzelner512-kB-DMA-Transfer
  oder eine über die ganze Datei gehaltene Mutexdauer abgeleitet.
  `read_raw` liest höchstens4096Byte pro Leseaufruf.
  `p4_files_set_cooperate` bindet einmal beim Start einen CPU0-Callback ein,
  der zwischen vollen Blöcken einen echten, nicht gedrosselten RTOS-Tick abgibt.
  Die Dateisperre bleibt über die ganze Datei erhalten; der jeweilige SDMMC-
  Aufruf ist vor dem Callback beendet. Größenlimits, Fehlerregeln und bytegenaue
  Dateiinhalte bleiben erhalten.167258 Files-Prüfungen mit Strict und Sanitizern
  sowie Files-/Main-Objekte beider SDK-Varianten sind bestanden.
  Pump-Priorität4 und GUI-RPC-Sendepausen bleiben bestehen; Status- und
  WebSocket-Sendepfade werden nicht zusätzlich verzögert. CPU1, Zustands-ACKs,
  250-ms-Anzeigefrische,700-µs-Empfangsbudget und1-ms-Gesamtguard bleiben
  unverändert. Beide vollständigen SDK-Builds sowie die vollständigen Host-/
  Sanitizer- und Frontendprüfungen sind bestanden.

  **Kombinierter Gerätenachweis bestanden:**

  - Virtueller CPU1-Shadow am echten Bus:14973Zyklen, Maximum506µs,
    sieben tatsächliche Fensterübergaben, physische Ausgänge0.
  - Hauptlauf:180,132s,180342Buszyklen, WKC12, sechs Teilnehmer und25+25Byte.
    Alle Ausgänge blieben0; keine WKC-/Empfangs-/Sende-/Drive-/Link-/Frist-,
    Zähler- oder Ausgangsinvariantenfehler und keine ausgelassenen Alarme.
  - Größter RT-Gesamtzyklus725µs. Getrennte Phasenmaxima: Bus500µs,
    Control385µs, Publikation109µs; diese Maxima werden nicht addiert.
  - CORE:1424 Frames und jede darin enthaltene Verbindungsliste validiert,
    größte Zustandslücke232,329ms bei strikt250ms Grenze. Höchstens drei
    tatsächliche Verbindungen, zwei mit CORE und eine mit CAT; alle ohne
    Bedienhoheit.
  - GUI-Pump-Aufwachmaximum32448µs, Queuewartemaximum14225µs,
    Sendepfadmaximum1283µs; sämtliche Sende-/Transportfehlerzähler0.
  - Paralleler Dateikanal: Kugelquelle bytegenau von SD geladen;
    Ladeantwort492718Byte in4,890s. Vollständiger Vorschau-/Compile-Roundtrip
    20,957s mit493161Antwortbytes, größte CAT-Zustandslücke154,029ms.
    Der kanonische Dokumentschlüssel mit Präfix `fa59` blieb unverändert.
  - Original-GUI-Anzeige und Bedienübernahme im Idle, Seitenwechsel sowie
    26 Assetrouten mit49 Antworten bestanden. Die Bedienübernahme im Idle
    ist vom ownerfreien Nullausgangslauf getrennt.

  Dies qualifiziert genau diesen180-s-Lastlauf unter den geprüften Bedingungen;
  es ist kein WCET-Beweis oder allgemeiner WLAN-/Dauerlastnachweis. Physisches
  HOME und Fahrten bleiben ungeprüft, der Benutzer referenziert zuerst selbst.
  Bestätigter Endzustand: MasterSTOP, kein Owner, REF0, Ausgänge0.
- **0.3.16:** Der bisher in CORE gezeigte Adapterstatuskopf und
  EtherCAT-Detailphasen werden CAT zugeordnet. Die Browserübertragung
  `ethercat.receive_timing` gehört ausschließlich zum bestellten CAT-Zusatz,
  gebunden an `view_id`, Socket und Epoch. LRW-/AL-Sende-/Wartephasen und
  AL-WKC bleiben zusammen mit der Busdiagnose. CORE behält den aggregierten
  CPU1-Buszeitanteil am Gesamtzyklus sowie Regler-/Planerwerte und die GUI-
  Verbindungen. Gemeinsame Safety-/Fehler-/Ownerdaten, native Regeln und
  Fristen ändern sich dadurch nicht.
  **Prüfungen bestanden:** Mapper jeweils509453 Checks unter Strict sowie
  ASan/UBSan,147 Frontendfälle einschließlich16 Statuskopffällen und zwölf
  gezielte CORE-/CAT-Fälle; Legacy- und Rev3-SDK vollständig gebaut.
  OTA und gesunder Freshboot bestätigten0.3.16; das Image hat2091104Byte,
  SHA256 `086a96cf98a494cdf213f8c2802d3e252fa13eca661ba49fd342a2e20604fcce`.
  Zehn lesende Seitenwechsel am Gerät bestätigten `receive_timing` nur in CAT,
  dessen Abwesenheit in CORE und unveränderte Basis in allen anderen Views;
  26Routen mit49 Assetantworten waren bytegenau. In der Original-GUI wurden
  CAT-Adapterstatus/Phasen und CORE-Regler/Planer/GUI-Verbindungen/Zykluszeit
  visuell bestätigt. Endzustand: MasterSTOP, kein Owner, REF0, Ausgänge0.
  Für0.3.16 gab es keinen Busstart, Shadow, HOME oder Fahrversuch;0.3.15
  bleibt der letzte vollständige180-s-Nullausgangslastnachweis.
- **0.3.17/UI9, Zwischenstand bereitgestellt:** OTA und Boot sind gesund.
  Der einmalige native EtherCAT-Nullstart scheiterte bei ausgeschalteter Station
  an PHY-Link-down: attempts1, cycles0, Ausgänge/REF/Enable/AUX0, kein Owner bei
  diesem Versuch. STOP oder Fehler lösen keinen
  automatischen Wiederholungsversuch aus. Der Browser erhält eine schlankere
  Statusdarstellung, gemeinsame kantige Bereichsköpfe und HLP mit sechs Themen
  für alle39 vorhandenen Einträge. GEN ersetzt PROG und erzeugt NC lokal;
  eine nummerierte nominale2D-Skizze zeigt Form und Muster, CODE bleibt der
  einzige Ort für Compilerprüfung und Werkzeugbahn. Der unabhängige
  C-Referenzsatz enthält48 Fälle:16 gültige und32 Fehlerfälle. Der P4-RPC
  `program_generate` und seine Produktreferenz auf den C-Generator entfallen;
  unbenutzte Generatorsektionen können beim Firmwarelink entfernt werden.
  UI9 sperrt alte UI8-Tabs über das bestehende Reload-Gate.27 Assetrouten
  enthalten das zusätzliche Generator-JavaScript. Ein erfolgreicher OP-Bootstart,
  HOME oder Fahrversuch wurde damit nicht nachgewiesen.0.3.15 bleibt der letzte
  180-s-Nullausgangslastnachweis.
- **0.3.18/UI9, Zwischenstand bereitgestellt:** OTA und Boot sind gesund;
  das Image hat2343920Byte, SHA-256
  `8862b66d8a810bac315f02d2f3c51793e6e011dc5acd8fd027c08ffd0ec5aba7`.
  Die allgemeine CODE-Bahnzeichnung nutzt denselben
  C-Interpreter lokal als WASM im Browser-Worker, auch für importierte oder
  editierte unterstützte NC-Quellen. Der ESP liefert weiterhin seine verbindliche
  analytische Prüfung und rollierende Bewegungsplanung. Exakter Quell-/Werkzeug-/
  Profilkontext und identischer Dokument-Key sind Voraussetzung für die Übernahme
  der lokalen Zeichnung.32 feste Assetrouten schließen Worker, Loader, WASM und
  den SD-Programmdialog ein. Beide SDK-Builds,192 Frontendfälle und12 Asset-
  Sanitizertests bestanden. In der tatsächlichen Oberfläche waren GEN auf
  1280×720 und1024×768 ohne Seitenscroll, die rechts angeordnete gefüllte/
  gerahmte Skizze mit Positionen1…4, die78370-Segment-Kugelzeichnung mit
  passendem nativen Key sowie bytegenaues SD-Öffnen der484618-Byte-Quelle
  erfolgreich. Die geänderte Größenangabe20 wurde amber markiert; die globale
  Warnung beim TOOL-Seitenwechsel funktionierte.
  SD-Speichern war dagegen als Bedienfolge **nicht bestanden**: Die35-Byte-
  Testdatei wurde serverseitig bytegenau geschrieben, aber der eigene
  vorübergehende `P4_UPDATING`-Zustand setzte `editing.canSave=false`. Das
  Dateimodul verwarf damit seine noch offene Speicherquittung und zeigte
  „Dateizugriff nicht freigegeben“. Die Datei wurde danach unabhängig gelesen
  und nach Bedienfreigabe entfernt; die sieben ursprünglichen Dateien blieben
  erhalten. Das ist ein Quittungs-/GUI-Fehler, kein nachgewiesener Datenverlust.
  Zwei vollständige AX-Abfragen von rund500KB gingen mit Frischeabbrüchen
  einher; ohne diese Vollabfrage bestanden die Compilerprüfungen. Ein paralleler
  CORE-Beobachter erhielt über100s796Frames, größte Lücke157,135ms, keine
  über250ms; native TX-Fehler0. Diese begrenzten Instrumentierungsbeobachtungen
  sind keine allgemeine Browser-WCET-/Dauerlastgarantie oder Busqualifikation.
  Der einmalige Boot-Nullstart scheiterte weiterhin bei stromloser Station an
  PHY-Link-down (attempts1, cycles0, Ausgänge/REF/Enable/AUX0, kein Owner bei
  diesem Versuch). Keine Bewegung und kein erfolgreicher OP-Bootnachweis.
- **0.3.19/UI9, bereitgestellt und begrenzt geprüft:** Gesundes OTA/Freshboot;
  Image2344400Byte, SHA-256
  `c3740bcf23660953b155c3cd08f303beb95710c6ba0e59522f94311ae3a8240c`.
  Beide vollständigen SDK-Builds,196 Frontendfälle und12 Asset-Sanitizertests
  bestanden;32Routen/61 tatsächlich geladene Antworten waren bytegenau.
  Die enge Dateimodulkorrektur erhält die Quittung
  einer angenommenen eigenen Speicheroperation über den zugehörigen temporären
  UPDATING-Zustand. Auch ein späterer Freigabeverlust in derselben Verbindung
  darf eine bereits bestätigte Speicherung ehrlich anzeigen, erlaubt jedoch
  keinen neuen Schreibvorgang. Socket-/Epochwechsel, Disconnect oder Schließen
  entwerten offene Antworten weiterhin; Backend-Guards und Laufsteuerung bleiben
  unverändert. In der tatsächlichen GUI bestanden Speichern mit Quittung,
  Überschreiben erst nach zweitem Klick und SD-Öffnen über einen anderen lokalen
  Entwurf:35Byte exakt, keine stillschweigende Compiler-/Startaktion. Die eigene
  Testdatei ist entfernt, alle sieben ursprünglichen Programme sind erhalten.
  Zehn lesende UI9-Seitenwechsel bestätigten Basis-/Zusatztrennung und die
  unveränderten CAT-/CORE-Grenzen. Der alte UI8-Client blieb mit echtem Mismatch,
  `can_control=false` und `control_available=false` gesperrt; der reale PHY-Fehler
  hatte Vorrang vor dem Reloadtext. READY9 entfernte nur den Mismatch und nahm
  keine Bedienhoheit. Der normale gesunde Reloadtext bleibt im Hosttest geprüft.
  Der abschließende0.3.19-Lauf bestätigte in der echten Beobachter-GUI erneut
  das SD-Laden der484618Byte, native Prüfung und Workerzeichnung mit78370
  Segmenten/7948Bewegungen/148389,8mm sowie alle drei runden Projektionen.
  Parallel kamen über60,089640s473CORE-Frames an,
  größte Lücke225,743042ms<250ms, keine Überschreitung; dies bleibt eine
  begrenzte GUI-/Transportbeobachtung bei ausgeschalteter Station.
  Die Breitenumschaltung wurde anschließend separat ohne Abbruch verifiziert
  und gehört nicht zu diesem60-s-Messfenster.
  Die Station blieb ausgeschaltet; ein einmaliger PHY-Link-down-Bootversuch mit
  cycles0/Nullausgängen ist kein OP-/HOME-/Fahrnachweis. Ende: idle, MasterSTOP,
  kein Owner, REF/Enable/AUX0, alle DO0.0.3.15 bleibt der letzte vollständige
  180-s-Nullausgangslastpass.
- **0.3.20/UI10, bereitgestellt:** OTA und Boot gesund. Die einmalige
  Bootqualifikation bestand13504 virtuelle Shadowzyklen mit499µs Maximum;
  anschließend bestätigte Root OP mit sechs Teilnehmern/WKC12 und
  Commission-Zähler2, alle physischen Ausgänge0. Das ist ein Boot-/Busnachweis,
  keine physische Referenz- oder Fahrabnahme und kein neuer180-s-Lastpass.
  NC-Softübernahme und getrennte Bedien-/Bewegungsbereitschaft sind implementiert;
  ein tatsächlicher Machine-Save-Nachweis dieses neuen Pfads steht noch aus.
- **0.3.21/UI10:** Bereitgestellt, aber die Live-GUI-Prüfung fand den verbliebenen
  Zugriff auf den entfernten USB-Slider. Dieser Stand ist kein GUI-Pass.
- **0.3.22/UI10:** Slider-Cleanup korrigiert; vier tatsächliche GUI-Speicherungen
  ohne Bus-/SDO-Neustart und mit exakt wiederhergestelltem Maschinenprofil bestanden.
- **0.3.23/UI10:** Initiales PAR-Laden, TOOL-Warnung/Rücknavigation/Verwerfen,
  CAT-Brackets und responsive Einrückung am Gerät geprüft. Unnötige anfängliche
  Demokompilierung außerhalb CODE entfällt; HTTP-Fehler bewahren die Serverursache.

Ein bestandener Nullausgangstest
ist keine physische Bewegungsabnahme. **Der Benutzer referenziert den ESP zuerst
selbst; es gab bisher keine echte ESP-Referenz- oder Achsfahrt durch den Agenten.**

Historisch: Nach der ersten0.2.17-OTA blieb WLAN zunächst unerreichbar.
USB-Bootlog und eine erneute OTA bestätigten gesunde Boots ohne Panic;
die Ursache der ersten Nichterreichbarkeit bleibt offen. Der private
Same-Version-Prüfhelfer verlangt inzwischen zusätzlich eine neue Controller-Epoch.

Der folgende Busbeleg beschreibt den abgeschlossenen0.2.16-Test:
Der ESP nutzt seine eigene5-V-Versorgung und den realen Sechsteilnehmerbus
EK1100 → EL1018 → EL2008 → EL7041 X/Y/Z. Der Benutzer hält48V bewusst aus.
WLAN-OTA und Boot-Selbsttest sind bestätigt. Die vollständige1319-Byte-
`Machine.ini` und sieben NC-Beispiele liegen auf SD; Network.ini bleibt privat.

Der CPU1-Shadowtest mit simulierten Motoren unter echtem EtherCAT-Verkehr
bestand13087Zyklen einschließlich HOME, Geraden, Kreisen in drei Ebenen,
G4/M0 und Einzelzielen: maximal564µs für Bus, Rechnen und Publikation zusammen.
Alle25physischen Ausgangsbytes blieben null. Der anschließende normale
180-s-Nullausgangstest mit WKC12 und großer Vorschau bestand:187645Buszyklen,
keineWKC-/RX-/Fristfehler, keinverlorenerTimertermin, keineWLAN-Trennung;
maximal698µs Gesamtzyklus. Danach explizitSTOP und Nullausgänge bestätigt.
**Bei diesem historischen0.2.16-Test gab es keine physische ESP-Referenzfahrt.**

Die vollständige484618-Byte-Kugeldatei wurde während des realen Busbetriebs
über den Original-GUI-Dateikanal in44,186s geprüft. Die3907231-Byte-Antwort
enthält den exakten Quelltext; der Dokument-Schlüssel ist unverändert.
Der Bus lief nach dem Abruf weiter; bis dahin gab es keinen ausgelassenen
Timertermin, keine WKC-/RX-/Fristfehler und keine WLAN-Trennung. Der
Gesamtzyklus-Maximalwert lag bei698µs. Das ist eine Rechen-/Bus-/GUI-Prüfung,
kein Nachweis mechanischer Positionen, Drehrichtungen oder Schalterverdrahtung.

Die wichtigsten Änderungen gegenüber dem ersten Original-GUI-Stand:

- Code und Read-only-Daten laufen über die SDK-XIP-Funktion aus HEX-PSRAM200MHz.
  Die vorherige Flash-Ausführung überschritt bereits im ersten virtuellen
  Zyklus1ms. Der XIP-Build belegt etwa1,9MiBPSRAM und zusätzlich rund10,6kB
  internen Speicher für Start-/Kopierfunktionen; die Wirkung wurde am Bus gemessen.
- lwIP-Puffer bevorzugen PSRAM. EtherCAT- und ESP-Hosted-DMA bleiben intern.
  Die SDK-Option verlangt zusätzlich statische WiFi-TX-Puffer16 plus Cache32;
  RX10, BA6 und TCP-OoSeq4 bleiben fest. Das ist kein reiner Puffer-A/B-Vergleich.
- Live-Status liest ausschließlich freie Bytes und historische Minima über
  konstante Heap-Zähler. Größte freie Blöcke sind `null`, `largest_available:false`.
  Ihre frühere Ermittlung durch vollständigen Poolwalk unter Heap-Sperre war
  ein konkreter Kopplungsverdacht bei einem25-ms-Timerfehler unter großer
  Vorschau. Numerische Werte des ausdrücklichen Offline-Benchmarks bleiben erhalten.
- Bus-, Control-, Publikations- und Shadow-Phasenzeiten sind getrennt auslesbar;
  Laufzeitfehler bleiben vor STOP-Bereinigung erhalten. WLAN-Trennungszähler,
  letzter Grund und Zeitstempel bleiben seit Boot über STOP/Reconnect erhalten.
- Der frühere0.2.0-Health-Stacküberlauf ist behoben. Präziser JSON-Direktdruck,
  begrenzte Sendefristen und ein16-kB-TCP-Sendefenster erhalten Originaldaten
  und Dokument-Schlüssel. Die1-ms-/700-µs-Guards wurden nicht abgeschwächt.

**Implementierter Quellstand, noch ohne ESP-Bewegungsabnahme:** feste
EtherCAT-Station, CPU1-Regelzyklus, CPU0-Compiler/Web/SD, HOME Z→Y→X,
XYZ-Tippen und absolute Einzelziele, native G-Code-Geraden/Kreise/Helices,
vorgeladene M3/M5/M8/M9/G4/M0-Ereignisse, Feedhold und vorbereiteter Override.
A–F-Nullpunkte, zusätzliche POS-Box und Z-Sperre liegen in `POS.ini`,
Achsparameter in `Machine.ini`; Programme und einzelne Werkzeugdateien separat
auf derselben SD.
Parken und Antasten sind in der ESP-Anbindung noch nicht freigegeben. M6 bleibt
entsprechend Benutzerentscheidung bis zum Messtaster zurückgestellt.
Die Spindelansteuerung ist Ein/Aus; eine S-Drehzahl wird nicht vorgetäuscht.

Nichtnull-PDOs brauchen den bestätigten START-Pfad, vollständige Achsparameter,
einen bestandenen CPU1-Shadowtest unter realer Buslast, aktuelle Bedienlease
und einen gültigen Reglerauftrag. Normale Fahrten verlangen vollständige REF
und bestätigte Grenzrevision. STOP/Fehler/Neustart verwerfen Bezug und Aufträge;
kein automatisches HOME, Quittieren oder Fortsetzen. Vor Agentenfahrten gilt
die konkrete Ankündigung und frische ausdrückliche Beobachtungsbestätigung aus
AGENTS.md.

</details>

## Offene Bedien- und Performancearbeiten

- Der erste echte CPU0-Vollplanungsbenchmark unter0.2.17 scheiterte vor dem
  Lookahead an der Reservierung der großen `TrajectoryState`-Tabelle. Die
  Compilerphase einschließlich Vorschau-/Schlüsselaufbau dauerte14,501449s;
  insgesamt19,686849s bis zum Fehler. Das ist keine erfolgreiche Gesamtplanzeit.
  Alle privaten Allokationen wurden danach freigegeben, globaler Job/REF und
  physische Ausgänge blieben null. Benutzerentscheidung: direkt zum rollierenden
  Planer wechseln. Ab0.3.1 läuft der Fahrweg über eine besitzende analytische IR
  und drei kleine Fenster mit je64 Quellsegmenten. Es gibt keinen
  Vollplan-Fallback. Quelle, G41/G42, Aufrufe, Ereignisse und analytische Grenzen
  werden weiterhin vollständig geprüft, bevor das erste Fenster READY wird.
- **PIN ausschließlich TODO:** Benutzerentscheidung16.11.2026. Eine spätere
  optionale PIN müsste sich in die vorhandene Oberfläche einfügen. Jetzt keine
  PIN, kein zusätzlicher Login, keine neue Freigabestufe implementieren.
- Vorschauprofiling: CPU0-Zeiten für Interpretation, Geometrieaufbereitung,
  JSON und Übertragung getrennt messen. Darstellung/Abtastung/Vereinfachung
  kann ins Endgerät; verbindliche G-Code-Auswertung, korrigierte Geometrie,
  Grenzen und Echtzeitbewegung bleiben im ESP. Browserdarstellung an denselben
  bestätigten Plan/Programmschlüssel binden. Kein zweiter G-Code-Interpreter.
- Die Zielentscheidung16.11.2026 trennte die verbindliche Bahnplanung auf dem
  ESP von einer optionalen Endgerät-/CAM-Zeichnung und erwog dafür ein externes
  8-Bit-Graustufen-PNG. Dieser Bildweg ist nicht implementiert. Seit0.3.18
  verwendet stattdessen den gemeinsamen C-Interpreter als lokales WASM im Browser.
  Quelle, Werkzeugtabelle, Profil und Compilekontext werden an denselben nativen
  Dokument-Key gebunden; der Istpunkt bleibt unabhängig. IR-Trennung und
  rollierende Planung bleiben auf dem ESP. Ohne passende Zeichnung zeigt CODE ausdrücklich
  „Geometrie geprüft · keine Bahnzeichnung“. Der
  [Architekturstand](ESP32-P4-STREAMING-PLAN.md) beschreibt Handoff, Stoppreserve,
  Unterlauf und die verbleibenden Gerätenachweise. Eine Fensterdauer wird nicht
  als Gesamtprogrammlaufzeit ausgegeben.
- Schnelle Livewerte und seltene Metadaten trennen; aktuelle Implementierung
  und Grenzen stehen im folgenden Abschnitt. Keine alte Zustandsschlange nachfahren.
- Physische ESP-Referenz-/Fahrabnahme und die ausdrücklich benannten
  Funktionslücken zuerst nachweisen.

## Gewohnte Oberfläche und Zugriff

Der ESP32-P4 liefert die Weboberfläche aus `src/frontend/` aus. Die aktuelle
GUI tauscht Status und Befehle in binären Telegrammen aus. Der HTTP-Dateikanal
überträgt weiterhin Programme und andere größere Inhalte.
[Aktuelles HMI-Protokoll](ESP32-P4-CORE.md#befehlsformat)

<details>
<summary>Früherer Text-WebSocket und READY-Abgleich</summary>

`src/frontend/` bleibt die kanonische Browseroberfläche. Ein deterministisches
Flash-Paket enthält seit0.3.18 weiterhin32 feste Routen einschließlich
`/program-generator.js`, `/program-files.js` und der vier Preview-Routen.
Der [Assettest](../tests/esp32-p4/test_assets.py) prüft Routen, Dateizuordnungen
und MIME-Typen. Die ESP-Fassade bedient das ursprüngliche
PipNC-Protokoll über `/ws`; große Datei-/Compileranfragen und die ausdrücklich
angebotenen persistenten POS-Aktionen verwenden den sitzungsgebundenen
HTTP-Dateikanal. Heartbeats, Touch-/Jog-Freigaben und die geordnete
Zustandssynchronisierung bleiben an den echten WebSocket gebunden.

UI-Protokoll12: Jede Seite erhält dieselbe gemeinsame Livebasis: Positionen, Bezug, aktuelle
Fahr-/Ausgangsfreigaben, Grenzen und kurzer Lauf-/Fehlerstatus. Der Browser
bestellt über denselben geordneten WebSocket nur den Zusatz seiner offenen
Seite. `view_id` steigt monoton; Seite, Socket und Controller-Epoch binden die
Antwort. CAT→CORE→CAT übernimmt deshalb keine gepufferten alten CAT-Antworten.
Die Seitenauswahl erteilt und erneuert keine Bedienhoheit.
Job-/Quellkennung, M0-Ereignisindex/Nonce, Pause-/Weiterfreigaben und die
angeforderten/angewendeten Overridewerte bleiben in der gemeinsamen Basis.
Keine Bedienentscheidung benötigt alte CAT-/CODE-Extras als Ersatz dafür.

Der seit UI8 bestehende ACK-Vertrag erlaubt pro Socketgeneration höchstens
einen unbestätigten normalen
Zustandsframe. Nach Annahme des vollständig empfangenen Zustands, vor dem
aufwendigen Zeichnen, antwortet der Browser auf demselben Socket mit
`{"type":"state_ack","seq":<Frame.seq>,"controller_epoch":"<Frame.controller.epoch>"}`.
Die Sequenz muss eine positive JS-sichere ganze Zahl sein; die Epoch gehört
zu genau diesem gesendeten Frame, auch wenn der native Controller inzwischen
eine neue Epoch hat. Identische ACK-Wiederholungen sind wirkungslos zulässig;
andere Sequenzen/Epochen erteilen keine Sendefreigabe. Es gibt kein ACK des ACK.
Erst danach wird wieder ein aktueller Zustand gebildet; es wird keine Folge
historischer Zustände zum Nachholen gespeichert. Antworten auf ausdrückliche
Anfragen sind davon getrennt.

Das Zustands-ACK ist bereits vor READY und für den Reload-/Mismatchhinweis
zulässig. Es erneuert weder Owner noch Heartbeat oder native Eingabefrist und
führt keinen Maschinenbefehl aus. Die P4-Firmware verlangt jetzt READY10;
ein alter UI9-Tab verliert seine Bedienbindung und erhält den vorhandenen
Reloadhinweis. Dieser darf einmal einen unbestätigten Bootstrapzustand
überholen. Die aktuelle Browserdatei unterstützt bekannte UI5…12-Server weiter,
sendet ACKs aber ausschließlich für ausdrücklich bekannte UI8/9/10-Zustände;
eine unbekannte Future11 wird nicht bestätigt. Frische, absolute Sendefrist,
Owner-/Epochbindung und native Bewegungsprüfungen bleiben unverändert.
Ein realer nativer Fehler hat in der Diagnose Vorrang vor dem Reloadtext.
Das UI-Mismatch und die Bedienungssperre bleiben dabei ausdrücklich gesetzt;
die0.3.19-Geräteprüfung hat diesen Fall mit PHY-Link-down bestätigt.

</details>

GEN erzeugt NC im Browser über `/program-generator.js`. Die Live-Skizze ist
nominale2D-Form/Muster mit Positionen1…N, keine berechnete Werkzeugmittelpunkt-
bahn oder Fahrfreigabe. Erzeugen übergibt den Quelltext direkt an CODE; dort
führt der normale `program_compile`-Weg die verbindliche C-Interpreterprüfung
aus. Die allgemeine CODE-Zeichnung berechnet zusätzlich ein lokaler Browser-Worker
aus demselben `src/backend/programs.c`, nicht ein separater JS-G-Code-Interpreter.
Der P4 akzeptiert keinen
`program_generate`-RPC mehr und referenziert `native_program_request` nicht;
der bisherige C-Generator bleibt als unabhängiges Offlineorakel erhalten.

Bei gewähltem Werkzeug werden Tabellenkopie, wirksamer Ø und exakte Revision
für die Erzeugung eingefroren. Derselbe `compile_context` bleibt beim Transfer
und über Controller-Epochwechsel erhalten. Eine inzwischen geänderte Tabelle
wird nicht still an die alte Geometrie gebunden. CODE-Zeilenentwürfe bleiben
erhalten; verspätete Generatorergebnisse werden bei geänderter Erzeugungs-,
Verbindungs-, Epoch- oder Editorbindung verworfen. Die Skizze erzeugt keine
Backendanfrage, und GEN ersetzt keinen nativen Compiler oder RT-Planer.

Die lokale Vorschauanfrage erhält die exakte Quelle, den Compilekontext und
die vom ESP mitgelieferte vollständige Werkzeug-/Profilkopie. Der WASM-Wrapper
vergleicht den berechneten64-stelligen Dokument-Key mit dem nativen Key.
Nur passende Ergebnisse ergänzen Zeichnungssegmente, Werkzeugbreiten und echte
Quell-/Instruction-Zuordnungen. Native Bounds, Bewegungszahlen, Key und
Laufsteuerung bleiben maßgeblich. Änderungen an Quelle, Werkzeugkontext,
Verbindung oder Epoch verwerfen alte Worker-Ergebnisse; Fehler oder fehlendes
WASM führen zu einer ehrlichen Anzeige ohne Bahnzeichnung.

Der Browserbuild verwendet Emscripten7.0.0, unmodifiziertes cJSON und portable
Mbed-TLS-SHA256. Loader und WASM liegen ausschließlich unter
`build/browser-preview`, zusammen mit einem Manifest tatsächlicher Input- und
Artefakthashes. Lizenztexte sind im Loader enthalten; keine Laufzeit-CDNs.
Das Zeichnungsbudget ist ausschließlich für WASM auf131072 begrenzt; der
native Standardwert bleibt20000 beziehungsweise8192 bei großen Quellen.
Die gespeicherte Kugel ergibt lokal78370 Zeichnungssegmente für7948Bewegungen
mit identischem Key. Das ist ein Host-/WASM-Paritätsbefund, kein Gerätetiming
und keine Änderung der analytischen Bahn oder nativen RT-Limits.

HLP und PAR verwenden dieselbe Listen-/Detailnavigation mit kantigen PipNC-
Randmarkierungen. HLP enthält ausschließlich33 Befehlsreferenzen in sechs Themen;
rechts stehen die zugehörigen Befehle mit kurzer Erklärung und Codebeispiel.
Der lange Introtext und wiederholte Beispielüberschriften entfallen. PAR zeigt
links Parametergruppen, rechts deren Felder. Inhalte sitzen beidseitig innerhalb
der Randmarkierungen. Auf schmalen Displays wird zwischen Liste und Detail mit
„Zurück“ gewechselt. Ein PAR-Bereichswechsel versteckt nur bestehende Felder;
er lädt oder speichert nichts und erhält ungespeicherte Eingaben. Revision,
Read-only-Schema und Bedienfreigaben bleiben unabhängig von der Navigation.

| Seite | Zusatz zur gemeinsamen Basis |
| --- | --- |
| MAN, TOUCH, GEN, HLP | keiner; GEN erzeugt NC lokal |
| POS | gespeicherte A–F-Werte und ausführliche native Grenzbestätigung |
| CODE | Positions-/Block-/Zeit-/Streamingdetails des gebundenen Laufs |
| TOOLS | Inhalte weiter separat über `tools_read`/`tools_save` |
| PAR | kleiner Änderungshinweis; ganzer Parametersatz beim Öffnen und nach Änderung über `settings_read` |
| CAT | tatsächliche Busidentität, Adapterstatuskopf, AL/WKC, rohe PDO-Ein-/Ausgangswerte und bestätigte Startup-SDOs; ab0.3.16 EtherCAT-Empfangsphasen als `ethercat.receive_timing` |
| CORE | berechnete Zähler-/mm-/Reglerwerte, konfigurierte Skalen/Rampen/Toleranzen, Planer-/GUI-Diagnose, CPU1-Gesamtzyklus mit aggregiertem Buszeitanteil und aktive GUI-Verbindungen |

Für0.3.12 ist `core.connections` ausschließlich Bestandteil einer passend
bestellten CORE-Antwort. Andere Seiten erhalten diese Liste nicht in ihrer
gemeinsamen Basis. Eine Zeile entspricht einer aktiven WebSocket-Verbindung,
höchstens vier; schließende Verbindungen werden ausgeblendet. Mehrere Tabs
oder Fenster können dieselbe IP haben. Die Liste wird nur aus angenommenen
Sitzungen aufgebaut, ohne LAN-Discovery oder Reverse-DNS. `null` bedeutet
unbekannt/nicht verfügbar; `[]` ist ein tatsächlich leerer Verbindungssnapshot.

| Verbindungsfeld | Bedeutung |
| --- | --- |
| `id`, `generation` | Öffentliche, pro Verbindung stabile Kennung und Generation; neue Verbindungen bekommen innerhalb eines Boots monoton neue IDs. Keine Bedienkennung. |
| `ip`, `user_agent` | Tatsächliche IPv4-/IPv6-Gegenstelle oder `null`; Browserkennung aus dem Handshake, auf120Byte begrenzt und vom Client gemeldet. |
| `role`, `owns_control` | Rolle `observer`/`operator` getrennt von der aktuell nativ geprüften Bedienhoheit. „Bedienfenster“ allein ist keine Bedienfreigabe. |
| `ready`, `ui_version_mismatch`, `requested_ui_version` | Tatsächliche READY-/Versionslage; noch keine gemeldete UI-Version bleibt `null`. |
| `view` | Bestellte Datensicht. `none` heißt „Basis“ und wird unter anderem von MAN/TOUCH/GEN/HLP verwendet; daraus wird kein einzelner geöffneter Tab erfunden. |
| `last_heartbeat_age_ms` | Alter des empfangenen Heartbeats; daraus wird kein Maschinenauftrag abgeleitet. |
| `pending_state_seq`, `pending_state_age_ms`, `last_ack_seq`, `last_ack_age_ms` | Ausstehende beziehungsweise zuletzt bestätigte tatsächliche Zustandssequenz und deren Alter. Fehlende oder zeitlich unplausible Angaben sind `null`; gemessene0ms bleiben0. |

Die Verbindungsanzeige veröffentlicht keine Owner-/Abfrage-/Freigabetokens
oder Dateideskriptoren. Sie ist Diagnose und kann weder Bedienhoheit erteilen
noch eine native Lease verlängern. Der0.3.12-Geräteversuch bestätigte die
Hostliste, scheiterte aber mit drei tatsächlich UI8-bereiten Sitzungen an einer
256-ms-CORE-Lücke. Er erklärt den getrennten0.3.11-Beobachterabbruch nicht und
belegt keine alte GUI als Ursache. Auch0.3.13 scheiterte an der unveränderten
250-ms-Frischegrenze.0.3.14 lokalisierte seine Lücke vor die HTTP-Antwort;
0.3.15 bestand den danach getrennt geprüften180-s-Kombinationslauf mit1424
validierten CORE-Hostlisten und maximal232,329ms Zustandslücke. Das frühere
Fehlerprotokoll wird dadurch nicht nachträglich zu einem Pass.

Die rund2KiB Parameter werden nicht Feld für Feld als Delta repliziert und
nicht in jedem Liveframe wiederholt. Ungespeicherte Eingaben werden durch eine
Fremdänderung nicht ersetzt. Große Dateien und Compilerantworten bleiben auf
dem sitzungsgebundenen HTTP-Dateikanal; identische Parametermarker werden erst
nach erfolgreicher Zustandsübertragung als bekannt behandelt. Die GUI lädt
keinen großen G-Code allein wegen eines Epochwechsels auf einer versteckten
CODE-Seite neu zur Prüfung. Explizite Prüfaktionen und sichtbares CODE bleiben
an ihren aktuellen Kontext gebunden.

Bei einer noch ausstehenden passenden Seitenantwort oder Transportlücke bleiben
die letzten Zahlen und Zeichnungen dekorativ stehen. Nach100ms erscheint ein
kleiner mittiger Toast „Verbinde…“; passende Nutzdaten beenden ihn. Der normale
Zustandstakt löst diesen Toast nicht aus. Frische-/Epoch-/Owner-/REF- und
Gestenprüfungen verwenden ausschließlich die aktuelle Basis. Ein echter neuer
Snapshot mit fehlendem Bezug oder null-Position bleibt ungültig und wird nicht
mit alten Messwerten aufgefüllt. Es gibt keine historische Zustandsqueue zum
Nachfahren.

Die Oberfläche übernimmt aktuelle Positionen und Laufdaten aus dem Controller.
Quellstand, Laufkennung, Epoch und Werkzeugkontext werden gebunden. Ein
ungewisser Transportausgang bei Start/Fortsetzen beendet die Bedienverbindung
ohne Wiederholungsversuch; alte Antworten werden verworfen.
Owner-/Frische-/ACK-Prüfungen und die nativen Bewegungsgrenzen bleiben wirksam.
CAT zeigt sechs Teilnehmer. Implementierungs- und Assetdetails:
[README-assets.md](../tools/esp32-p4/README-assets.md).

Ab 0.2.17 verlangen normale GUI, WebSocket und GUI-Dateikanal keinen
HTTP-Basic-Login. Die unbeauftragte zusätzliche Browser-Anmeldung entfällt.
`/?observe=1` bleibt ausdrücklich nur Anzeige. Bedienübernahme, aktuelle
Socket-/Epoch-/Owner-/Frischeprüfungen bleiben unverändert. Privilegierte
Wartungs-/Firmware-REST-APIs behalten den privaten Adminschlüssel; die normalen
GUI-Aktionen laufen über ihre bestehende Bedienverbindung. Keine Zugangsdaten
in Statusantworten, Assets oder Repository.

UI10 trennt die Transportverbindung vom Maschinenzustand: Ein gestoppter Bus
ist kein Offline-Transport. `controller.runtime_mode` benennt den tatsächlichen
Laufzeitmodus; `can_control` folgt der echten nativen Bedienbindung.
`control_available` bietet die Übernahme nur für eine aktuelle, bereite und
nicht beobachtende Sitzung nach Bootprüfung in IDLE/RUNNING/FAULT ohne Owner
an. Start, Konfiguration, Shadow, Benchmark und eine noch laufende Speicherung
oder ausstehende Neubindung sperren die Übernahme. Wartungsbedienung bei
gestopptem oder fehlerhaftem Bus erteilt keine Bewegungsfreigabe.
`controller.motion_ready` verlangt aktuelle OP-/Reglerdaten, gültige
Motionkonfiguration, Fehlerfreiheit und exakt bestätigte
Grenzrevision ohne offene Übernahme. REF, Owner und ein vorbereiteter Job
sind keine Voraussetzungen dieses Merkmals; ihre eigenen Auftragsprüfungen
bleiben bestehen. Reale Fehler haben Vorrang; BOOTCHECK/RECOVERING und andere
laufende Übergänge bleiben getrennt vom bestätigten Buszustand.
Fehlende PDOs werden nicht als gestoppter NC-Ablauf umgedeutet. PAR-Reads warten auf den passenden frischen Seitenzusatz (`readReady`).

Der globale Kopf konzentriert sich auf Projektkennung, Verbindungs-/Ownerstatus
und die konkrete aktuelle Ursache. CORE nutzt die gemeinsamen Bereichsköpfe;
CAT, POS, MAN und GEN wiederholen keine langen allgemeinen Status-/Hinweisblöcke.
Die zugrunde liegenden frischen Safety-, REF- und Bedienfelder bleiben erhalten.

In CAT erscheint nur für den ESP eine kleine Wartungssektion:
**EtherCAT starten**, **Echtzeitprüfung · Ausgänge aus**, **EtherCAT stoppen**.
PAR bleibt ausschließlich für Parameter. Die Wartungssektion liest ihren
tatsächlichen Status aus dem bestellten CAT-Zusatz und den nativen
`controller.permissions`; sie hat keinen zweiten Status-Poll und startet nie
selbst eine Aktion. Start/Prüfung verlangen geschlossenen Master,
Nullausgänge und die jeweiligen Konfigurations-/Bedienfreigaben. Die vor dem
ersten Buszyklus noch ausstehende Grenzbestätigung blockiert diesen Nullstart
nicht; normale Bewegungen bleiben bis zur nativen Bestätigung gesperrt. Nach
neuer Controller-Epoch ist eine frische Bedienübernahme erforderlich.
Firmware-Uploads gehören nicht zu dieser Wartungssektion. Ein alter Nur-Anzeige-
Hinweis bleibt nach tatsächlicher Bedienübernahme nicht stehen. Die
Echtzeitprüfung ist eine separat angeforderte Wartungsdiagnose.

Seit0.3.27 startet der normale EtherCAT-Dienst direkt nach bestätigter
Initialisierung und gegebenenfalls OTA-Bestätigung. Die Initialisierung wartet
auf den Echtzeit-Worker und dessen Ethernet- und Timerzustand. Eine virtuelle
Fahrt und eine feste Wartezeit gehören nicht zum normalen Start. Die aktuelle
Klemmenkonfiguration, der Watchdog und der OP-Prozessdatenverkehr werden am
Bus geprüft. Ein echter Ausfall kann einen begrenzten Wiederanlauf auslösen.
Ein ausdrücklicher Masterstop sperrt diesen Wiederanlauf. Automatischer Start
und Wiederanlauf übernehmen weder Bezug noch Bedienhoheit oder Bewegungsauftrag.

In0.3.20…0.3.26 lief bei fehlendem Prüfergebnis zuerst eine virtuelle Fahrt am
Bus. Darauf folgte eine zweite EtherCAT-Initialisierung, die Alive kurz löschte.
Der historische Test mit0.3.20 dokumentiert diesen früheren Ablauf.

## Feste Hardware

Waveshare **ESP32-P4-Module-DEV-KIT**, SKU30560,16MB Flash und32MB PSRAM.
Nicht mit dem anderen WIFI6-POE-ETH-Board verwechseln.
[Hersteller](https://docs.waveshare.com/ESP32-P4-Module-DEV-KIT),
[Schaltplan](https://files.waveshare.com/wiki/ESP32-P4-Module-DEV-KIT/ESP32-P4-Module-DEV-KIT.pdf).

| IP101GRI / RMII | P4-GPIO |
| --- | ---: |
| MDC / MDIO |31 /52 |
| PHY-Reset / PHY-Adresse |51 /1 |
| TX_EN / TXD0 / TXD1 |49 /34 /35 |
| CRS_DV / RXD0 / RXD1 |28 /29 /30 |
| REF_CLK, extern50MHz vom PHY |50 |

`EMAC_CLK_EXT_IN`: Der PHY hat seinen eigenen25-MHz-Quarz und liefert den
50-MHz-Takt. Kein P4-Clock-Out. Die RJ45-Schnittstelle ist nur Raw-EtherCAT,
ohne DHCP/IP-Stack. Nur100Mbit/s Full Duplex gilt als gültiger Link.

Der C6 stellt das WLAN bereit. SDIO4Bit wird explizit auf CLK18/CMD19/D0…D3
14…17/Reset54 und zunächst20MHz eingestellt. Diese Belegung folgt dem
unveränderten Waveshare-Beispiel und Espressifs P4/C6-Default, nicht einem
vollständigen veröffentlichten Modul-Innenschaltplan. Bootlog am Exemplar prüfen.

| SOEM-Nummer | Teilnehmer | Output / Input |
| --- | --- | --- |
|1 | EK1100 |0 /0 Byte |
|2 | EL1018 |0 /1 Byte |
|3 | EL2008 |1 /0 Byte |
|4 /5 /6 | EL7041 X/Y/Z | je8 /8 Byte |

Das Prozessabbild umfasst 25 Ausgangs- und 25 Eingangsbytes. Der Prozess-WKC
beträgt 12, der WKC der AL-Broadcastabfrage 6. An der EL1018 sind DI1
(Abschaltzweig OK) und DI2 (Maschine eingeschaltet) aktiv high. SOEM zählt die
Teilnehmer ab 1 und prüft die Antriebs-PDOs über `slave.outputs/inputs`.
[Eingänge zum CORE](ESP32-P4-CORE.md#eingänge-zum-core)

Pro Drive: Outputs ENC-Control16/SetCounter16/STM-Control16/Velocity16;
Inputs ENC-Status16/Counter16/Latch16/STM-Status16. Input1 ist Ref, aktiv high.
Startup übernimmt standardmäßig200 Vollschritte/U,4200/2100mA und48000mV aus
`Machine.ini`, dazu fest VelocityRange1, internen Zähler und normale aktive-high
Eingänge. Es gibt keinen konfigurierbaren Mikroschritt-SDO in diesem Startup;
`0x8012:08=1` ist die VelocityRange. Die Nullausgangs-Inbetriebnahme schreibt alle Ausgänge0. Im Reglerbetrieb
bleiben Encoder-Control/SetCounter immer0; Enable/HOLD, Geschwindigkeit und
DO1/DO2 werden ausschließlich vom CPU1-Regler mit Sequenz und Ablaufzeit
freigegeben. Reset erfolgt nur ausdrücklich bei Enable/Tempo/DO0.
[PDO-Beschreibung](https://infosys.beckhoff.com/content/1033/el70x1/2327891467.html).

## Zwei Haupttasks

| Bereich | Ort | Aufgabe |
| --- | --- | --- |
| EtherCAT | P4-Core1, Priorität20 | Einziger SOEM-Besitzer, GPTimer1ms, feste PDOs, begrenzter Empfang |
| Ethernet-RX | P4-Core1, Priorität23 | Kurzer Empfang, begrenzte16-Frame-Queue; kann den pollenden Master verdrängen |
| Webserver | P4-Core0, Priorität4 | Statuskopien, ausdrückliche Befehle, Firmwareupdate nur bei Stillstand |
| GUI-Anstoßtask | P4-Core0, seit0.3.13 Priorität4 | Alle25ms begrenzt HTTPD-Arbeit für einen neuen Zustand anstoßen; kein nativer Bahn-Producer |
| Bulkantwort-Worker | P4-Core0, Priorität3 | Dateikanal-/RPC-Arbeit außerhalb des WebSocket-Kontrollkanals; seit0.3.14 begrenzte GUI-RPC-Sendebursts, seit0.3.15 zusätzlich kooperative Dateileseblöcke |
| Compiler / Producer | P4-Core0 | Analytische Gesamtprüfung, begrenzter Vorlauf und Nachschub; zeitbudgetierte Kooperation unterhalb der GUI-Priorität |
| Rechentest | P4-Core0, Priorität3 | Nur bei vollständig gestopptem Master; kein Hardwarezugriff |
| WLAN / lwIP | C6-Funk + P4-Core0 | Hosted-SDIO/RPC-Tasks mit unveränderter Priorität23; eigener IP-Pfad, keine Brücke zum EtherCAT-Port |

Ab0.3.9 werden die ESP-Hosted-Tasks über die exportierte OS-Adaptertabelle von Anfang
an aufCPU0 erzeugt; auch lwIP ist ausdrücklich aufCPU0 gebunden. Prioritäten
und Stackgrößen bleiben erhalten. Der kleine App-Adapter verwendet den
ursprünglichen TaskHandle-Wrapper-/Cancel-Vertrag. Sein früher Konstruktor setzt
nur den Callback, bevor der normale Hosted-Konstruktor seine Tasks startet.
Es werden keine verwalteten SDK-Dateien gepatcht. ESP-IDF5.5.4,
Hosted2.12.11, drei konkrete ABI-/Startup-Quellhashes, Mempool-Layout und die
unterstützte Stackkonfiguration sind Buildbedingungen; ein abweichender Stand
muss neu geprüft werden. Jeder gestartete Hosted-Task protokolliert seinen
wirklichen Kern. Routine-Status enthält nur Bootzähler; `/api/hosted-tasks`
liefert ausdrücklich angeforderte, begrenzte Taskdetails.
Der0.3.9-Bootnachweis bestätigt dies für die vier SDIO- und zwei RPC-Tasks.
Die gemeinsame Cache-Synchronisierung und Heap-/DMA-Ressourcen beider Kerne
werden durch die Taskbindung nicht getrennt. Sie beweist weder eine bestimmte
Empfangslatenz noch die Ursache des0.3.7-Ausreißers.700µs Empfangsbudget und
1ms Gesamtguard bleiben unverändert. Der bestandene0.3.11-Nullausgangs-/CAT-
Teillauf und die fehlerfreien RT-Zyklen vor dem0.3.12-Abbruch ersetzen keinen
vollständigen GUI-/Buslastnachweis. Auch0.3.13 überschritt trotz korrigierter
GUI-Priorität die250-ms-Frischegrenze.0.3.14 belegte seine Lücke bereits vor
der HTTP-Ausgabe.0.3.15 bestand den anschließenden180-s-Kombinationslauf;
die kooperative Dateiaufteilung verändert keinen Task oder Rechenschritt aufCPU1.
Der bestandene Versionslauf ist kein allgemeiner Echtzeit-/Dauerlastbeweis.

Die Befehlsqueue hat einen Eintrag; Modusprüfungen verhindern aufgestaute
START-/Update-/Benchmarkfolgen. Zustände werden kopiert, nicht vom HTTP-Task
aus SOEM gelesen. Kein HTTP, JSON oder Dateizugriff im Masterzyklus.
Der IDF-Ethernettreiber allokiert RX-Puffer pro Frame; diese werden nach Kopie
immer freigegeben. Deshalb wird keine vollständig allokationsfreie Netzwerkschicht
behauptet. Der eigentliche Motionkern arbeitet allokationsfrei.

Send/Receive und AL-Abfrage teilen700µs Empfangsbudget. Ausgelassener voller
1-ms-Termin, WKC-Abweichung, Link-/Drivefehler, unerwarteter Zählersprung oder
ungültige/veraltete Reglerausgabe führen zur bleibenden Störung und SAFEOP-Anforderung.
Nach STOP oder Fehler gibt es kein automatisches ACK, Reconfigure, Neustarten
oder erneutes OP. Der ab0.3.17 einmalige Nullstart eines frischen gesunden Boots
ist davon getrennt; weitere Starts verlangen eine ausdrückliche Aktion.
100ms ESC-/SM-Watchdogs
werden konfiguriert und rückgelesen. Das ist kein elektrischer Wirkungsnachweis.

Die feste LRW-Abfrage und AL-Broadcastabfrage verwenden vorbereitete
Telegrammvorlagen. Pro Zyklus werden nur Index, Prozessdaten und WKC befüllt;
die Empfangszuordnung mit frischem NIC-Cookie bleibt unverändert. Die Vorlage
wird erst nach qualifiziertem OP aktiviert und verlangt exakt die feste
25/25-Byte-/Sechsteilnehmerkonfiguration. Startup, CoE, Recovery und STOP behalten
den bewährten SOEM-Pfad. Keine Heapallokation oder ungeprüfte Union-Aliase im
Vorlagenpfad; laufende Indizes werden vor dem Wechsel in Fehler-/STOP-Pfade
freigegeben.700µs gemeinsamer Empfangstermin und1ms Gesamtguard bleiben gleich.

`master.receive_timing` hält den letzten OP-Zyklus mit getrennten LRW-/AL-
Sende- und Wartezeiten, deren Maxima seit Businitialisierung und rohem AL-WKC.
Eine Stage-Maske kennzeichnet wirklich erhobene Werte; ungültig wird nicht als0
interpretiert. `pre_fault_us` wird vor SAFEOP/Fehlerbereinigung gesichert.
Die bisherige Bus-/Gesamtzyklusmessung kann bei einem Fehler auch dessen
Abschaltung enthalten und ist dann keine reine normale Empfangslatenz.
Ab0.3.16 zeigt CAT diese Empfangsphasen als ausschließlich mit bestelltem CAT-
Zusatz übertragenes `ethercat.receive_timing`. Es sind Laufzeiten inklusive
Treiber-/Schedulerwartezeit und keine bloßen Drahtlaufzeiten. Die Master-/
Rawstatus-POD `master.receive_timing` bleibt bestehen. CORE zeigt weiterhin die
aggregierte Buszeit als Anteil des CPU1-Gesamtzyklus; die einzelnen EtherCAT-
Phasen und der Adapterstatuskopf gehören nach CAT.

## Inkremente und einfache Rechenwege

Der implementierte Controller führt Maschinenposition, Referenzursprung,
Werkstückoffset, Grenzen und absolute Einzelziele als Ganzzahl-Inkremente.
Analytische NC-Geometrie, Bahnprofil und Korrekturberechnung verwenden weiterhin
den portierten Gleitkommakern; ein vollständig ganzzahliger Bahnplaner wird
nicht behauptet. Der16-Bit-PDO-Zähler wird über
Überläufe zu64Bit erweitert. Bei200×64/10 entstehen1280Inkremente/mm,
also0,78125µm je Zählerschritt. Dies ist ohne Encoder eine interne
Schrittrückmeldung, keine unabhängige mechanische Messung.
[Beckhoff-Skalierung](https://infosys.beckhoff.com/content/1033/el70x1/11520625547.html).

Bruchteilsreste bleiben nur dort erhalten, wo sie entstehen: insbesondere
Geschwindigkeit×Zykluszeit.1mm/s entspricht1,28Counts pro1ms; jedesmaliges
Runden auf1 wäre ein dauerhafter Geschwindigkeitsfehler. Ganze absolute Ziele
einmal quantisieren, Differenzen bilden und den Rest weiterführen. Gespeicherte
Werte nicht wiederholt mm→Counts→mm wandeln. Eine spätere Eingabe muss den
tatsächlich übernommenen Inkrementwert zeigen; Grenzen dürfen beim Quantisieren
nicht stillschweigend nach außen wachsen.

Marlin und grblHAL wurden auf konkrete Quellstände geprüft. Beide kombinieren
Integer-Schrittpositionen und Bresenham-/Restzähler mit Gleitkomma-Geometrie
und Geschwindigkeitsplanung; insbesondere sind nicht alle Workspaceoffsets
schon Integer. Übernommen wird das Prinzip der einmaligen absoluten
Zielumrechnung, keine ungeprüfte Behauptung eines komplett festen Zahlenformats.

- Marlin `dcbc93672a15aab33a7e1e71314b01324f784284`:
  [Zielumrechnung](https://github.com/MarlinFirmware/Marlin/blob/dcbc93672a15aab33a7e1e71314b01324f784284/Marlin/src/module/planner.cpp#L2848-L2866),
  [Bresenham](https://github.com/MarlinFirmware/Marlin/blob/dcbc93672a15aab33a7e1e71314b01324f784284/Marlin/src/module/stepper.cpp#L2078-L2085).
- grblHAL `23bf87570365a8daa33a735a98d42808a3266dbb`:
  [Zielumrechnung](https://github.com/grblHAL/core/blob/23bf87570365a8daa33a735a98d42808a3266dbb/planner.c#L405-L442),
  [Restzeit/Steps](https://github.com/grblHAL/core/blob/23bf87570365a8daa33a735a98d42808a3266dbb/stepper.c#L1346-L1379).

Beide erzeugen STEP-Pulse direkt. Unsere EL7041 bekommen dagegen eine
Geschwindigkeit und liefern Counts zurück. Der gemeinsame XYZ-Bahnfortschritt,
Rampen und Positionskorrektur bleiben unsere Aufgabe. Es wurde kein
Marlin-/grblHAL-Quellcode kopiert.

## Versionen und Speicher

| Teil | Festgelegter Stand |
| --- | --- |
| ESP-IDF |5.5.4, Commit `735507283d5b2f9fb363a1901172dbd9e847945d` |
| esp_wifi_remote |1.6.3 |
| esp_hosted-Host / optionaler C6-Recoverybuild |2.12.11 |
| SOEM |1.4.0, Commit `abbf0d42e38d6cfbaa4c1e9e8e07ace651c386fd` |
| Flashwerkzeug | esptool4.13.0 |

Transitive Abhängigkeiten sind in `src/firmware/dependencies.lock` fixiert.
SOEM1.4 hat GPLv2 mit Link-Ausnahme; Lizenz im Firmwarepaket. Eine neuere
SOEM-Hauptversion ist nicht stillschweigend austauschbar. Vor einer späteren
Quellübernahme aus anderen Firmwareprojekten Lizenzpflichten prüfen.

Der echte RV32-Compiler ergibt für den unveränderten historischen Vergleichskern:
TrajectoryState9.568.752B, Events262.256B, MotionAxis256B, Homing360B,
PATH776B. Der Live-Programmweg reserviert diese große Trajektorientabelle
nicht mehr: sein rollierender Kern belegt227880B auf RV32, daneben liegt die
262256B-Ereignistabelle sowie die begrenzte analytische IR und Quelle. Diese
Puffergrößen sind kein gesamter Speicherhöchststand. Der8-Byte-ausgerichtete
Kern wird ausdrücklich passend allokiert; das SDK garantiert bei normalem
malloc/calloc nur4Byte. Fehlgeschlagene Vorbereitung bleibt ein sichtbarer
Fehler, kein Wechsel auf einen anderen Planer.
`double` wird auf dem P4 in Software gerechnet. Der Test meldet deshalb
Maximal-/Mittel-/RMS-Zeit sowie Aufrufe ab1ms; mathematisch bestanden bedeutet
nicht echtzeitgeeignet.

## Bauen und Erstinstallation

```sh
bash tools/esp32-p4/setup.sh
bash tools/esp32-p4/build.sh all
```

Toolchain und Fremdquellen bleiben unter `.local/`, Ergebnisse unter `build/`.
Der P4 hat zwei inkompatible Siliziumfamilien. Deshalb gibt es ausdrücklich
`legacy` für Revision0…1.99 mit360MHz und `rev3` für3.0…3.99 mit400MHz.
Keine unbestätigte360→400MHz-Übertaktung alter Chips. Das vorhandene Board wurde beim Erstflash als Revision3.2 mit16MB Flash
und32MB PSRAM ausgelesen; es benötigt das Paket `rev3`.

P4 an der Buchse **USB TO UART** (CH343P) anschließen. Nicht mit der anderen
USB-/Host-Buchse oder dem separaten C6-UART verwechseln. Automatischer
Bootmodus über DTR/RTS; falls nötig BOOT halten, RESET kurz drücken, BOOT lösen.

Der Pi5 kann als reiner USB-Flashrechner dienen. Paket in einen eigenen
ESP32-P4-Ordner kopieren; keine PipNC-Dateien oder Dienste ändern:

```sh
python3 -m venv .venv-flash
. .venv-flash/bin/activate
python -m pip install -r requirements-flash.txt
python -m serial.tools.list_ports -v
python flash.py --bundle . --verify-only
python flash.py --bundle . --port /dev/serial/by-id/DER-P4
```

Port immer ausdrücklich wählen. Ohne `--port` wird nichts geflasht.
Images werden vor dem Zugriff auf Größe, Adressen, ESP-Chip, echte
Siliziumrevision, Projektkennung, internen Checksum und SHA256 geprüft.
Keine Force-, Gesamt-Erase-, eFuse- oder GPIO-Operation. Bestehendes NVS
wird nicht automatisch gelöscht. P4-Pakete sind niemals C6-Pakete.

Vor dem USB-Zugriff lassen sich Port und Belegung ohne Öffnen des Geräts prüfen:

```sh
ls -l /dev/serial/by-id/
udevadm info --query=property --name /dev/serial/by-id/DER-P4
id
```

Der ausgewählte Port muss zum P4-USB-UART gehören und darf nicht gleichzeitig
von einem seriellen Monitor benutzt werden. Benötigt werden die gepinnte
esptool-Version und Les-/Schreibrechte am tatsächlichen Gerät; keinen Treiber,
keine Gruppenrechte und keine Dienste vorsorglich verändern. Eine anschließende
esptool-Chip-/Flashabfrage liest den Flash, verbindet sich aber mit dem ROM und
kann über DTR/RTS das Board neu starten. Sie ist keine passive Statusbeobachtung.
Die passende Imagevariante richtet sich nach der tatsächlichen Chiprevision;
bei einer Inkompatibilität abbrechen, niemals `--force` verwenden.

Der C6 braucht passende Hosted-Firmware. Die vorinstallierte Fassung des
vorhandenen Exemplars wurde im Betrieb als kompatibel bestätigt und nicht ersetzt.
Bei einem anderen, inkompatiblen Exemplar folgt ein eigener C6-Abgleich;
die P4-USB-UART-Buchse flasht den C6 nicht direkt. Sein separater Header
erfordert einen geeigneten3,3-V-UART-Weg oder eine funktionierende Hosted-
Updateverbindung. Erst das tatsächliche Exemplar entscheidet, ob dies nötig ist.

Die passende optionale C6-Recovery-Firmware ist ebenfalls gebaut:
`build/ESP32-C6-hosted-release/`, Projekt `network_adapter`, Hosted2.12.11,
SDIO/WLAN und ohne Bluetooth. Reproduzierbarer Build:
`bash tools/esp32-p4/build-c6.sh`. Der Helfer arbeitet nur mit einer lokalen
Kopie der unveränderten Vendorquellen und führt keinen Flashvorgang aus.
Dieses Paket ist ausdrücklich kein P4-OTA-Image; es wird nicht vorsorglich
über eine möglicherweise bereits passende C6-Firmware geschrieben.

## Getrennte Konfiguration und Nutzdaten auf SD

`Network.ini` enthält WLAN und Admin-Schlüssel; `Machine.ini` enthält die
gemeinsamen Startupwerte der drei EL7041 und Achsparameter. `POS.ini` enthält
Nullpunkte und zusätzliche Bediengrenzen. Die Vorlagen
[`Network.example.ini`](../src/firmware/Network.example.ini) und
[`Machine.example.ini`](../src/firmware/Machine.example.ini) und
[`POS.example.ini`](../src/firmware/POS.example.ini) enthalten keine
Zugangsdaten. Die absichtlich ungültige Admin-Schlüsselmarkierung vor Verwendung
durch48 private kleine Hexzeichen ersetzen. Ausgefüllte Dateien und daraus
erzeugte Speicherabbilder bleiben außerhalb von Git und normalen Firmwarepaketen.

Beim Boot wird zuerst die SD-Karte eingebunden: Slot0,4Bit,aktuell5MHz,
CLK43/CMD44/D0…D3=39…42, LDO4 und Kartenversorgung über GPIO45low. Der C6
verwendet den getrennten SDMMC-Slot1. Die drei INI-Dateien liegen unmittelbar im
Wurzelverzeichnis der Karte. Die Firmware formatiert keine Karte und bietet in
diesem Dateipfad ausschließlich die ausdrücklich gewählten Lese-/Schreibaktionen.
Beim früheren20-MHz-Betrieb traten nach Schreibzugriffen SD-Fehler0x109/0x107
auf. Mit5MHz wurden die sieben NC-Beispiele einschließlich der vollständigen
484618-Byte-Kugeldatei gespeichert und exakt rückgelesen. Das ist ein Dateinachweis auf dem
vorhandenen Datenträger, keine allgemeine Langzeitqualifikation der SD-Schnittstelle.

Ist die SD nicht einbindbar, wird die bereits vorhandene SPIFFS-Partition
`reserved` verwendet: Offset `0xc20000`, Größe `0x3e0000`, Ende `0x1000000`.
Sie folgt den beiden6-MiB-OTA-Slots und benötigt keine Partitionsänderung. Alle Konfigurationsdateien kommen immer vom selben ausgewählten Datenträger. Eine eingebundene SD
mit fehlender oder fehlerhafter Datei löst keinen Rückfall auf andere Werte aus.
Eine ungültige Netzwerkdatei blockiert die Netzwerkkonfiguration; eine ungültige
Maschinendatei blockiert den EtherCAT-Start, während gültiges WLAN zur Diagnose
weiter nutzbar bleibt. Quelle und Fehler dürfen angezeigt werden, Dateiinhalte
oder Zugangsdaten nicht.

Jede Datei ist auf4096Byte begrenzt. Der Parser prüft Abschnitts-/Schlüsselnamen,
doppelte Einträge, Wertebereiche und eingebettete NUL-Zeichen. Unterstützt sind
UTF-8, LF/CRLF und eine anfängliche UTF-8-BOM. Nur ganze Kommentarzeilen mit
`#` oder `;` sind Kommentare; Backslashes bleiben wörtlich. Führende/abschließende
Leerzeichen in Werten benötigen doppelte Anführungszeichen, ein eingebettetes
Anführungszeichen wird verdoppelt.

Für eine vorhandene `Network.ini` gelten die Abschnitte `[wifi]` mit `mode`,
`ssid`, `password`, `[web]` mit `admin_key` und verpflichtend `[network]` mit
`hostname`. Auch der Hostname kommt dann ausschließlich aus der Datei;
`pipnc` ist der ausdrücklich eingetragene Beispielwert.
Die aktuelle Einrichtung verwendet `mode=station`; die SSID bleibt unverändert
aus der Datei und muss auch bei gewähltem AP-Modus ausdrücklich nichtleer sein.
In einer vorhandenen Datei werden weder SSID noch Hostname ergänzt. Ein
nichtleeres Passwort ist8…63Byte oder64Hexzeichen, der
Admin-Schlüssel48kleine Hexzeichen. Keine Firmware-Zugangsdaten, keine
Generierung oder Speicherung dieser Schlüssel in NVS und keine Ausgabe im
Bootprotokoll. Die WLAN-Konfiguration wird nur im RAM angewendet. NVS kann für
SDK-interne Aufgaben initialisiert bleiben; dies ist kein Zugangsdatenarchiv.

Unter **Parameter → Netzwerk** lassen sich Hostname, Modus und SSID in
der normalen GUI-Sitzung laden und bearbeiten. Die Bewegungsfreigabe
„Bedienen“ und der Admin-Schlüssel sind dafür nicht erforderlich.
Das WLAN-Passwort bleibt beim Speichern erhalten, bis es ausdrücklich
ersetzt oder geleert wird. Der Dateidienst speichert auf SD und meldet,
ob die Übernahme beim Neustart noch aussteht. Die GUI nutzt `network_read`
und `network_save` im sitzungsgebundenen GUI-Kanal. Die technische
Wartungsschnittstelle bleibt mit dem Admin-Schlüssel geschützt.
`GET /api/network` liefert die sichtbaren Felder und die Revision.
`POST /api/network` erwartet
dieselbe Revision und ersetzt die Einstellungen. Der authentifizierte
`POST /api/network/restart` ohne Body übernimmt eine gespeicherte
Änderung bei vollständig geschlossenem Master durch Neustart.
Bei unvollständiger Sicherungsbereinigung bleiben die beobachteten
`Network.tmp`- und `Network.bak`-Dateien für die Wartung auf SD.

Ausdrücklich erlaubte Ausnahme: Fehlt `Network.ini`, startet ein offener
Diagnose-AP mit SSID und Hostname `pipnc`. Er hat keinen Admin-Schlüssel und
erlaubt ausschließlich Lesen; EtherCAT-Start, Benchmark, Update und andere
Bedienaufträge bleiben gesperrt. Eine vorhandene, aber fehlerhafte oder nicht
lesbare INI wird nicht als fehlend behandelt und löst diesen Ersatzmodus nicht
aus. Auch hierbei wird keine andere INI vom zweiten Datenträger nachgeladen.
Die Schreibberechtigung folgt dem vorhandenen Admin-Schlüssel. Ein ausdrücklich
konfigurierter AP mit Admin-Schlüssel kann dieselben Aufträge wie Stationbetrieb
annehmen; der EtherCAT-Start verlangt zusätzlich eine gültige `Machine.ini` und
die normalen Boot-/Busprüfungen. Der Ersatz-AP sagt nichts darüber aus, ob die
Maschinendatei auf dem ausgewählten Datenträger gültig ist.

`Machine.ini` enthält `[drive]` mit gemeinsamen Werten für alle drei Achsen:

| Schlüssel | Standard | Zulässiger Bereich |
| --- | ---: | --- |
| `run_current_ma` |4200 |1…4200mA |
| `hold_current_ma` |2100 |0…Run-Strom |
| `supply_voltage_mv` |48000 |8000…50000mV |
| `full_steps_per_rev` |200 | nur200 |

Fehlende Schlüssel übernehmen diese Standards; `[drive]` allein ist gültig.
Ein leerer oder fehlender Dateiinhalt ist ungültig. Auch bei gemischten
expliziten Werten und Standards muss Haltestrom≤Fahrstrom gelten. Ein gültiges
Laden gibt keinen Drive frei. `[drive]` allein reicht nur für Nullausgänge.
Bewegung verlangt zusätzlich vollständige ausdrückliche `[axis.X]`, `[axis.Y]`
und `[axis.Z]` mit Kalibrierung, Geschwindigkeiten, Rampen, Regler- und HOME-Werten.
Die Vorlage für die Achsparameter ist `src/firmware/Machine.example.ini`.

Der auf dem Exemplar nach Neustart bestätigte vollständige1319-Byte-Stand
enthält1280Counts/mm je Achse, Vmax100/100/30mm/s, Beschleunigung und Bremsung
je20mm/s², Maschinenbereiche X0…400/Y0…650/Z0…125mm und HOME-Reihenfolge
Z→Y→X mit Suchrichtungen Z+/Y−/X+. Gültig geladene Werte geben keine Achse frei
und stellen keinen Maschinenbezug wieder her.

In `POS.ini` kennzeichnen `[pos] version=1` und die Pflichtmaske `sections`
die exakt vorhandenen Abschnitte (Bit0 Workspace, Bit1…6 A…F). Dadurch kann ein
abgeschnittener Abschnitt nicht unbemerkt als leerer POS-Stand gelten.
`[position.A]` bis `[position.F]` speichern die gewünschten absoluten XYZ-Werte;
`[workspace]` bindet je Achse Nullpunkt/Min/Max sowie Box- und Z-Sperre.
0 bedeutet Maschine/keine zusätzliche Slotauswahl,1…6 bedeuten A…F.
Gespeicherte mm-Werte bleiben unverändert, Counts sind getrennt abgeleitet.
Grenzen werden nach innen quantisiert, ungültige Reihenfolgen oder nicht
darstellbare gleiche Grenzen werden abgelehnt. Die aktuelle Position darf
eine gültige absolute Grenze nicht verschieben.

Der vollständige administrative INI-Ersatz bleibt an den geschlossenen Master
gebunden. Der normale GUI-NC-Speicherpfad validiert dagegen zuerst auf CPU0
alle neuen Parameter, die unveränderten Drive-Startwerte sowie die vorhandenen
POS-Werte unter den neuen Skalen. Bei ruhigem bestätigtem HOLD/OFF, DO0,
aktueller Owner-/Epochbindung und ohne bereitgehaltenes/aktives Programm darf
er `Machine.ini` auf CPU0 persistieren, während EtherCAT OP bleibt. CPU1 prüft
am frischen Zyklusübergang erneut und übernimmt Reglerkonfiguration sowie
ganzzahlige Rohgeschwindigkeitsgrenzen ohne SDO, Busstop oder Neucommissioning.
Geschwindigkeit/Rampen bei unveränderter Geometrie erhalten Referenz, Encoder-
Phasenanker und Epoch. Koordinaten-/Kalibrierungsänderungen verwerfen REF und
Enable und wechseln die Epoch; alte Positionsdaten werden nicht mit der neuen
Skala ausgegeben. Feste Drive-Hardwarewerte ändern sich über diesen Pfad nicht.

STOP bleibt während des SD-Schreibens vorrangig. Die gebundene Reservation
sperrt neue Aufträge, Owner und Lifecycle-Aktionen bis zum SD-Unwind und einer
gegebenenfalls nötigen Neubindung. Veralteter Bezug, Übernahme- oder Speicherfehler
bleiben fail-closed; ein abgeschlossener Dateicommit wird nicht als native
Übernahme ausgegeben. Nur die Quittung der tatsächlich versandten eigenen
`settings_save`-Anfrage darf auf demselben Socket/mit derselben Anfragekennung
den eigenen Koordinaten-Epochwechsel überstehen. Das erlaubt keinen alten
Steuerbefehl, keinen alten Read und keinen Wiederholungswrite; neuere Entwürfe
bleiben erhalten. Dieser Vertrag ist offline geprüft, noch kein Gerätesave-Pass.

Reine POS-Änderungen dürfen bei frischem referenziertem XYZ-HOLD/DO0 ohne bereitgehaltenen
Plan gespeichert werden; erst CPU1 bestätigt die neue native Grenzrevision.
Speichern ist keine Fahrlease. STOP während eines SD-Schreibens startet nichts
wieder. Der FAT-Dateiersatz verwendet tmp/Backup und ist ausdrücklich nicht
gegen Stromverlust atomar; ein fehlender/ungültiger Stand wird nie automatisch
als gültiger Maschinenbezug behandelt.

Die neue `Machine.ini` beginnt mit `[machine] version=2` und verlangt eine
gültige separate `POS.ini`. Alte kombinierte Dateien werden vor dem Start der
Worker ausdrücklich migriert: POS schreiben und exakt prüfen, danach Machine
auf reine Maschinenparameter umstellen. Ein identischer Zwischenstand ist
prüfbar; widersprüchliche oder beschädigte Dateien werden abgelehnt. Eine
fehlende POS in Version2 setzt keine Werte zurück. Reine POS-Aktionen schreiben
nur POS, Parameterspeichern nur Machine; vorhandene POS-Eingaben bleiben erhalten.
Unterbrochene `POS.tmp`/`POS.bak`-Transaktionen müssen nach Prüfung manuell an der
SD geklärt werden; hierfür existiert noch keine Recovery-Schaltfläche.

Unter `/GCODE` liegen Programme bis512KiB. Unter `/Tools` liegt je Werkzeug
`T0001.json` … `T9999.json` mit Nummer, Name, Durchmesser und
Durchmesserkorrektur. `index.json` enthält nur Auswahl, Formatversion und
Revisionsbindung. Das GUI behält seinen bisherigen Werkzeugtabellen-Vertrag.
Ein unverändertes Speichern migriert eine alte `Tools.json`; die alte Datei
wird erst nach bestätigtem Commit und vollständigem Rücklesen entfernt.
Unveränderte Werkzeugwerte behalten ihre Revision und G41/G42-Dokumentschlüssel.
Neue und alte Bestände werden nie vermischt. Der Verzeichnistausch über
`Tools.tmp`/`Tools.bak` ist auf FAT ausdrücklich nicht stromausfallsicher atomar;
Artefakte verlangen die bestehende ausdrückliche Werkzeug-Recovery. Lange Dateinamen benötigen FAT-LFN, deshalb ist LFN_HEAP/255
fest konfiguriert. Alle Dateiarbeiten laufen seriell auf CPU0. Datei-/Tooländerungen
verlangen geschlossenen Master und keinen vorbereiteten/aktiven Lauf; Reads
und Compiler laufen außerhalb des1-ms-Masterzyklus. Die CPU0-Reaktionszeit unter großer Vorschau wurde mit0.2.8 am Board
geprüft: maximal171ms für Status und169ms für Bedienerneuerung, ohne Fehler
oder Watchdog-Meldungen; siehe Integrationsbeleg oben. Der davor beobachtete
0.2.2-Compiler-Watchdog und die späteren HTTP-Verzögerungen sind historische
Befunde, keine offenen0.2.8-Messergebnisse. WLAN-Modemschlaf ist für Stationsbetrieb ausdrücklich
abgeschaltet. HTTP-Kurzantworten dürfen nicht durch absichtliche JSON-Yields
im Server-Task verzögert werden; Bulk-Worker kooperieren weiterhin.

Seit0.3.18 ergänzt der CODE-Bereich einen SD-Dialog zum Auflisten,
Laden und Speichern dieser Programme. Löschen oder automatische Recovery gehören
nicht dazu; Dateien mit erkannten Transaktionsartefakten bleiben gesperrt.
Die bisherigen lokalen Dateifunktionen heißen Importieren/Exportieren.
Lesen verlangt keine Bedienhoheit, die Übernahme einer geladenen Quelle aber
weiterhin einen entsperrten CODE-Editor ohne verlorene Entwurfsänderungen.
Eine inzwischen geänderte Quelle, Socketbindung oder Epoch verwirft die alte
Antwort. Speichern verlangt die bestehenden Bedien-/Stillstandsbedingungen;
der Server bleibt Autorität für geschlossenen Master und Dateisperre.
Auflisten oder Laden kompiliert und startet kein Programm.
Der0.3.18-Gerätetest bestätigte das bytegenaue Lesen und den eigentlichen
Dateicommit, fand aber eine verlorene GUI-Speicherquittung im eigenen
UPDATING-Übergang.0.3.19 korrigiert genau diesen Fall; der tatsächliche
Save-/Overwrite-/Open-Roundtrip mit35Byte ist bestätigt. Neue Schreibvorgänge
brauchen weiterhin aktuelle Freigaben; eine bereits angenommene Speicherquittung
ist davon als Tatsache getrennt. Kein automatischer MasterSTOP oder Retry.

Die große gespeicherte Kugel bleibt normales NC:484618Byte,7948Bewegungen und
6Ausgangsereignisse mit ausgeschalteten Ausgängen. Der unveränderte native
Plan umfasst15886interne Stücke und passt in die bestehenden8192/16383-Limits.
Bei A/D20 aus der aktuellen Beispielkonfiguration ergibt die Offlineplanung
7403,172595 s, also etwa 123,4 min. M6 bleibt vor einem
Messtaster ausdrücklich gesperrt; weder Speichern noch Vorschau starten eine Fahrt.

SPIFFS wird ausdrücklich mit `format_if_mount_failed=false` eingebunden und die
Dateien werden nur gelesen. Der IDF-Mount ist nicht hardwareseitig schreibgeschützt.
Für den ersten internen Speicherinhalt erzeugt das gepinnte IDF-Tool
`components/spiffs/spiffsgen.py` ein separates privates Abbild mit Größe
`0x3e0000`, Seiten256/Block4096/Objektnamen32/Metadaten4Byte sowie Magic und
Magic-Length. Es enthält ausschließlich die beiden INI-Dateien. Das Abbild wird
separat nach Prüfung von SHA256, exakter Länge, Partitionstabelle und gewähltem
USB-Port an `0xc20000` geschrieben. Der normale Vier-Image-Flash und OTA ersetzen
diesen Konfigurationsbereich nicht. Keine Zugangsdaten über `FLASH_IN_PROJECT`
in normale Builds aufnehmen.

Vor dem ersten Überschreiben reichen als gezielte Sicherung die tatsächliche
Partitionstabelle und der vorhandene Konfigurationsbereich, privat gespeichert
und gehasht; eine vollständige16-MiB-Kopie kann zusätzlich die ursprüngliche
Boardfirmware erhalten. Nicht ohne Prüfung eine vorhandene SD formatieren oder
deren sonstige Dateien ersetzen.

## WLAN und Updates

Im Stationbetrieb verbindet sich der C6 mit dem konfigurierten WLAN. Die
Oberfläche ist nach erfolgreicher IP-Zuweisung über die gemeldete IP erreichbar.
`pipnc.local` setzt funktionierende mDNS-Auflösung voraus.

Ab 0.3.35 versucht ein eigener Task auf CPU0 den WLAN-Wiederaufbau, solange der
Stationsmodus aktiv ist. Die Wartezeit steigt von einer auf höchstens 30 Sekunden.
Fehlt die IP-Zuweisung nach 20 Sekunden, trennt der Task die Verbindung für einen
neuen Versuch. ESP-Hosted meldet SDIO-Transportfehler und kann darüber keinen
Neustart des P4 auslösen. `/api/status` zählt Verbindungsversuche und
Transportfehler. Ein dauerhaft blockierter C6 kann weiterhin einen Neustart
am Gerät erfordern.

Normale GUI und Statusseite sind ohne Basic lesbar;
direkte privilegierte Wartungs-/Benchmark-/Update-REST-Aufrufe brauchen den
Adminschlüssel aus `Network.ini`. Die normalen Wartungsaktionen der GUI bleiben
an ihre bestehende Bedienverbindung gebunden. Die Original-GUI enthält keinen
neuen Firmware-Uploader. Updates
erfolgen weiterhin mit dem geprüften Helfer und einem zusammengehörigen Bundle
von einem Rechner im selben Netz:

```sh
python upload.py --host http://IP-DES-P4 --bundle .
```

Ab 0.3.43 genügt bestätigter Stillstand bei ausgeschalteten Arbeitsausgängen
und ohne aktiven Auftrag. Im laufenden EtherCAT-Betrieb reserviert PipNC die
Aktualisierung, sperrt Bewegungsstarts und beendet den Master intern. Für
den Flashstart genügt der bestätigte lokale Abschluss des Master-STOP.
Der Server schreibt nur den inaktiven OTA-Slot, prüft SHA, Projekt und Image
und wählt erst danach den nächsten Boot.
Kein automatischer Wiederholungsversuch. Erfolgreiches Update sperrt neue
Tests bis zum Neustart. Zwei6MB-Slots und OTA-Metadaten unterstützen Rückfall;
der Boot-Selbsttest schaltet erst nach Prüfung von Web/Worker/Ethernet/PSRAM
auf betriebsbereiten Stillstand. Die OTA-Bestätigung selbst ist ebenfalls
vor dem automatischen EtherCAT-Start abgeschlossen. Ab0.3.27 folgt direkt die
Initialisierung des realen Busses. Maschinenbezug und Lauf werden nicht
wiederhergestellt.
[Espressif-OTA](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32p4/api-reference/system/ota.html).

## Nächste reale Abnahme

Der aktuelle Stand und seine getrennten Messbelege stehen am Dokumentanfang.
0.3.11 hat Shadow,180s Nullausgangsbus und parallele CAT-/Dateilast bestanden;
sein zusätzlicher CORE-Beobachterabbruch bleibt ungeklärt. Der nach GUI-Reload
geprüfte0.3.12-Stand scheiterte separat an256ms CORE-Lücke während der SD-
Ladeantwort, obwohl alle drei Sitzungen UI8-bereit und ohne Bedienhoheit waren.
0.3.13 korrigierte den GUI-Prioritätskonflikt, überschritt die Frischegrenze
aber erneut mit250,18ms.0.3.14 führte GUI-RPC-Sendepausen ein, scheiterte
jedoch nachweislich schon vor den ersten HTTP-Antwortbytes.0.3.15 bestand
mit begrenzten kooperativen Dateileseblöcken den kombinierten180,132-s-Lauf:
180342Zyklen, RT-Gesamtmaximum725µs,1424 validierte CORE-Frames und maximal
232,329ms CORE-Lücke bei paralleler SD-/Compile-/CAT-Last. Die Fehlerhistorie
bleibt erhalten; dieser einzelne Lauf ist kein allgemeiner WCET-/Dauerlastbeweis.
Der0.3.15-Lauf endete mit MasterSTOP, keinem Owner, REF0 und Ausgängen0.
Die rollierende Planung ist im CPU1-Shadow am realen Sechsteilnehmerbus mit
Nullausgängen geprüft: HOME, Programme in drei Ebenen, Ereignisse und Einzelziele
gegen eine verzögerte quantisierte virtuelle Anlage, mit sieben wirklichen
Fensterübergaben. Unter0.3.5 bestand der anschließende180-s-Lauf mit paralleler
GUI-/HTTP-Last, WKC12 und25/25Byte. Der vollständige Gesamttermin blieb unter1ms;
keine Guards wurden zum Bestehen gelockert. Aktuelle Version und Messwerte stehen
im verlinkten Gerätebeleg; frühere Tests sind getrennte historische Belege.

Die erste physische ESP-Referenzfahrt hat der Benutzer am17.11.2026 erfolgreich
bestätigt. Offen bleiben die reale Bahn-/Burn-in-Abnahme und die dauerhafte
Nachlieferfähigkeit beliebiger Programme bei hoher realer Bahngeschwindigkeit.
Ein Shadowlauf ersetzt diese Prüfungen nicht. Dafür folgt eine gesondert konkret
angekündigte und frisch bestätigte reale Agentenfahrt; kein automatisches HOME
oder Fortsetzen aus diesem Dokument.

## Offlineprüfungen und Belege

```sh
bash tools/esp32-p4/test.sh
bash tools/esp32-p4/test.sh --sanitize
```

Die folgenden Zahlen dokumentieren historische Zwischenstände; aktuelle
Prüfergebnisse und Image-/Quellhashes stehen im Controllerbeleg am Anfang.
Für den0.3.20-Abschluss bestanden die vollständige Sanitizersuite mit225
Pythonfällen und den zugehörigen C-Prüfungen, darunter515770 Mapper- und
301024 Controlchecks, sowie beide SDK-Builds.205 Frontendfälle bestanden vor
den jüngsten GUI-Korrekturen; final auf0.3.23 bestanden219 Frontendfälle und12
Asset-Sanitizertests. Ein anfänglicher Abbruch des unveränderten
Stream-Thread-Hosttests während paralleler Builds bleibt in seiner Ursache
ungeklärt; isolierte Wiederholung und vollständige Wiederholung bestanden ohne
Guardänderung. Diese Host-/Buildresultate sind keine Geräteprüfung des neuen
NC-Speichervorgangs oder eine physische Fahrabnahme.
Die nicht mehr ausgelieferte reduzierte HTML-Oberfläche und ihre eigenen
UI-Tests werden nicht als Original-GUI-Nachweis weitergeführt. Das einmalige
alte Vollplan-Control-Vergleichsskript mit privater Baseline wurde aus den
aktiven Tests entfernt; sein damaliger Hash-/Zählernachweis bleibt im Beleg.

Die Ausgangsversion vom15.11. wurde mit echten Port-/Master-/Benchmarkquellen
und gemockten Geräteseiten geprüft:227 Frame-/OSAL-,15.097 Master-/Nullausgangs- und
93.101 Rechen-/Allokationsprüfungen.26 Python-Testfälle prüfen Flash-/OTA-
Pakete, Adressen, echte Image-Chip-/Projekt-/Revisionsdaten und Prüfsummen
ohne Gerätezugriff. Zusätzlich wurden22 extrahierte HTTP-/OTA-Guardfälle
und sieben UI-Szenarien privat geprüft; das ist keine Hardware-Flashabnahme.
Der damalige Offline-Lauf enthält außerdem den SDK-freien Parser-Test für beide
INI-Dateien; ein echter Storage-/Boardzugriff wurde damit nicht geprüft.

Für den damaligen0.2.8-Quellstand bestanden1711Programmprüfungen mit
ASan/UBSan: vollständige Compiler-JSON-Ausgabe und Dokument-Schlüssel sind für
alle sieben NC-Beispiele zwischen bisherigem und kooperativem Pfad bytegleich.
Sonderzeichen, Gleitkommawerte, Referenzknoten und gezielte Allokationsfehler
sind einbezogen; der JSON-Schreiber allokiert nicht für jede einzelne Zahl.
Die tatsächlichen Beispieldateien bestanden außerdem76465Vorbereitungsprüfungen:
fünf native Pläne, zwei M6-gesperrte Bearbeitungsdemos und gezielte
Grenzverletzungen. Diese Tests führen keine Maschinenbewegung aus.

Für die 0.2.9-Integration sind zusätzliche reale Host-Funktionsprüfungen für
WebSocket-/HTTP-Sitzungen, Owner-/Epochwechsel, Touch-Eingabefristen,
Programm-/Werkzeugkontext, Startantworten und Wartungsaktionen ergänzt.
Die gezielten C-Prüfungen bestanden strict sowie ASan/UBSan; die Browserfälle
laufen gegen tatsächliche JavaScript-Funktionen mit gemocktem Transport.
Diese Offlinefälle ersetzen keinen Browser-/Bus-/Bewegungsnachweis.
Unter0.2.11 sind die Original-GUI-Browserprüfung und der getrennte reale
Dateikanal-/Owner-Belastungstest inzwischen bestanden. Der präzise Schreiber
bestand2179Checks, die WS-/RPC-Transportpfade21Fälle/630Checks jeweils strict
und mit ASan/UBSan. Der vollständige0.2.10-Sanitizerlauf umfasst12C-Programme
und128Python-Testfälle; die Frontendmatrix98Fälle. Für diesen damaligen Stand
waren Bus und Bewegungen noch offen.

Beide P4-Siliziumvarianten und der optionale C6-Slave bestanden für diesen
Ausgangsstand den vollständigen Crossbuild. Große Build-/Rohprotokolle bleiben
unter `.local/` und `build/`.


## Historische Nullausgangsinbetriebnahme am16.11.2026 (0.1.x)

Das Exemplar ist ESP32-P4 Revision3.2 mit16MB Flash und32MB PSRAM. Der
vollständige Originalflash wurde vor dem Erstflash privat gesichert.

`Network.ini` und `Machine.ini` wurden von der FAT32-SD geladen. Stationbetrieb,
HTTP über IP sowie `espnc.local` über die Systemauflösung wurden geprüft. Die
Browseranzeige wurde über die IP geprüft; der In-App-Browser konnte den
`.local`-Namen selbst nicht auflösen. Der C6 ist mit dem Host kompatibel; seine
Firmware musste nicht ersetzt werden. Der Boot-Selbsttest war erfolgreich.

Ein echtes WLAN-Update von0.1.0 auf0.1.1 mit SHA256-Prüfung und erneutem
Boot-Selbsttest war erfolgreich. Die INI-Dateien blieben auf der SD, der Master
startete nach dem Update nicht automatisch. Ein absichtlicher Fehlboot für den
Rollbackmechanismus wurde nicht ausgelöst. Der fehlende-INI-Hotspot ist
implementiert, wurde am Board aber noch nicht durch Entfernen der SD geprüft.

Beim ersten Nullausgangstest wurden alle5Teilnehmer,30Startupwrites und
219Rücklese-/Mappingprüfungen bestätigt. Nach2217Zyklen erschien WKC8statt11;
der Master stoppte korrekt. Aus WKC8 allein kann keine betroffene Klemme oder
Ursache abgeleitet werden. Die bis dahin angezeigten einzelnen AL-Zustände
stammen aus Inbetriebnahme bzw. erfolgreicher aggregierter AL-Abfrage, nicht aus
dem Fehlerzyklus.0.1.1 ergänzt deshalb einmalige individuelle AL-Lesezugriffe
nach Timerstopp sowie den Empfangs-Verlustzähler. Die Fehlerdiagnosen entstehen
nach unserer SAFEOP-Anforderung und bilden nicht exakt den Fehlerzeitpunkt ab.
Ein anschließender30-s-Versuch lief29113Zyklen mit WKC11 ohne WKC-/Fristfehler
und ohne Empfangsverluste. Eine ungestörte Versorgung war zu diesem Zeitpunkt noch nicht gesichert;
die spätere Bedienerklärung zu den24V-Wacklern steht unten. Sämtliche Prozessausgänge waren stets null; keine Achse wurde
freigegeben oder bewegt.24V waren vorhanden,48V Motorversorgung ausgeschaltet.

Der Softwarebenchmark auf dem P4 bestand93101Prüfungen in3,57s. Der bisherige
Double-Bahnkern benötigte im Hintergrundtask im Mittel etwa168us/Aufruf;
Spitzen bis7697us und6Aufrufe ab1ms zeigen, dass dieser Lauf keinen
Echtzeitnachweis liefert. Die ausgegebenen Modellfehler sind keine Messung der
realen Maschinenposition. Dieser damalige Vergleichslauf des Double-Kerns
bildet die inzwischen implementierte Inkrement-Controllerintegration nicht ab.
Die damalige Offlineprüfung: Settings24804, Master19000,
NIC/OSAL227, Benchmark93101 sowie26Flash-/OTA-Werkzeugtests; ASan/UBSan grün.
Beide Chipvarianten wurden gebaut und die Firmwarepakete auf private
Zugangsdaten sowie deaktiviertes WLAN-NVS geprüft.

Keine Commits oder Pushes in diesem Inbetriebnahmeschritt.


Der folgende auf120s angesetzte Nullausgangstest wurde nach90915Zyklen beim
ersten ausbleibenden LRW-Rücklauf abgebrochen (WKC−1). Auch alle5nachfolgenden
individuellen AL-Leseversuche blieben ohne Antwort; die Web-/WLAN-Verbindung
blieb erreichbar. Empfangsqueue-Verluste0, längster Zyklus848us, längstes
Periodenintervall1067us. `deadline_misses=0` beweist hier keine Antwort unter
700us: der WKC-Abbruch wird vor dem späteren Deadline-Zählercheck behandelt.
Die Fehlerdiagnose benötigt nach Timerstopp zusätzlich etwa10ms. Danach wurde
der Master explizit gestoppt/geschlossen. Es gab keine nicht-null Ausgänge.
Nach diesem Lauf bestätigte der Bediener wiederholte kurze24V-Ausfälle durch
wackelige Bananenbuchsen. Er ersetzte diese Versorgung durch ein eingebautes
Meanwell-Netzteil und bestätigte anschließend stabile24V/RJ45 bei weiterhin
ausgeschalteten48V. Die bisherigen Fehlerläufe gelten damit als durch die
Versorgung beeinträchtigt und belegen keinen Software- oder SDK-Fehler. Die
genaue Zuordnung jedes einzelnen Ereignisses ist nicht gemessen. Ein neuer
180-s-Nullausgangstest mit bestätigter stabiler Versorgung wurde gestartet.
Keine Fahrfreigabe des Prototyps aus den früheren Ergebnissen ableiten.


Der anschließende180-s-Lauf mit vom Bediener bestätigtem stabilem
Meanwell-24V-Netzteil/RJ45 und48Vaus bestand:179199Zyklen, WKC11,
0WKC-Abweichungen,0Receive-Timeouts,0Fristfehler,0Queue-Verluste und
0unerwarteteZähleränderungen. Längster Prozess/AL-Zyklus255us, längster
Periodenabstand1057us, längste Prozessdaten-Rundreise158us. Sämtliche Ausgänge
waren null. Danach explizit STOP: Mastergeschlossen, Laufzeitidle. Das ist ein
Nullausgangsnachweis unter dieser Last/Dauer, noch kein Bewegungs- oder
Präzisionsnachweis. Die zuvor festgestellte wackelige24V-Versorgung ist der
plausible gemeinsame Einfluss auf die früheren Fehlerläufe; deren einzelne
Ursachen wurden nicht separat gemessen.
