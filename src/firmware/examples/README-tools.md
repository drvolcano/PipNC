# Eine Datei je Werkzeug

Der SD-Ordner `/Tools` enthält je Werkzeug genau eine Datei `T0001.json` bis `T9999.json`. Die Nummer im Dateinamen und im JSON muss identisch sein. Die vorhandene GUI zeigt weiterhin die nach Werkzeugnummer sortierte Werkzeugliste.

Die drei Dateien im Beispielordner `Tools` bilden einen vollständigen gültigen Beispielsatz. Dies sind **Beispielwerkzeuge**, keine aus der Maschine übernommenen Daten. Vor einem Austausch bestehende Dateien sichern; zum Übernehmen darf der EtherCAT-Master nicht laufen. Diese Anleitung löst keine Geräteaktion aus.

Eine Werkzeugdatei hat genau diese vier Felder:

```json
{
  "number": 1,
  "name": "Bohrer 4 mm",
  "diameter": 4,
  "diameter_correction": 0
}
```

`number`: ganze Zahl 1 bis 9999, eindeutig. `name`: 1 bis 80 gültige Unicode-Zeichen ohne Steuerzeichen. `diameter`: 0,001 bis 1000 mm; `diameter_correction`: −10 bis +10 mm. Auch die Summe muss 0,001 bis 1000 mm betragen. Der wirksame Durchmesser wird berechnet und nicht zusätzlich gespeichert. Endliche Zahlen werden beim Speichern mit 17 signifikanten Stellen ausgegeben.

`index.json` enthält ausschließlich Metadaten:

- `version`: `1`.
- `selected_tool`: eine vorhandene Werkzeugnummer oder `null` für freie Durchmessereingabe. Das führt keinen Werkzeugwechsel aus.
- `revision` und `content_sha256`: jeweils 64 kleine Hexadezimalzeichen. Keine Werkzeugdaten stehen im Index.

Die Firmware berechnet den kanonischen Inhaltsdigest aus allen Werkzeugen und der Auswahl. Stimmt er mit `content_sha256` überein, gilt die gespeicherte Revision. Dadurch bleibt bei unveränderter Migration aus `Tools.json` auch die bisherige Compiler-/G41-Dokumentkennung erhalten. Nach einer gültigen manuellen Änderung einer T-Datei oder Auswahl liefert das Lesen eine neue Inhaltsrevision; das nächste GUI-Speichern aktualisiert die Metadaten. Durchmesser und Auswahl werden dabei nicht stillschweigend ersetzt.

Höchstens 200 Werkzeuge, pro T-Datei 2 KiB, Index 4 KiB, kanonischer Gesamtinhalt 128 KiB. Andere Dateien, Unterordner, Links oder widersprüchliche Nummern im Ordner werden abgelehnt. Deshalb diese README **nicht** in den SD-Ordner `/Tools` kopieren.

# Migration und unterbrochenes Speichern

`tools_read` liest eine vorhandene alte `Tools.json` ohne Schreibnebenwirkung. Erst ein ausdrücklich ausgelöstes `tools_save` unter dem mutierenden Dateilock bei geschlossenem Master migriert den Bestand. Die alten Werte, Auswahl und bisherige Reihenfolge bleiben erhalten. Dazu müssen die vier gespeicherten Werkzeugfelder übergeben werden; das berechnete API-Feld `effective_diameter` gehört nicht in die Datei oder Save-Anfrage.

Speichern baut den vollständigen Satz in `/Tools.tmp` auf, synchronisiert und liest jede Datei exakt zurück, prüft den aggregierten Satz, tauscht über `/Tools.bak` aus und prüft den übernommenen Satz erneut. `Tools.json` wird erst nach diesem erfolgreichen Rücklesen entfernt. FAT bietet dabei **keine Stromausfall-Atomik** über mehrere Umbenennungen.

Zurückgebliebene `.tmp`/`.bak`-Bestände oder gleichzeitig vorhandene `Tools` und `Tools.json` blockieren gewöhnliches Lesen und Speichern. Nichts wird automatisch zusammengeführt oder aus `.tmp` übernommen. Ein Cleanupfehler bedeutet eine unvollständige Migration, auch wenn der neue Ordner bereits geschrieben ist.

Die vorhandene explizite Recovery-Funktion kann einen gültigen aktuellen Bestand behalten oder bei fehlendem aktuellen Bestand genau ein gültiges Backup zurückholen. „Behalten“ wählt den validierten neuen `Tools`-Ordner, falls zugleich eine alte `Tools.json` zurückgeblieben ist; sonst bleibt die gültige `Tools.json`. Unbekannte Dateien werden nicht gelöscht und müssen separat geklärt werden. Es gibt keinen automatischen Wiederholungs- oder Boot-Migrationslauf.
