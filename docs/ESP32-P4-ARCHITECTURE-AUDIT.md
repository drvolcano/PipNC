# Struktur und Zuständigkeiten: PipNC auf ESP32-P4

Stand18.11.2026, bereitgestellter Stand0.3.26/UI12. Das strukturelle Audit umfasst
Browser, Webtransport, Dateidienste, NC-Laufzeit und EtherCAT-Anschaltung.
Eindeutig reproduzierte Fehler wurden im selben Arbeitsstand behoben.
Dieser Text hält die daraus entstandenen Verträge fest.

## Zuständigkeiten

| Bereich | Zuständigkeit |
| --- | --- |
| Browser | Darstellung, Sprache, Entwürfe, GEN, optionale Bahnzeichnung und lokale Transportfrische |
| CORE | NC-Zustand, Bedienhoheit, Befehlsannahme, Sperrgründe, Ereignisse und Quittierung |
| CPU0-Dienste | Dateien, verbindliche G-Code-Prüfung, rollierender Planungsvorlauf und Webtransport |
| CPU1-Regelung | Zyklus-, Auftrags-, Frische- und Grenzprüfung sowie Reglerausgabe |
| EtherCAT | Buszustand, Prozessabbilder, Teilnehmer und Startup-Parameter |
| Dateischicht | Validierter Inhalt, Revision, Commit und Wiederherstellungsbedarf |

Native Befehlsprüfungen bleiben unabhängig von der GUI maßgeblich. Die GUI
verwendet die nativen, operationsbezogenen `controller.permissions` samt
Sperrgrund. Sie ergänzt lokale Bedingungen wie Verbindungsfrische, offenen
Entwurf und gültigen Bedienkontakt. Sie deutet keine PDO-Bits als eigene
Maschinenfreigabe um. Die250-ms-Anzeigefrische lockert keine kürzeren nativen
Auftrags- oder Echtzeitgrenzen.

## Unabhängige Lebenszyklen

Core und EtherCAT sind Basisdienste. Seitenwechsel, Eingabes­perre und normales
Speichern stoppen sie nicht. Die Eingabesperre verhindert neue Bewegungsstarts;
ein bereits angenommener Ablauf behält seine Bedienlease und läuft weiter.
STOP bleibt erreichbar.

Der CORE führt getrennte aktive und quittierpflichtige Sperrgründe. BOOT und
Busausfall bleiben bis zur zulässigen Quittierung erhalten. Extern quittierte
Abschaltbedingungen folgen ihren Eingängen. Ein Busfehler kann einen laufenden
Auftrag verwerfen; Webserver und Diagnose bleiben erreichbar. Nach Buswiederkehr
läuft die Anschaltung automatisch wieder an. Alte Bewegung, Referenz,
Bedienhoheit und Ausgangsanforderungen werden dabei nicht wiederhergestellt.
Ein ausdrücklich angeforderter Wartungsstop hält den Bus geschlossen.

Eine Dateispeicherung hat eine eigene Reservation. Sie verlangt den passenden
Auftrags-/Stillstandszustand, verwendet jedoch keinen Firmware-Updatezustand
und benötigt keinen Masterstop. Heartbeats, STOP und Zyklusüberwachung bleiben
wirksam. Abschluss und Konfigurationsübernahme prüfen Reservation, Revision
und Epoch. Fehlgeschlagene Speicherung ersetzt keine validierte RAM-Konfiguration.
Ein später Konfigurationsabschluss überschreibt keine neuere Wartungsreservation.

## Meldungen und Diagnose

Die native Laufzeit liefert die primäre Maschinendiagnose einmal als
`controller.diagnostics.primary`: Kennung, Zusatzdaten, Quelle und Schwere.
Die GUI zeigt sie in der gemeinsamen Statuszeile. Lokale Transport- und
Entwurfshinweise ergänzen diese Anzeige. Technische Ereignisdetails und
Quittierung stehen unter CORE; ein identischer Fehlertext erscheint dort
nicht nochmals als wechselnder Absatz.

Backend und Browser tauschen strukturierte Meldungen aus: `{id,params}`.
Ablehnungen verwenden `{ok:false,message:{id,params}}`. CPU0-Validierung und
Dateidienste liefern einen begrenzten `PipNcDiagnostic`; Echtzeit-/Busursachen
verwenden den kleineren `P4Message`. Beide haben dasselbe äußere Format.
Zusatzdaten enthalten etwa Achse, Zeile, Objektadresse, Grenzwert, errno,
SDK-Ergebnis oder Allokationsgröße. Sie enthalten keine übersetzten Sätze oder
Netzwerkgeheimnisse. Texte und Zahlenformatierung gehören in den GUI-Katalog.

## Datenkanäle

| Kanal | Inhalt und Verhalten |
| --- | --- |
| Livebasis über WebSocket | Kleine gemeinsame Zustandsbasis, Sequenz und Epoch; höchstens ein unbestätigter Zustand je Verbindung |
| Bestellter Seitenzusatz | CAT: Bus/PDO/Startup; CORE: Regler/Planer/Verbindungen; PAR/POS/TOOL/CODE: ihre spezifischen Nutzdaten |
| Kurze Bedienung über WebSocket | Bedienkommandos sowie ausdrücklich angekündigte Pause/Fortsetzen/Abbruch/Override; keine Quelle oder Dateiarbeit |
| Separater HTTP-Dateikanal | G-Code, Werkzeugdateien, Parameter, Compile und andere große Antworten; begrenzte Übertragungsstücke |

