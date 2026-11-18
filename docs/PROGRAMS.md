# Programme und G-Code

GEN erzeugt G-Code aus den eingegebenen Konturen, Werkzeugwerten und Vorschüben
und übergibt ihn an CODE. CODE zeigt die Bahn aus der Vorschau im Browser.
Der ESP32-P4 bereitet den tatsächlichen Lauf aus der Programmquelle und dem
bestätigten Maschinen- und Werkstückbezug vor.

- **Importieren** und **Exportieren** arbeiten mit Dateien am Endgerät.
- **Laden** und **Speichern** unter CODE greifen auf `/GCODE` der SD-Karte zu.
- HLP listet G-Code-Befehle und ihre Argumente. G2/G3 unterstützen Kreise und
  Helices in G17, G18 und G19. G61 fordert exakten Halt, G64 P eine
  Konturtoleranz. G52 setzt einen programmlokalen Versatz.
- [Unterprogramme](SUBPROGRAMS.md) erklären editierbare Konturwiederholungen.
  [Beispielprogramme](../examples/) liegen im Repository.

[Bewegungsplanung](ESP32-P4-STREAMING-PLAN.md)
