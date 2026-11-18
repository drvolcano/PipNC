# Editierbare Unterprogramme und Pattern

GEN verwendet Unterprogramme für wiederholte Konturen. In CODE lässt sich die
gemeinsame Kontur an einer Stelle ändern.

## Was erzeugt wird

Eine Bearbeitung steht genau einmal hinter `O100`, endet mit `M99` und bezieht
sich auf ihren lokalen Mittelpunkt. Das Hauptprogramm setzt für jede Position
den Versatz und ruft die Bearbeitung auf. Für zwei Positionen sieht der Aufbau
so aus (Rechenbeispiel, kein freigegebener Maschinenlauf):

```gcode
G21 G90 G17 G91.1 G94
G0 Z5
G52 X0 Y0
M98 P100
G52 X30 Y0
M98 P100
G52 X0 Y0
M2

O100
G0 Z5
G0 X4 Y0
G1 Z0 F60
G2 I-4 Z-1 F120
G2 I-4 F240
G0 Z5
M99
```

Das Beispiel steht in [subprogram-pattern.nc](../examples/subprogram-pattern.nc).
Der Zyklengenerator erzeugt in O100 weiterhin die vollständige Kontur- oder
Ausräumbearbeitung mit allen Tiefenlagen. Wiederholte Körper werden nicht
kopiert; je weiterer Rasterposition kommen nur Kommentar, G52 und M98 hinzu.
Zustellungen/Tiefe werden innerhalb O100 zunächst weiterhin ausgeschrieben.

Das Rezept [circle-grid.json](../examples/circle-grid.json) erzeugt
sechs Aufrufe und einen gemeinsamen O100-Körper. Export und erneuter Import
verwenden dieselbe Syntax und ergeben dieselbe Geometrie. Die API
`plan_cycle(shape,cut,repeat,start=...)` bleibt unverändert. Der erzeugte Text
endet nun als vollständiges Hauptprogramm mit M2; dessen zwei Ausgänge-aus-
Ereignisse bleiben in `Program.instructions`. Kein automatischer Spindelstart.

## Unterstützter Umfang

- `O1` als optionale Kennung der ersten Hauptprogrammzeile.
- `M2` oder `M30` beendet das Hauptprogramm. Anschließend dürfen ausschließlich
  Unterprogrammdefinitionen und gegebenenfalls das abschließende `%` folgen.
- `O100` als alleinige Kennungszeile, anschließend Bearbeitung, schließlich
  `M99` als alleiniger Rückkehrbefehl. Kommentare sind erlaubt; an M99 darf
  optional die gewöhnliche N-Zeilennummer stehen. O steht ohne N-Zusatz.
- `M98 P100` ruft O100 einmal auf. `M98 P100 L3` ruft es dreimal auf;
  `L0` überspringt die Ausführung. Ganze L-Werte von 0 bis1000, O/P von1 bis9999.
- Aufruf- und Rückkehrblöcke enthalten keine zusätzlichen Fahr-/Schaltbefehle.
- Alle Unterprogramme stehen in derselben Datei nach Hauptprogramm-Ende.
  Sie können sich gegenseitig aufrufen, unabhängig von ihrer Definitionsreihenfolge.
- Maximal10 Aufrufebenen; keine direkte oder indirekte Rekursion. Doppelte
  Kennungen, fehlende Definitionen und M99 außerhalb eines Unterprogramms sind
  Fehler, auch in unbenutzten Definitionen bzw. bei L0-Aufrufen.
- Kein externes Nachladen, M97, Sprung auf N-Zeilen, IF/WHILE/GOTO, Variablen oder
  Argumentübergabe. M99 im Hauptprogramm erzeugt insbesondere keine Endlosschleife.

F, G90/G91, Einheiten, Spindel/Kühlung und G52-Zustand gelten innerhalb eines
Compiles gemeinsam für Haupt- und Unterprogramme. Ein Unterprogramm stellt
beim Rücksprung diese Modi nicht automatisch wieder her. Bei L3 muss man daher
beispielsweise bewusst wissen, ob absolute Ziele wiederholt werden oder G91-
Wege sich aufsummieren. Ein einfaches Beispiel für drei 10-mm-Schritte:

