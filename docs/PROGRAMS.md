# Programme und G-Code

GEN erzeugt G-Code aus den eingegebenen Konturen, Werkzeugwerten und Vorschüben
und übergibt ihn an CODE. CODE zeigt die Bahn aus der Vorschau im Browser.
Der ESP32-P4 bereitet den tatsächlichen Lauf aus der Programmquelle und dem
bestätigten Maschinen- und Werkstückbezug vor.

GEN schaltet nach dem Anfahren auf Z0 für die Fräsbahn `G64 P0.002` ein.
Die Konturtoleranz beträgt 0,002 mm. Vor dem Rückzug setzt GEN mit
`G61` den Satzstopp. Tangentiale Übergänge kann der Planer ohne
Zwischenhalt auf der Originalbahn fahren.

- **Importieren** und **Exportieren** arbeiten mit Dateien am Endgerät.
- **Laden**, **Speichern** und **Löschen** unter CARD greifen auf `/GCODE`
  der SD-Karte zu. Laden öffnet die Datei im CODE-Editor des Browsers.
  Ein separater Startbefehl übergibt den Code zur Ausführung. Beim Löschen
  muss die ausgewählte Datei auf CARD ausdrücklich bestätigt werden. Schreiben
  auf CARD ist aus der normalen Bedienoberfläche im Stillstand möglich,
  auch bei gesperrtem „Bedienen“.
- HLP listet G-Code-Befehle und ihre Argumente. G2/G3 unterstützen Kreise und
  Helices in G17, G18 und G19. G61 fordert exakten Halt, G64 P eine
  Konturtoleranz. G52 setzt einen programmlokalen Versatz.
- [Unterprogramme](SUBPROGRAMS.md) erklären editierbare Konturwiederholungen.
  [Beispielprogramme](../examples/) liegen im Repository.

[Aufgaben des CORE und Sollwertpuffer](ESP32-P4-CORE.md#zuständigkeit-des-core)
