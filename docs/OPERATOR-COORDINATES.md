# Koordinaten und POS

Von der Bedienseite aus zeigt X+ nach rechts, Y+ nach hinten und Z+ nach oben.
REF setzt den Maschinenbezug gemäß `Machine.ini`. Für die gespeicherte
Haase-Konfiguration ist die Suchfolge Z+ → Y− → X+. An der Referenz stehen
die Maschinenkoordinaten X400, Y0 und Z125 mm.

- Maschinenkoordinaten beziehen sich auf die Referenzfahrt. Werkstückkoordinaten
  ergeben sich aus Maschinenkoordinaten abzüglich des gewählten Nullpunkts.
- Unter POS setzt ein Klick auf A–F den gespeicherten XYZ-Punkt als
  Werkstücknullpunkt. Ein Klick auf „−“ entfernt die Versätze aller Achsen.
- POS speichert absolute Werte. Die gesetzten Min-/Max-Werte bleiben auch
  gültig, wenn die Achse beim Setzen außerhalb liegt. Bewegungen prüfen die
  bestätigten Grenzen zur Laufzeit.

[Konfiguration und SD-Dateien](ESP32-P4.md#getrennte-konfiguration-und-nutzdaten-auf-sd)
