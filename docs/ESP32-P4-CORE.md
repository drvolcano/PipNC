# CORE, Anschaltung und Bedienung

Vertrag vom17.11.2026 für den ESP32-P4. Der Bereitstellungsnachweis steht im
[ESP-Stand](ESP32-P4.md); diese Beschreibung allein ist kein Hardwaretest.

Core und EtherCAT sind dauerlaufende Basisdienste. Die Verbindung der GUI zu
PipNC, der Zustand der Anschaltung, die Bedienhoheit und der NC-Ablauf sind
getrennte Zustände. „Online“ beschreibt ausschließlich die aktuelle Verbindung
der GUI zur Steuerung. „Offline“ erscheint im gleichen Feld mit rotem Hintergrund.
Die Bedientaste zeigt die Bedienfreigabe. Ein gesperrtes Bedienfenster beendet
keinen Basisdienst.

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
Meldungen und ihre Quittierung gehören nach CORE; CAT zeigt aktuelle Bus-/PDO-Daten.
Solange das Startereignis auf Bestätigung wartet, verweist die Statuszeile auf CORE.

## Bediensperre und STOP

Die Bediensperre gehört zur einzelnen Browser-Sitzung und verhindert ihre
neuen Bewegungsstarts. Sie erhält die native Bedienhoheit und deren Heartbeat.
Bereits akzeptierte Programmvorbereitung,
Programmlauf und Referenzfahrt laufen weiter. Menüs und Bearbeitung bleiben
mit ihren jeweiligen bisherigen Voraussetzungen verfügbar. Pause, STOP und
Ausschalten bleiben möglich; Fortsetzen ist ein neuer Bewegungsstart.
Ein eigener Handkontakt wird beim Sperren gezielt losgelassen.

NC-STOP verwirft Fahrt, Bezug und Bewegungs-/AUX-Anforderungen. Der gesunde EtherCAT-Zyklus und
seine native Überwachung laufen weiter. Wenn die Bedienverbindung abbricht oder
ihr Heartbeat abläuft, übernimmt der Worker den NC-STOP noch im fälligen Buszyklus.
Erst der ausdrückliche Wartungsauftrag
`master_stop` unter CAT beendet den Master und sperrt den automatischen
Wiederanlauf bis zu einem ausdrücklichen Start. Raw `/api/stop` bleibt dieser
Wartungsauftrag. Echte Bus-/Timing-/Counter-/Ausgangsinvarianten behalten ihre
native Fehlerabschaltung.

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

Hostname und WLAN stehen weiterhin ausschließlich in der privaten
`Network.ini` auf der SD-Karte. Unter `[network]` legt `hostname=espnc` den Namen
fest; WLAN steht unter `[wifi]`. Diese Werte sind derzeit nicht unter PAR
editierbar. Nach Dateiänderung ist ein Neustart erforderlich. Zugangsdaten
gehören weder in Firmwarequellen noch in Git.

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
