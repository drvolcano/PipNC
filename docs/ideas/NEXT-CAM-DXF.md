# Nächste CAM-Etappe: DXF-Flächen mit Tiefen

Benutzerentscheidungen04.11.2026 während der Simulationsentwicklung:

- Keine zusätzlichen externen Bibliotheken. Umfang dafür ausdrücklich reduzieren.
- STEP-/allgemeine3D-CAM-Anbindung vorläufig zurückstellen. Keine FreeCAD-/OCC-
  Installation oder Abhängigkeit aus der vorigen Ideendiskussion ableiten.
- Oft genügt eine2D-DXF mit gewünschter Frästiefe, beispielsweise das Lupus-Logo.
- Geschlossene Flächen möglichst automatisch erkennen; alternativ/einzelweise
  mit dem Finger auswählen. **Pro Fläche eine eigene Tiefe** wählen können.
- Bestehenden Werkzeug-/G-Code-/Vorschau-/Simulationskern weiterverwenden.

Vorgeschlagener einfacher Ablauf: DXF laden → erkannte Flächen anzeigen → Fläche
antippen (amber) → Tiefe/Bearbeitung/Werkzeug zuordnen → Bahn erzeugen/prüfen.
Mehrere Flächen dürfen gemeinsame Werte erhalten, Einzelzuordnung bleibt möglich.
Innenkonturen als Aussparungen erhalten. Offene/mehrdeutige oder nicht unterstützte
Umrisse sichtbar melden. Kein stilles Schließen, Verbinden oder Füllen unklarer
Geometrie. Formatumfang und Toleranzen vor Implementierung ausdrücklich festlegen;
kein pauschales Versprechen beliebiger DXF-Varianten.

Die bestehende Lupus-Demo ist ein nachvollziehbares Beispiel mit einem speziellen
stdlib-Generator, **noch kein allgemeiner interaktiver DXF-Import**.
Diese Notiz ist der kommende CAM-Auftrag/Entwurf. Im aktuellen Arbeitspaket wird
zuerst die virtuelle Programmausführung abgeschlossen, keine STEP-/DXF-Funktion
als bereits implementiert darstellen.
