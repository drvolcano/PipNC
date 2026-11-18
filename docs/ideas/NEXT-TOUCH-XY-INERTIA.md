# Touchentwurf: überlagerte Ellipsen und optionaler Schwung


Verbindlicher Entwurfsstand nach Benutzerpräzisierungen und Bildvorlage vom
05.11.2026. Frühere Auslegungen als nebeneinanderliegende Kugeln, parallele
Latitude-Ringe oder nur teilweise/komplett Amber gefärbte Kugeln sind überholt.

## Darstellung und Geometrie

Ein gemeinsames XY-Feld neben einer separaten Z-Fläche. Zwei unabhängig
rotierende Bogenfamilien liegen auf genau derselben Kugelkontur:

- X: senkrechte Ellipsenbögen, die oben/unten zusammenlaufen; Rotation um die
  vertikale Bildschirmachse (Ry). So zeigt es die vom Benutzer gelieferte
  Bildvorlage. Horizontales Wischen steuert X.
- Y: waagerechte Ellipsenbögen, die links/rechts zusammenlaufen; Rotation um
  die horizontale Bildschirmachse (Rx). Vertikales Wischen steuert Y.
- Nur das aktive System dreht sich. Vorderseite orthografisch projizieren,
  Rückseite am Horizont verbergen, keine verbindenden Rückseitenlinien.
 24 theta-Werte liefern ungefähr zwölf sichtbare Bögen je Familie.
- Alle Bögen bleiben normal grün. Ausschließlich die kurzen äußeren Achsenstummel und der zugehörige
  X-/Y-Buchstabe werden Amber, auch während Auslauf/Bremsung bis zum
  Ist-Stillstand. Die zwischenzeitliche innere Amber-Achslinie wurde auf
  Benutzerwunsch wieder entfernt. Keine Grad-/Teilstriche im Inneren und
  keine Abdunklung inaktiver Elemente. Die Stummel markieren die tatsächliche
  Drehachse: bei X oben/unten, bei Y links/rechts. Buchstaben und Vorzeichen
  behalten ihre bisherige Fahr-/Wischachsen-Zuordnung; nur die Stummel-
  Farbzuordnung ist dazu ausdrücklich vertauscht.
- Z behält rollende Rillen und eine aktive Schienenmarkierung. Der breite
  waagerechte Fingerpositionsmarker wurde auf Benutzerwunsch entfernt.

Einheitskugel-Parametrisierung, jeweils u=-pi/2…pi/2:
X=(cos(u)sin(theta), sin(u), cos(u)cos(theta));
Y=(sin(u), cos(u)sin(theta), cos(u)cos(theta)).
Die jeweiligen Bogenendpunkte bleiben bei Rotation an der Drehachse stehen.

## Eingabe, visuelles Gefühl und Interlock

Erste eindeutige Bewegung ab3px wählt X oder Y. Andere Richtung verwerfen,
keine diagonale Fahrt. Achswechsel erst nach tatsächlichem Ist-Stillstand,
dann Fingeranker neu setzen; Wechsel auch ohne Abheben möglich. Während
XY-Fahrt ist Z gesperrt und umgekehrt. Vor einer späteren Live-Integration
muss dies der ausgewählte Controller bestätigen, nicht eine lokale Schätzung.

Benutzer hat anschließend ausdrücklich „Kugel greifen – Linie folgt Finger“
gewählt, um die sinusförmige orthografische Projektion auszugleichen. Es gilt
keine feste Winkel-pro-Pixel-Übersetzung mehr: Beim Greifen werden Kugelmitte,
Radius und die Querkoordinate des Greifpunkts festgehalten. Für X wird der
Drehwinkel aus asin(x/rho) mit rho=sqrt(R²-y0²) berechnet, für Y entsprechend
mit festem x0 und nach oben positiver y-Koordinate. Differenzen der Winkel
halten den gewählten Oberflächenpunkt auf der gesteuerten Fingerkoordinate.
Querbewegung bleibt unter der Achssperre wirkungslos.

Rand→Rand des lokalen sichtbaren Kreisquerschnitts ergibt weiterhin180°,
auch bei anderer Browsergröße. Die frühere feste180°-Zuordnung über die gesamte
rechteckige Feldbreite war zu langsam; die spätere konstante Zuordnung über den
Kugeldurchmesser konnte eine Linie wegen der Projektion ebenfalls nicht genau
unter dem Finger halten. Letztere wurde durch den Greifpunkt ersetzt.

Neue Griffe starten innerhalb der sichtbaren Kugel. Am Rand auf die Kontur
begrenzen und weiteren Weg verwerfen, ohne Umkehr-Totweg. Ein Tap während des
Auslaufs fordert auch außerhalb der Kugel im Bedienelement Bremsen an.
Visueller Auslauf startet mit der tatsächlich gemessenen Winkelgeschwindigkeit
des Greifens. Z bleibt direktes pixelbasiertes Scrollen, ohne Querpositionsmarker.
Die Grafik ist ein virtuelles Bedienelement, keine zusätzliche Istpositions-
anzeige; echte Positionen gehören ausschließlich in die DRO.

Fahrmodell getrennt mit0,001mm/px × Multiplikator1/10/100, Filter10ms,
A+/A−100mm/s² und50mm/s begrenzt. Im Prototyp sind das virtuelle Bewegungen.

## Optionaler Schwung

Benutzer hat ausdrücklich bestätigt: Trägheit soll **Grafik UND spätere
Maschinenfahrt** betreffen. Nach Wischen/Loslassen endlich auslaufen lassen,
um längere Wege mit einem Schub zurückzulegen. Erneuter Tap auf XY/Z fordert
Soll-V0 an, bricht den Auslauf ab und bremst mit der Rampe. Physischer
Stillstand folgt verzögert; bis dahin keine andere Achse freigeben. Kurzer
Bremstap darf keinen neuen Auslauf starten. STOP fordert ebenfalls Bremsen.

Entwurfswerte: Trägheit AUS; Auslauf1,5s, einstellbar0,2…5s. Auslauf linear
abklingende frische Soll-V; keine neue Trägheit aus stillstehender/alter Probe.
Grafik nimmt die frische Finger-px/s als Start, endet nach Tap entsprechend
dem begrenzten Ist-Bremsfortschritt. Das sind Entwurfswerte ohne Hardwareprüfung.

Späterer echter Schwung muss als explizit zugelassener endlicher Serverauftrag
laufen: Token/Owner/Epoch, native/Testgrenzen, Bremsreserve und STOP/Fehlerpfade
erhalten. Ein altes WebSocket-Ereignis darf keinen Auslauf nachträglich starten;
Owner-/Verbindungsverlust ist kein neuer Freilaufauftrag.

## Test

Der virtuelle Touch-Entwurf liegt bei den [Frontend-Testdaten](../../tests/frontend/touch-xy-interlock-study.html).
