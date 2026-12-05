# CORE, Anschaltung und Bedienung

Vertrag vom17.11.2026 für den ESP32-P4. Der Bereitstellungsnachweis steht im
[ESP-Stand](ESP32-P4.md); diese Beschreibung allein ist kein Hardwaretest.

Core und EtherCAT sind dauerlaufende Basisdienste. Die Verbindung der GUI zu
PipNC, der Zustand der Anschaltung, die Bedienhoheit und der NC-Ablauf sind
getrennte Zustände. „Online“ beschreibt ausschließlich die aktuelle Verbindung
der GUI zur Steuerung. „Offline“ erscheint im gleichen Feld mit rotem Hintergrund.
Die Bedientaste zeigt die Bedienfreigabe. Ein gesperrtes Bedienfenster beendet
keinen Basisdienst.

## Zuständigkeit des CORE

Im Soll besitzt CORE den EtherCAT-Master und führt den zeitkritischen Zyklus
mit Referenz, Bewegungssteuerung, Ausgängen und Überwachung direkt aus.
EtherCAT ist seine einzige direkte Verbindung nach außen. Befehle, Istwerte
und Meldungen tauscht CORE intern mit den anderen Diensten auf dem ESP32 aus.
Bedienoberfläche, Netzwerk, Dateizugriff und Persistenz liegen außerhalb des
CORE. Die [Dateigrenze](#dateigrenze) beschreibt die Übergaben.

## Fachliche Schnittstelle

Die Tabellen vergleichen die gewünschte Schnittstelle mit dem implementierten
Stand 0.3.34. „Bedienen“ gibt die Bewegungsbefehle des jeweiligen Endgeräts frei.
Treffen gültige Befehle ein, übernimmt der CORE deren Ausführung und Überwachung.

### EIN

| Befehl | Soll | Ist in 0.3.34 |
| --- | --- | --- |
| Jog | In beide Richtungen mit Geschwindigkeit oder Stop | X/Y/Z einzeln, mit Vorzeichen und Geschwindigkeit. Stop, Kontaktverlust oder fehlender Eingabenachweis bremsen denselben Jog auf null. |
| Tippen um Distanz | Abgegrenzter Schritt mit Distanz | `move` übernimmt Achse, Richtung, Distanz und Geschwindigkeit und fährt das Ziel innerhalb der wirksamen Grenzen an. |
| Programmstart | Geladener G-Code. Die Dateiauswahl und der SD-Zugriff liegen außerhalb der CORE-Schnittstelle. | Die Bedienung übergibt die Quelle samt Werkzeugkontext und Dokument-Key. Der CORE prüft die Quelle und übernimmt den Lauf. |
| Programmstop | Harter NC-STOP. Der CORE entscheidet anhand seines Zustands unmittelbar vor dem STOP, ob ein gültiger Maschinenbezug erhalten werden kann. | `program_abort` beendet den aktiven Auftrag und setzt Antriebsfreigaben, AUX-Ausgänge und Bezug zurück. Ein allgemeiner NC-STOP bei bestätigtem Leerlauf erhält das bestehende HOLD und schaltet AUX im fälligen PDO aus. |
| Programmpause | Auf der Bahn geregelt bis zum Stillstand ausrampen. Lauf und Maschinenbezug bleiben zum Fortsetzen erhalten. | Der Planer bremst auf null und bestätigt die Pause nach erreichtem Stillstand. `program_resume` setzt am erreichten Bahnpunkt fort. M0 hat eine eigene Ereigniskennung. |
| Parken | Für eine spätere Ausbaustufe vorsehen | Im ESP32-Stand offen. |
| Homen | Referenzfahrt starten | Vorhanden. Der CORE ermittelt den Maschinenbezug für die Achsen. |
| Tasten | Messfahrt mit einem physischen Taster für eine spätere Ausbaustufe vorsehen | Im ESP32-Stand offen. |
| Spindel und Kühlung | Jeweils Ein/Aus | Jeweils schaltbar. Die Abschaltung ist auch bei gesetzter Bediensperre möglich. |
| Quittieren | Offene Meldung bestätigen | Vorhanden. Die Ereignis-ID muss zum offenen, quittierbaren Ereignis des wieder gesunden Controllers passen. |
| Parameter | Parameter eingeben und abfragen | Maschinenparameter und POS-Grenzen lesen und speichern. CORE übernimmt gültige Änderungen an der Zyklusgrenze. Änderungen der Referenzgeometrie erfordern einen neuen Bezug. |

### AUS

| Rückmeldung | Inhalt |
| --- | --- |
| Istposition und Referenz je Achse | X/Y/Z mit gemessener Position, Referenzstatus und Datenfrische. |
| CORE-Status | `RUN` oder `STOP`, wirksame Sperrgründe, offene Quittierung und aktueller Auftragszustand. Im Soll ist dafür auch der bestätigte CORE-Leerlauf sichtbar. |
| Spindel und Kühlung | Jeweils Ein/Aus aus dem ausgegebenen EtherCAT-Prozessabbild. Eine physische Rückmeldung des angeschlossenen Verbrauchers braucht einen eigenen Eingang. |

Zusätzlich liefert der Ist-Stand den Programmzustand mit Run-ID und
Fortschritt, die Antwort auf jeden Befehl sowie Bus- und Laufzeitdiagnose.
`CORE RUN` kann im Stillstand, während eines laufenden Programms oder bei
einem pausierten Programm auftreten. Der Programmzustand unterscheidet
diese Fälle. Die Bedienbereitschaft des Geräts und die Verbindungsanzeige
des Endgeräts haben eigene Rückmeldungen.

### Dateigrenze

Der Dateidienst auf CPU0 lädt und speichert die Dateien. Die native
Programmvorbereitung erhält geladenen G-Code, eine gebundene Werkzeugkopie
mit Revision und den zum Auftrag gültigen Maschinenzustand. Auch der
Wartungsbenchmark erhält die geladene Beispielquelle vom Dateidienst.
Der CPU1-Zyklus verarbeitet interne Aufträge und Zustandskopien.

Der Dateidienst lädt die Werkzeugtabelle sowie Maschinenparameter und POS
nach dem Einbinden der SD-Karte. Normale Lesezugriffe auf Werkzeuge greifen
auf die RAM-Tabelle zu. Geprüfte Speicherbestätigungen und explizite
Wiederherstellungen aktualisieren den RAM-Stand. Ein bereits vorbereiteter
Auftrag behält seine übergebenen Werkzeugdaten. Werkzeugnummern bleiben
von der Anzahl der Einträge unabhängig.

- POS hat sechs feste XYZ-Speicherplätze A–F mit Nullpunktzuordnung,
  gewählten Grenzen und Z-Guard. Die Istposition und den Maschinenbezug
  ermittelt CORE live.
- Die Werkzeugtabelle kann auf 100 Einträge wachsen. Vorhandene größere
  Tabellen bis zum bisherigen Speicherlimit bleiben les- und editierbar.
  Das GUI zeigt ihre Größe an und sperrt das Hinzufügen.
- Die CPU0-Transaktion reserviert die Änderung vor dem Speichern. CORE
  erhält danach nur validierte Maschinen- und POS-Werte und übernimmt sie
  mit der bestehenden Stillstands- und Revisionsprüfung am Zyklusübergang.

## CORE-Zustand und Statusbits

Die native Laufzeit bildet den CORE-Zustand aus den aktiven Statusbits und
`P4_CORE_MOTION_INHIBIT_MASK`. `RUN` bedeutet, dass kein wirksamer Sperrgrund
vorliegt; `STOP` sperrt sämtliche Funktionen, die Bewegung auslösen. Diagnose,
Dateien, Parameter und die Basisdienste bleiben verfügbar. Bestehende native
Prüfungen für Prozessfrische, Bezug, Grenzen und Antriebszustand gelten zusätzlich.

| Bit | Bedeutung | GUI-Quittierung |
| --- | --- | --- |
| `0x01` | BOOT | Ja, nach gesundem Start |
| `0x02` | EtherCAT-Ausfall | Ja, nach Wiederherstellung |
| `0x04` | Basis noch nicht bereit | Nein, folgt dem aktuellen Zustand |
| `0x08` | Laufzeit-/Antriebsfehler | Ursache und vorgesehene Fehlerbehandlung maßgeblich |
| `0x10` | EL1018 Eingang1: Abschaltzweig nicht OK | Nein, externe Bedingung |
| `0x20` | EL1018 Eingang 2 = 0 („Maschine ausgeschaltet“) | Nein, externe Bedingung |

Erkennung und Sperrwirkung sind getrennt. BOOT kann später zentral aus der
Sperrmaske genommen werden, ohne einzelne Bewegungsfunktionen zu ändern.
Die GUI übernimmt Zustand und Masken aus der nativen Laufzeit; sie berechnet
keine zweite Motion-Freigabe aus den angezeigten Meldungen.

Quittierpflichtige Meldungen behalten ihre konkrete Ereignis-ID bis zur
Quittierung. `event_ack` gilt nur für diese ID, den aktuellen Controllerbezug
und die eigene Bedienhoheit. Ein neuerer Ausfall darf dadurch nicht verschwinden.
Quittieren setzt weder Bezug noch Antriebsfreigabe noch einen alten Auftrag zurück.
Nicht quittierpflichtige Bedingungen haben keinen GUI-Quittierknopf.
CORE zeigt die vier Bedingungen Start, EtherCAT, Abschaltzweig und Maschine
in einer festen OK-Tabelle. `1` bedeutet erfüllt, `0` bedeutet offen und
`—` bedeutet fehlende aktuelle Daten. Die zentrale Statuszeile nennt die
aktuelle Ursache und verweist bei Bedarf auf CORE. Die Anzeige priorisiert
Hardwarestörungen und offene EtherCAT-Ausfälle. Darauf folgen der offene
Abschaltzweig, „Start quittieren“ und „Maschine ausgeschaltet“. Der gemeinsame
Knopf „Quittieren“ gilt für das angezeigte Ereignis, sobald es quittierbar
ist und die Bedienknöpfe sichtbar sind. Die Bedienfreigabe bleibt erhalten.
CAT zeigt aktuelle Bus-/PDO-Daten und bietet den Antriebsreset separat an.

## Bediensperre und STOP

Die Bediensperre gehört zur einzelnen Browser-Sitzung und verhindert ihre
neuen Bewegungsstarts. Sie erhält die native Bedienhoheit und deren Heartbeat.
Bereits akzeptierte Programmvorbereitung, Programmlauf und Referenzfahrt laufen
beim Sperren weiter. Menüs und Bearbeitung bleiben
mit ihren jeweiligen bisherigen Voraussetzungen verfügbar. Pause, STOP und
Ausschalten bleiben möglich; Fortsetzen ist ein neuer Bewegungsstart.
Ein eigener Handkontakt wird beim Sperren gezielt losgelassen.

Bei Verbindungsabbruch oder Ablauf der Bedienhoheit darf diese Sitzung keine
neuen Befehle einreichen. Der CORE bremst einen aktiven Jog-/Touch-Kontakt mit
dem vorhandenen Befehl und seiner Verzögerung auf null. Ein für RUN noch nicht
angenommenes Programm wird zurückgezogen. Angenommene NC-Befehle und der
Maschinenbezug laufen unabhängig von der Sitzung weiter. Nach erneuter
Bedienübernahme kann der laufende Auftrag anhand seiner Run-ID gesteuert werden.

Eine Programmpause ist ein geregelter Halt. CORE reduziert die Geschwindigkeit
entlang der Bahn auf null und bestätigt die Pause erst nach dem Stillstand.
Auftrag, erreichter Bahnpunkt und Maschinenbezug bleiben erhalten. Der Auftrag
läuft mit einem ausdrücklichen Fortsetzen weiter. Auch ein Jog-STOP bremst
den Handkontakt mit seiner Rampe.

Programmstop und NC-STOP beenden den Auftrag hart und ohne Abbremsrampe.
Der gesunde EtherCAT-Zyklus und seine native Überwachung laufen weiter. Der
verdrahtete Not-Halt bleibt ein eigener Abschaltweg.
Sendet die aktuell bedienende Sitzung NC-STOP, bleiben ihr Sitzungstoken
und ihre lokale Bediensperre erhalten. Der Vorgang beendet den aktiven
Handkontakt und verwirft vorgemerkte Bewegungen.

Der CORE erfasst seinen Zustand beim Eintreffen von STOP.

- War CORE bereits bestätigt im Leerlauf, kann ein gültiger Maschinenbezug
  erhalten bleiben. Leerlauf bedeutet frischen, bestätigten Achsstillstand
  ohne aktiven oder noch anstehenden Bewegungsauftrag. Die Achspositionen
  bleiben über das bestehende HOLD gesichert. Der Master prüft das letzte und
  das bereitstehende PDO auf HOLD und Tempo null. Der interne Schrittzähler
  allein erkennt ein mechanisches Nachgeben nach dem Abschalten der Antriebe
  nicht.
- Bei aktivem oder unklarem Zustand verfällt der Maschinenbezug. Ein laufender
  oder pausierter Auftrag zählt weiterhin als aktiv. Bei Bewegung sind beim
  harten STOP Schrittverluste möglich.

Im Handbetrieb liefert die vorhandene native Verriegelung den Übergang zum
Leerlauf. Jog, Touch und Tippen um Distanz zählen bis zum Ende der Bewegung
einschließlich der Bremsrampe als aktiv. Die Freigabe für die nächste Fahrt
folgt erst auf den bestätigten HOLD-Zustand mit frischen Prozessdaten.

Leerlauf beschreibt hier den NC-Aktivitätszustand. Die `RUN`-/`STOP`-Anzeige
meldet die Bewegungsfreigabe. Der interne Laufzeitmodus `P4_IDLE` gehört zum
Bus-Lebenszyklus. Die Leerlaufregel ist ab 0.3.30 wirksam.
Erst der ausdrückliche Wartungsauftrag
`master_stop` unter CAT beendet den Master und sperrt den automatischen
Wiederanlauf bis zu einem ausdrücklichen Start. Raw `/api/stop` bleibt dieser
Wartungsauftrag. Echte Bus-/Timing-/Counter-/Ausgangsinvarianten behalten ihre
native Fehlerabschaltung.

## Eingänge zum CORE

UI12 übergibt Bewegungs- und Wartungsaktionen an die native Laufzeit. Die
Bedien-Sitzung prüft dabei Version, Controller-Epoch und für normale Befehle die
Bedienhoheit sowie die monoton steigende Befehlsfolge. Der CORE prüft zusätzlich
frische Prozessdaten, gültige Konfiguration und Grenzrevision, Zustand und die
Voraussetzungen der einzelnen Operation. Epoch, Befehls-ID und native Sequenz
binden die Annahme an genau diesen Auftrag. Ein positives ACK bestätigt die
Annahme. Die tatsächliche Ausführung ist an den nachfolgenden Zustandsdaten
erkennbar.

| Eingang vom Bedienfenster | Native Operation und Wirkung |
| --- | --- |
| `take_control`, `release_control`, `heartbeat` | Bedienen freigeben bzw. Eingabe der Sitzung sperren und Bedienhoheit erneuern. Das Ende der Bedienhoheit nimmt künftigen Befehlen die Berechtigung. Ein vorhandener Handkontakt wird gezielt gebremst. |
| `home` | `P4_CONTROL_HOME` startet die native Referenzfahrt bei frischen, ruhigen Prozessdaten und abgeschalteten AUX-Ausgängen. Der CORE ermittelt den Maschinenbezug und meldet Phase und Ergebnis. |
| `move` | `P4_CONTROL_ABSOLUTE` erhält Achse, Maschinenziel als Encoderzählwert, Geschwindigkeit und Rampen. Die GUI übergibt Richtung und Weg. Die native Annahme prüft Referenz, Haltezustand und Zielgrenzen. |
| `jog_start`, `jog_stop` | `P4_CONTROL_VELOCITY` erhält Achse, Sollgeschwindigkeit und Rampen. Ein Ende des Kontakts setzt die Sollgeschwindigkeit null auf derselben nativen ID. |
| `touch_begin`, `touch_delta`, `touch_release`, `touch_grab`, `touch_brake`, `touch_end` | Handrad mit frischem Eingabenachweis. Der Griff bindet P und V; Folgemeldungen liefern kumulierten Weg und Geschwindigkeit. Der CORE begrenzt die Sollposition und führt nach normalem Loslassen einen endlichen Auslauf. Wiederaufsetzen hält die Sollposition fest. Kontaktverlust verwirft den Sollweg und bremst. |
| `output` mit `spindle` oder `coolant` und `value` | `P4_CONTROL_HOLD` bei referenzierten, gehaltenen Achsen oder `P4_CONTROL_AUX` bei bestätigten ausgeschalteten Antrieben. Einschalten braucht Bewegungsfreigabe, Ausschalten ist auch bei gesetzter Bediensperre möglich. |
| `program_start` | Bindet Quelle, Werkzeugkontext und Dokument-Key. Nach bestätigter Vorbereitung, Startposition und HOLD nimmt der CORE `P4_CONTROL_PROGRAM` mit der Programm-ID an. Danach plant und fährt er autonom. |
| `program_pause`, `program_resume`, `program_override` | Pause fordert beim laufenden `P4_CONTROL_PROGRAM` das geregelte Ausrampen an. Fortsetzen verwendet den bestätigten Haltepunkt. M0-Fortsetzen nutzt `P4_CONTROL_EVENT_ACK` mit Ereignisindex und Nonce. Override wird bei dafür freigegebenem Halt an die aktuelle Planbindung übergeben. |
| `program_abort`, `stop` | Programmabbruch prüft den aktuellen Auftrag und die Bedienhoheit. Der ausdrückliche NC-STOP schaltet AUX ab und hält EtherCAT im Takt. Nur bei bestätigt bereits gehaltenen Achsen und ohne aktiven Auftrag bleibt HOLD samt Referenz erhalten. `stop` mit `scope: manual` gibt ausschließlich den Handkontakt frei. |
| `event_ack` mit `event_id` | Quittiert genau das offene, quittierbare Ereignis im aktuellen, wieder gesunden Controller. Meldungsquittierung startet keine Fahrt. |
| CAT-Wartung `master_stop`, Bus-Start, `recover`, Shadow und Benchmark | Explizite Wartung. Master-STOP schließt den Bus, Bus-Start prüft Station und PDOs. Recovery ist ein begrenzter Reset in bestätigtem Stillstand. Shadow simuliert, Benchmark misst. |
| NC-Parameter und POS-Grenzen übernehmen | Die Laufzeit prüft den bestätigten HOLD-/OFF-Zustand und übernimmt gespeicherte Werte an einer frischen Zyklusgrenze. Geänderte Referenzgeometrie bindet die Konfiguration an eine neue Epoch und verwirft den alten Maschinenbezug. |

`ready`, `view`, `state_ack`, Statusabfragen, Vorschau und gewöhnlicher
Dateizugriff gehören zum Transport bzw. zur Datenaufbereitung. Maschinensignale
kommen zyklisch über EtherCAT. An der EL1018 sind Eingang 1 (Abschaltzweig OK)
und Eingang 2 (Maschine eingeschaltet) aktiv high. Die EL7041 liefern je Achse
Encoderstatus, Zähler, Latch und Antriebsstatus. Der Master prüft Link, WKC,
AL-Zustand und Zeitgrenzen, bevor er Eingangsdaten als frisch freigibt.

### Befehlsformat

- Der laufende CORE-Schritt steht in `controller.diagnostics.primary.step`.
  Bei einer einachsigen Fahrt liefert derselbe Status die `axis`. Störungen
  verwenden den Schritt `P4_PHASE_FAULT` mit dem konkreten Ursachencode in
  `message`. Der G-Code-Fortschritt steht separat in `program.progress_percent`.
  Er verwendet den Anteil der ausgeführten Planzeit, sobald der Gesamtplan
  bekannt ist. 100 Prozent entsprechen dem bestätigten Programmabschluss.
- Beim Verbindungsaufbau veröffentlicht der ESP32 `controller.gui_revision`
  im Maschinenstatus. Die GUI vergleicht sie mit der Prüfsumme ihres
  eingebetteten Pakets und sendet im `ready` ihre `gui_revision` zusammen mit
  `ui_version`, `mode` und `controller_epoch`. Fehlende oder abweichende
  Prüfsummen in `ready` sperren die Bedienfreigabe dieser Sitzung.
- Über `/ws` trägt ein `command` die Felder `type`, `id`, `action` und
  `controller_epoch` sowie die Parameter der Aktion. Die Controller-Epoch
  hat die Form `p4-` gefolgt von 16 Hexziffern. Die Sitzung und der Auftrag
  führen eigene Zähler. Expliziter STOP bleibt auch vor der normalen
  Bedienfreigabe möglich. Der Server antwortet mit `ack` oder `error` und
  derselben `id`.
- `touch_delta` übergibt beim Handrad `displacement_mm` seit dem Greifen
  und `velocity_mm_s`. `token`, `sequence`, `ticket` und `age_ms`
  binden die Probe an Kontakt, Reihenfolge und Eingabefrist. Das frühere
  Feldpaar `delta_mm` und `dt_ms` wird beim Handrad optional akzeptiert.
- Programmstart und Datenanfragen verwenden `request` mit `id`, `action`,
  `controller_epoch` und `data`. Der größere Transfer läuft über
  `POST /api/ui-request` mit einem Ticket der aktuellen Sitzung. Die kleinen
  Programmaktionen Pause, Fortsetzen, Abbrechen und Override laufen über
  denselben WebSocket. `result` trägt die `id` der Anfrage.
- Die direkte Wartungsschnittstelle verwendet Admin-Authentifizierung.
  `POST /api/owner` nimmt `name` an und liefert `token` und die numerische
  `epoch`. `/api/control` verlangt `token`, `epoch`, `sequence` und `mode`.
  `home` braucht keine weiteren Werte. `hold` und `aux` akzeptieren
  `aux_mask` von 0 bis 3. `jog` nutzt `axis`, `velocity_mm_s` und optional
  die bestehende `id`. `absolute` nutzt `axis`, `target_count` und
  `speed_mm_s`. Beide akzeptieren konfigurierte Rampen und `aux_mask`.
  `program` nutzt `id` und `pause`, `ack` zusätzlich zum `id` die Werte
  `event_index` und `event_nonce` für einen bestätigten M0-Halt.
  `/api/renew` erneuert die Bedienhoheit und einen aktiven Jog.
  `/api/release` bremst den Handkontakt, `/api/owner-release` gibt die
  Bedienhoheit ab. Erfolgreiche Befehlsannahme ergibt HTTP `202`.

## Ausgänge und Rückmeldungen des CORE

| Richtung | Inhalt |
| --- | --- |
| CORE → EtherCAT-Master | Ein befristetes Ausgangsabbild mit Sequenz, Steuerwort und Sollgeschwindigkeit je Achse sowie logischer AUX-Maske. Ein gegebenenfalls erforderlicher Reset besitzt eine eigene Freigabe. Der native Zyklus überwacht auch ohne Browser Ablaufzeit, Position, Grenzen, Referenz, Antriebszustand und Prozessdaten. |
| EtherCAT-Master → Klemmen | EL2008 Ausgang 1 Alive, Ausgang 2 Spindel, Ausgang 3 Kühlung. Die EL7041 erhalten die freigegebenen Steuerwörter und Geschwindigkeitssollwerte. Alive wird vom Master bei gesunder OP-Kommunikation gesetzt. |
| CORE → Bedienfenster | UI12 `state` mit Controller-Epoch und `seq`, `controller.core_state`, Status- und Quittierbits, `diagnostics.primary` und operationsbezogenen `controller.permissions`. Referenz, Position, Antriebe, Ist-Ausgänge und Programmfortschritt kommen aus aktuellen Mess- und Laufzeitdaten. |
| CORE/CAT-Details und Status-API | CORE liefert Ereignis-ID, Ursache, Quittierstatus und Laufzeitdiagnose. CAT liefert Buszustand, WKC, Zeitwerte und PDO-Abbild. `GET /api/status` liefert denselben Gerätebezug für Diagnose. `Online`/`Offline` bildet das Endgerät aus seiner Verbindung und der Frische der Zustandsdaten. |

Das Prozessabbild umfasst je 25 Byte pro Richtung. Byte 0 enthält EL1018-DI
bzw. EL2008-DO. Ab Byte 1 folgen X, Y und Z mit je 8 Byte. Im Eingangsblock
lauten die lokalen Offsets 0 Encoderstatus, 2 Encoderzähler, 4 Latch und
6 Antriebsstatus. Im Ausgangsblock stehen 0 und 2 für Encodersteuerung und
Zählersollwert. Der reguläre CORE schreibt dort null. Offset 4 ist das
Antriebssteuerwort und Offset 6 die vorzeichenbehaftete Sollgeschwindigkeit.
Alle Wörter sind 16 Bit in Little Endian. Der Master gibt die Stellwerte nur
mit gültigem Freigabezustand und einem frischen, einmalig verwendeten
Ausgangsframe aus.

## Einschalten

Der Echtzeit-Worker meldet initialisiertes Ethernet und seinen Timer. Nach
Webinitialisierung, Speicherprüfung und gegebenenfalls OTA-Bestätigung startet
EtherCAT direkt. Die Zuordnung der Klemmen, der Watchdog und frische OP-Daten
werden am echten Bus geprüft. Die virtuelle Fahrt ist eine separat angeforderte
Wartungsdiagnose. Sie gehört weder zum Start noch zur Bewegungsfreigabe.

## Wiederverbindung und externe Freigabe

Nach einem klassifizierten Kabel-/Stationsausfall stellt der Busdienst die
Nullausgangsverbindung mit begrenzten Startversuchen wieder her. CORE behält die
Ausfallmeldung; ein alter Auftrag, Bezug oder Ausgang wird nicht wiederhergestellt.
Neue Versuche ersetzen weder die erste Ursache noch die aktuelle Ereignis-ID.
Harte Konfigurations-, Synchronisations-, Zähler- und Echtzeitfehler werden
nicht als einfacher Kabelausfall automatisch zurückgesetzt.

Beide zugeordneten EL1018-Eingänge sind aktiv high:1 bedeutet OK. Eingang1
liegt hinter Not-Halt und Stopptaster, Eingang2 vorerst an A1 des Hauptschützes.
Dieser zweite Eingang zeigt die Spulenansteuerung; er beweist keine geschlossenen
Lastkontakte. Ein später verwendeter eigener Kontakt wird entsprechend als
Rückmeldung bezeichnet. Änderungen dieser externen Bedingungen erfordern keine
zusätzliche GUI-Quittierung und starten keine Bewegung.

Ein benötigter Klemmenreset nach externer Wiederfreigabe ist ein begrenzter
Null-/Resetvorgang ohne Enable, Geschwindigkeit oder Spindel-/Kühlausgang.
Das Sammelfehlerbit der EL7041 ist keine eindeutige Unterspannungsdiagnose.
Der Reset ist daher als Fehlerquittierung zu behandeln, nicht als Nachweis einer
bestimmten Fehlerursache. Sein Ergebnis und die aktuellen Eingangssignale
bleiben für die Freigabe maßgeblich.

## Alive und Ausgangsbelegung

Die EL2008 ist fest belegt: Ausgang1 `Alive`, Ausgang2 Spindel, Ausgang3
Kühlung. Alive bleibt bei gesunder Kommunikation auch während CORE STOP,
NC-STOP, Bediensperre und Antriebsreset gesetzt. Normale NC-Aufträge können
Alive weder auswählen noch verändern. Die internen zwei logischen AUX-Bits
bleiben unverändert; erst der Master bildet daraus die physischen Bits1/2
und ergänzt das feste Alive-Bit0.

Der rosa Versorgungsdraht des Abschaltzweigs wird nach dem Firmwarewechsel an
Ausgang1 angeschlossen. Bei Kommunikationsausfall setzt der aktivierte
SyncManager-Watchdog die Ausgänge zurück. Die Laufzeit schreibt und liest für
EL2008/Antriebe ESC-Register `0x0400=2498` und `0x0420=1000` und prüft die
Watchdog-Aktivierung der Ausgangs-SyncManager. Dies ergibt100ms nach der
[Herstellerformel](https://infosys.beckhoff.com/content/1033/el20xx_el2124/1036979339.html).
Expliziter Masterstop und fatale Abschaltung senden außerdem ein wirklich
gelöschtes Ausgangsabbild. Reale Abfallzeit und Wirkung der neuen Verdrahtung
müssen separat an der Maschine geprüft werden.

`all_outputs_zero` bleibt eine wörtliche Aussage über alle25PDO-Bytes. Sie
ist bei Alive=1 falsch. `actuators_off` erlaubt ausschließlich das Alive-Bit;
Enable, HOLD, Reset, Geschwindigkeit und Spindel/Kühlung zählen weiterhin
als gesetzte Aktorausgänge. Voraussetzungen für bestätigtes HOLD prüfen
deshalb weiterhin die tatsächlichen HOLD-Wörter je Achse.

## Netzwerk

**Netzwerk** ist eine Gruppe unter **Parameter**, neben Achsen und Referenz.
Sie zeigt Hostname, WLAN-Modus und SSID. Eine normale GUI-Sitzung kann diese
Werte speichern und das WLAN-Passwort gezielt ändern oder leeren. Diese
Aktionen sind unabhängig von der Bewegungsfreigabe „Bedienen“. Der
Admin-Schlüssel autorisiert technische Wartungszugriffe wie WLAN-OTA.
Die GUI überträgt beim Lesen weder Passwort noch Schlüssel. Die Werte stehen
in der privaten `Network.ini`. Der Eintrag `hostname=pipnc` im Abschnitt
`[network]` ergibt nach dem Neustart `pipnc.local`.

## GUI-Vertrag und Dateidienste

Die native UI-Policy liefert operationsbezogene `controller.permissions` und
`controller.diagnostics.primary`. Die GUI ergänzt lokale Transport-/Entwurfs-
bedingungen. Sie berechnet keine parallele Bus-/REF-Sicherheitsentscheidung.
Meldungen verlassen das Backend als Kennung mit fachlichen Zusatzdaten;
Texte und Locale liegen im GUI-Katalog. Auch NC-/Parameter-/Dateifehler und
Speicherquittungen verwenden diesen Vertrag.

Normale Dateimutationen haben eine eigene Reservation und stoppen den gesunden
Bus nicht. STOP und Owner-Heartbeat bleiben wirksam. Ein angenommener Commit
bleibt an Auftrag, Revision und Epoch gebunden; ein abgebrochener Browseraufruf
löst keinen automatischen Schreibretry aus. Firmware-Update und explizite
Buswartung bleiben davon getrennte Abläufe.
Die vollständige strukturelle Zuordnung steht unter
[Struktur und Zuständigkeiten](ESP32-P4-ARCHITECTURE-AUDIT.md).
