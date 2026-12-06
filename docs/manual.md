# Bedienung

[Dokumentationsübersicht](README.md)

## Von Hand fahren

MAN zeigt die Achsen und bietet Tippbetrieb per Taste. Mehrere Achsen lassen
sich gleichzeitig tippen. TOUCH bedient X/Y über die Kugel und Z über die
Schiene daneben. Für diagonale Bewegung an der Kugel **XY gleichzeitig** wählen.
Maschinenspezifische Parameter stehen unter PAR. Vor Bewegungen die
Bedienfreigabe mit **Bedienen** übernehmen. Mit **Ref.** die Referenzfahrt
starten und danach bei Bedarf unter POS den Werkstücknullpunkt setzen. Die
[Koordinaten und POS-Grenzen](OPERATOR-COORDINATES.md) gelten auch für Programme.

Die Bediensperre verhindert den Start neuer Bewegungen. Ein laufendes Programm
läuft weiter. STOP ist weiterhin verfügbar.

## Werkzeuge und Programme

TOOL speichert Werkzeugnummer, Name, Durchmesser und Durchmesserkorrektur.
GEN legt die Bearbeitung an und übergibt G-Code an CODE. Dort lässt sich der
Code bearbeiten, die Bahn prüfen und beim Fahren die aktuelle Zeile verfolgen.
CODE importiert und exportiert Dateien am Endgerät. Laden, Speichern und
Löschen auf der SD-Karte erfolgen in CARD. [Programmdateien und Befehle](PROGRAMS.md)

## Diagnose

Die gemeinsame Statuszeile zeigt den Maschinenzustand, etwa die laufende
Referenzfahrt oder die aktuelle Programmzeile. **Quittieren** erscheint bei
quittierbaren Meldungen im Bedienbereich oben. CORE zeigt den Steuerungszustand
und die Zyklusdaten. CAT zeigt den EtherCAT-Bus und die Ein- und Ausgänge der
Klemmen. HLP ist die Befehlsreferenz.