MAN, TOUCH, GEN und HLP benötigen ausschließlich die gemeinsame Livebasis.
Ein Zustands-ACK erteilt lediglich Anzeigekredit. Es erneuert keine Bedien-
oder Bewegungslease. Veraltete Sequenzen, Epochs und Sitzungen erteilen keine
neue Berechtigung.

Der Browser reserviert höchstens einen Dateiaustausch. Nur idempotente
Ansichtsabrufe dürfen begrenzt vorgemerkt oder zusammengefasst werden. Ein
Seitenwechsel verwirft überholte Abrufe. Schreib- und Bewegungsaufträge werden
weder aufgereiht noch automatisch wiederholt. STOP und kurze Ablaufkommandos
bleiben vom großen Dateiaustausch unabhängig.

Eine Speicherquittung bezeichnet den tatsächlichen Commit. Ihre vollständige
Antwort wird vor der Mutation reserviert. Ein Cleanupbedarf nach erfolgreichem
Commit bleibt ein gespeicherter Stand mit eigener Meldung. Ein exakt gebundener
Commit darf den durch ihn ausgelösten Epochwechsel überstehen; er übernimmt
keine veralteten Tabellen, Entwürfe oder Bedienhoheit. FAT-Speicherung wird nicht
als beliebig stromausfallsicher ausgegeben.

## Seiten und Begriffe

| Seite | Inhalt |
| --- | --- |
| MAN / TOUCH | Manuelles Verfahren und Bedienkontakt |
| POS | Gespeicherte Positionen, Nullpunkte und Arbeitsgrenzen |
| GEN | Konturen und browserseitige NC-Erzeugung |
| CODE | NC-Quelle, SD-Dateien, native Prüfung, Zeichnung und Lauf |
| TOOL | Werkzeuge und deren Dateien |
| CAT | EtherCAT-Teilnehmer, rohe PDOs, Startup-Parameter und Buswartung |
| CORE | Software-/NC-Zustand, Ereignisse, Quittierung, Regler, Planer und GUI-Verbindungen |
| PAR | Parameter und Netzwerkkonfiguration |
| HLP | Befehlsreferenz mit Syntax und Beispielen |

„Online“ bezeichnet die aktuelle GUI-Verbindung zur Steuerung. EtherCAT gilt
erst bei bestätigtem OP und frischen Prozessdaten als laufend. Eine laufende
Verbindungssuche ist kein laufender Bus. „Gestoppt“ bezeichnet einen gestoppten
NC-Ablauf, keinen nicht erreichbaren Webserver. „Importieren/Exportieren“
bezieht sich auf das Endgerät; „Laden/Speichern“ auf die SD-Karte.

## Statisches Layout

Header, gemeinsame Statuszeile, Laufleiste und Diagnoseflächen behalten ihren
Platz. Werte wechseln innerhalb reservierter Flächen. Listen und Tabellen
scrollen intern; lange Meldungen verändern nicht die Lage der Nachbarflächen.
Ein wartender Seitenzusatz oder Timeout erhält die letzte sichtbare Geometrie
und zeigt zentral „Verbinde…“. Alte Werte erhalten dadurch keine neue Gültigkeit.
Zusätzliche Daten werden nach passender Seiten-/Epochbindung übernommen.

Die Browserprüfung umfasst0…4 Verbindungen, gesunden Bus und Busfehler,
fehlenden Bezug, Programmstart sowie CAT-Kategorien und Verbindungswartezeit.
CORE-Flächen verschoben sich in den geprüften Zustandswechseln nicht. CAT-Kopf,
Kategorien und Aktionen behalten beim Kategorienwechsel ihre Position;
der bewusst gewechselte Tabelleninhalt darf unterschiedlich lang sein.
Unbekannte Geschwindigkeiten werden als „—“ dargestellt und lösen keinen
Renderfehler oder erfundene0 aus.

Die Compilerarbeitsdaten liegen in einem pro Auftrag besessenen Heapkontext.
Der echte SDK-Build begrenzt einzelne Compilerframes auf4096Byte und erzeugt
Stackbelege. Das schließt den am Gerät gefundenen0.3.25-Stacküberlauf; Taskstacks,
Parsergrenzen und Bewegungsprüfungen bleiben unverändert.

## Praktische Grenzen der Abnahme

Offlineprüfungen decken echte C-/JS-Implementierungen, Zustandsübergänge,
Parser, Parameter, Speicherfehler und Transportabbrüche ab. Ein Browserfixture
ist kein Nachweis für EtherCAT-Echtzeit unter Last oder mechanische Genauigkeit.
Die Geräteprüfung dieses Arbeitsstands erfolgt mit abgestecktem EtherCAT im
Büro. Physisches Referenzieren und Fahrten werden daraus nicht abgeleitet.
