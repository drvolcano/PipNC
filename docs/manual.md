# Bedienung

## Von Hand fahren

MAN zeigt die Achsen und bietet Tippbetrieb. TOUCH bedient X/Y über die Kugel.
Maschinenspezifische Parameter stehen unter PAR. Vor Bewegungen die
Bedienfreigabe übernehmen. Mit REF die Referenzfahrt starten und danach bei
Bedarf unter POS den Werkstücknullpunkt setzen. Die
[Koordinaten und POS-Grenzen](OPERATOR-COORDINATES.md) gelten auch für Programme.

Die Bediensperre verhindert den Start neuer Bewegungen. Ein laufendes Programm
läuft weiter. STOP ist weiterhin verfügbar.

## Werkzeuge und Programme

TOOL speichert Werkzeugnummer, Name, Durchmesser und Korrektur. GEN legt die
Bearbeitung an und übergibt G-Code an CODE. CODE bearbeitet und prüft die Bahn
und zeigt den aktuellen Programmablauf. [Programmdateien und Befehle](PROGRAMS.md)
beschreiben die verfügbaren Funktionen.

## Diagnose

Die Statuszeile zeigt die aktuelle Meldung. CORE listet Steuerungszustand und
Quittierungen. CAT zeigt den EtherCAT-Bus und die Ein- und Ausgänge der Klemmen.
HLP ist die Befehlsreferenz.