```gcode
M98 P100 L3
M2
O100
G91 G1 X10 F100
G90
M99
```

Ergebnis X10, X20, X30 bei Start X0. Das Zurückstellen auf G90 am Ende wird bei
jedem neuen Aufruf durch das explizite G91 am Körperanfang wieder überschrieben.
Der Generator schreibt seine Modi ebenfalls ausdrücklich in den Körper.

## G52 ist ein programmlokaler Koordinatenversatz

`G52 X30 Y20` legt die Lage des lokalen Nullpunkts im übergebenen Werkstück-
Koordinatensystem fest. Es fährt **nicht** und setzt weder Maschinen- noch
gespeicherten Werkstücknullpunkt. `G0 X0 Y0` adressiert anschließend den
Werkstückpunkt30/20; bei G91 bleiben relative Wege unverändert. I/J bleiben
inkrementelle Abstände vom tatsächlichen Bogenstartpunkt.

G52 ist eine eigene Zeile mit ausschließlich X und/oder Y. Werte entsprechen
den aktiven G20/G21-Einheiten, sind auch unter G91 absolute Versatzwerte und
werden nie zu einem früheren G52 addiert. Nicht angegebene Versatzachsen bleiben
erhalten. `G52 X0 Y0` hebt beide auf. Z-Versatz wird hier bewusst nicht unterstützt.

Jeder `compile_gcode()` beginnt mit Versatz0/0 und eigenem Modalzustand.
Innerhalb eines Aufrufs gesetztes G52 bleibt nach M99 bis zum nächsten G52
wirksam; es ist kein automatisch zurückgesetzter Stack. Die fertig berechneten
Bewegungen liegen bereits im ursprünglichen Werkstück-Koordinatensystem.
Die spätere Live-Ausführung darf G52 **nicht nochmals anwenden**. Ein abgebrochener
oder verworfener Compile verändert keinen globalen Maschinen-/Werkstückzustand.

## Auflösung und Grenzen

Vor der Geometrieberechnung werden Definitionen eingelesen und Aufrufgraph,
Zyklen, Tiefe und Expansionsgröße geprüft. Danach gehen die aufgelösten Blöcke
mit unveränderten Quellzeilen durch denselben Modal-/Geometrieinterpreter.
Bei einem Ausführungsfehler im Körper nennt die Meldung zusätzlich die
Aufrufzeile, O-Kennung und Wiederholungsnummer. Bewegungen behalten die
ursprüngliche Körperzeile in `source_line`.

Standardgrenzen:2 Millionen Textzeichen,4096 Zeichen pro Zeile,100000 eingelesene
Quellblöcke und100000 aufgelöste Blöcke/Aufrufschritte sowie100000 geometrische
Anweisungen. Selbst leere Unterprogramme und rein modale Wiederholungen
verbrauchen das Auflösungsbudget. Limits sind als `max_blocks`,
`max_instructions`, `max_call_depth` absenkbar; Tiefe kann nicht über10 erhöht
werden. Es wird entweder ein vollständiger `Program` zurückgegeben oder ein
Fehler; niemals ein teilweise akzeptierter Job.

Anschließend können `bounds()` und `check_bounds()` weiterhin die vollständige
Bahn einschließlich aller verschobenen Wiederholungen und Kreisextrema prüfen.
Zeit-/Schrittplanung und Live-Jobmodell bleiben getrennte offene Arbeit.

## Reproduzieren

Die Syntax lehnt sich an
[numerische M98/M99-Programme](https://linuxcnc.org/docs/stable/html/gcode/o-code.html#_fanuc_style_numbered_programs)
und [lokale G52-Versätze](https://linuxcnc.org/docs/stable/html/gcode/coordinates.html#_the_g52_command)
an. PipNC unterstützt einen festgelegten Teilumfang, keine allgemeine Fanuc-,
LinuxCNC- oder GRBL-Kompatibilität. Anders als LinuxCNC muss eine aufgerufene
Definition hier nicht hinter ihrer Aufrufzeile stehen, solange sie nach dem
Hauptprogramm-Ende definiert ist. Es gibt keine persistenten G52/G92-Register.
