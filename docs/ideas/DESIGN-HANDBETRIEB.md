# Grafischer Handbetrieb – Entwurf vom 01.11.2026

## Aktuelle Benutzerentscheidungen

- Abschließende Auswahl nach Vergleich: **nur Draufsicht** als grafische
  Handansicht. Benutzer: „ich würde bei der Draufsicht bleiben“, Iso sehe cool
  aus, habe aber eigene Probleme. Die zuvor erwogene optionale Iso-Umschaltung
  entfällt. Der Vergleichsprototyp bleibt als Entwurfshistorie erhalten.
- Die Maschine darf schematisch sein. Im verworfenen Iso-Entwurf war der Detailgrad:
  Nuttisch, Portal, X-Schlitten, Spindel und Werkzeug; keine naturgetreue CAD-Kopie.
- Alle Istpositionen oben über den Bedienelementen; Werkstück und Maschine
  getrennt erkennbar. Relativer Werkstückwert groß, Maschinenwert klein darunter;
  Benutzer bestätigt diese Hierarchie ausdrücklich. Neuester Platzwunsch für
  Querformat: je Achse **Achsentaste X / relativer Wert** in einer Zeile,
  Maschinenwert grün in der Zeile darunter, **ohne M-Symbol oder weitere
  Beschreibung**. Neuester Stand ersetzt die separaten0-Tasten vollständig:
  **X/Y/Z sind selbst44×44-Tasten**, mit kleiner zustandsabhängiger Beschriftung
  darunter. Relativwert ungleich0: Taste setzt Werkstücknull, Hinweis **nullen**.
  Bereits0: Taste löscht den Offset, Hinweis **lösen**; danach Relativ=Maschine.
  Keine Wiederherstellung eines früheren Offsets, keine Bewegung oder Änderung
  der Maschinenkoordinate. Als0 gilt der auf drei Nachkommastellen sichtbare
  Nullbereich (Betrag<0,0005 mm). Aktion bei laufender Demo-Fahrt ignorieren.
  Benutzer bestätigt ausdrücklich: nullen/lösen mache Sinn und wirke aufgeräumter.
  Achsentaste und dünn grün eingerahmter Relativwert bilden eine verbundene
  Einheit **ohne horizontalen Abstand, beide44 px hoch**. Dies ersetzt die zuvor
  erwogenen Segmentstriche im Positionen-Bracket. Alle drei Gruppen linksbündig
  kompakt mit festen Abständen statt gleichmäßig über die ganze Breite verteilt.
  Absolutwert nur bei gesetztem Werkstückoffset einblenden, nicht abhängig davon,
  ob die momentane relative Position0 ist. Nach Verfahren bleibt er sichtbar,
  nach Offset-Lösen verschwindet er. Schrift11 px wie nullen/lösen.
  Zahlen an gemeinsamer Kommaposition ausrichten, auch den Absolutwert.
  Vorkomma groß, drei Nachkommastellen im Relativwert etwas kleiner (76%);
  Absolutwert insgesamt klein. Benutzer bestätigt die kleinen Nachkommastellen
  ausdrücklich als optisch gut. Neuester Wunsch: **Dezimalpunkt** statt des
  zu großen Kommas; Punkt gleich klein wie die Nachkommastellen. Keine Präzision
  entfernt, Ausrichtung von Relativ-/Absolut-Dezimaltrennzeichen bleibt erhalten.
  Aktuelle Simulation: X rechts, Y hinten, Z oben.
- Neuester Aufbau: drei gleichrangige, offene Brackets **Achsen | Fahren |
  Aktionen**. Keine Verschachtelung von Fahren innerhalb Maschine; Maschine
  heißt jetzt Achsen. Inhalte innerhalb der seitlichen Bracket-Enden einrücken.
- Aktionen ganz rechts: Spindel, Kühlung, Homen, Parken, Antasten, roter STOP.
  Alle als50×50-Symboltasten mit kleinem Text darunter im kompakten2×3-Raster.
  **STOP fließt in der letzten Reihe neben Antasten mit**; die zuvor separat
  nach unten gedrückte Position wurde vom Benutzer ausdrücklich verworfen.
  Rot bleibt. Spindelsymbol aus der bisherigen Anwendung übernehmen.
  Haus und Lineal waren durch Vorschau-Styles nur16 px/1,6-Strich; jetzt alle
  SVG-Symbole28 px mit2,1-Strich für vergleichbares Gewicht zu P und∞.
  Mittlere Breite461…849: Achsen volle Zeile, Fahren und Aktionen nebeneinander
  darunter, Bedienelemente max220 px breit. Erst sehr schmal untereinander.
- Korrigiertes Missverständnis: Gemeint war die **Werkzeug-/Fadenkreuzdarstellung
  vor/unter dem Y-Querbalken**, entsprechend dem realen Aufbau, nicht das
  Verschieben der Fahrtasten. X-Tasten wieder **fest unter der Spannplatte**
  mit Kopfluft; sie folgen der Y-Bewegung nicht. Werkzeugdarstellung und
  Nullpunkt teilen sich dieselbe schematische Projektion, Querbalken32
  Grafikpixel dahinter, mit Platz auch an den Reiseenden.
  Y links, Z rechts; Abstand zwischen Z-Höhendarstellung und Fahrtasten.
  Darstellung höher; Spannplatte begrenzt, Nutlinien nur innerhalb der Platte,
  äußere Führungen dürfen darüber hinausreichen. Grafikmaße sind schematisch.
- Gestrichelte Achslinie zwischen den Tasten, Achsbuchstabe in der Mitte;
  in den Tasten steht nur + beziehungsweise −.
- Letzter Tastenwunsch: möglichst quadratisch, **50 × 50 px wie = 0**, mit einer
  kleinen stumpfen Ausbuchtung in Fahrtrichtung als Akzent. Keine großen Pfeile.
- Schwarzer Hintergrund, kantige Formen, grüne Schrift und zurückhaltend
  gefüllte Bedienelemente; Zahlen und aktive Spindel/Kühlung in warmem Gelb.
- Nullpunkt: durchgehendes dünnes gelbes Fadenkreuz über Maschinenbreite/-höhe,
  analog zum vom Benutzer erwähnten EPLAN-Cursor. Istposition nur als gelber
  Punkt, kein zweites Kreuz; die frontmontierte Werkzeugdarstellung bleibt.
- Gemeinsame Fahrtasten mit Vorwahl **Endlos / Distanz**: Endlos nur während
  Halten, Distanz nach Tippen um den eingestellten Weg. Tempo immer sichtbar,
  Distanzfeld nur im Distanzmodus. Endlos startet im Mockup ohne aktive Fahrt;
  Loslassen, Pointer-Abbruch, Fokusverlust und Moduswechsel beenden die Demo.
- Neueste Vorwahlgestaltung: zwei50×50-Symboltasten nebeneinander, **∞** und
  Lineal; kleine zweizeilige Erklärungen Endlos/halten und Distanz/tippen
  jeweils nur in Tastenbreite darunter. Tempo vertikal darunter, dann Distanz.
  Höhe für Distanz freihalten, sodass Tempo und STOP beim Moduswechsel nicht
  springen. Vorher erwogene vertikale Modustasten wurden damit ersetzt.
- Referenzeingänge in der Grafik als kleine Punkte; aktiv gelb gefüllt,
  inaktiv gedämpfter Ring. Z oben Ref, unten Werkzeugtaster. Eingangszustand
  nicht aus Position ableiten. Der Entwurf enthält nur separat schaltbare
  Demoeingänge in den Designreglern, keine echte Verbindung/Referenzfreigabe.

Der Prototyp enthält Draufsicht, Isometrie und eine Variante mit Iso neben
Achszeilen. Tippen verändert nur lokale Demowerte und die Darstellung.
Die Profilmaße400/650/125 mm dienen der schematischen Orientierung; Werkzeug-
und Portalgeometrie sind frei gewählte Grafikmaße. Die gezeichneten Koordinaten
sind weder vom Pi gelesen noch eine gültige Maschinenreferenz. Selbst ein
später live angebundener Zustand zeigt die berechnete/gezählte Position, keine
unabhängig gemessene tatsächliche Werkzeugposition.

## Noch offene UI-Aufträge

Der Benutzer hat seine frühere Ablehnung eines Vollbildknopfs ausdrücklich
revidiert und danach die Umsetzung beauftragt: Feature-Erkennung statt
Browsernamen. Nur im normalen Browser und bei unterstützter Fullscreen API
anbieten; bei Vollbild oder installierter/Standalone-Web-App ausblenden.
Eintritt nur nach Benutzertippen. **Im aktuellen Live-Panel noch nicht umgesetzt.**

Weiter beauftragt sind die Bedienseiten **Manuell / Programme / G-Code /
Diagnose**. Der vorhandene Offline-Zyklusgenerator und Interpreter sollen
für Eingabe, G-Code-Erzeugung, Bearbeitung und Vorschau eingebunden werden.
Koordinierte Live-Ausführung fehlt weiterhin; keine diagonale Bahn durch
nacheinander ausgeführte Einzelachsfahrten vortäuschen. Die grafische zweite
Handansicht wurde danach zunächst ausdrücklich als Mockup angefragt.

Bei einer Integration bleibt die Zeichnung ein reiner Empfänger des
bestehenden Positionszustands. Fahrbefehle müssen dieselben Sitzungs-,
Lease-, Bezugs- und Abbruchregeln wie die bestehenden Bedienelemente benutzen.
Ein zeichnerischer Nullpunkt oder Grafikwechsel darf keinen Maschinenzustand
setzen. Keine Maschinenfahrt ist aus der Entwurfsbesprechung autorisiert.

## Quelle und Prüfung

`designs/handbetrieb-mockups.html` ist ein selbständiges HTML-Fragment für die
Codex-Vorschau mit Variantenkarussell. Es wird bewusst nicht in das reale
Panel importiert. Der Vorschau-Host stellt Karussell, Symbole und optionale
Designregler bereit; ohne diesen Host ist es kein vollständiges App-Paket.
Für eine Vorschau kann die Visualisierungs-Skill das Fragment als separate
HTML-Seite kapseln. Keine neuen PipNC-Abhängigkeiten.

Im Browser geprüft: Darstellung und Umschalten der Entwurfsvarianten,
lokale animierte X-Bewegung mit Endwert, Positions-/Nullpunktanzeige und
Quadrattasten mit kleinem Richtungsakzent. Benutzer hat den Entwurf parallel
selbst bedient und die oben aufgeführten Gestaltungswünsche präzisiert.
Keine neue Hardware- oder Bewegungsprüfung und kein Testlauf der unveränderten
Anwendung. Die bestehende Angabe156 Offline-Tests wird dadurch nicht erhöht.

Einzelentwurf zusätzlich im Browser geprüft: Endlos-X+ während rund550 ms
Halten verändert die Demoposition und steht nach Loslassen; anschließende
Distanzfahrt0,1 mm endet um genau0,100 mm versetzt. Nulltaste X setzt den
relativen Wert0,000 bei unverändertem Maschinenwert175,999. Diese Zahlen sind
lokale Demowerte aus dem Entwurf, keine physische Maschinenposition.

Querformat-Verfeinerung zusätzlich geprüft: gemessener Browserbereich934×584
CSS-Pixel, Entwurfsbreite902 und Höhe554. Tempo und STOP bei Endlos und Distanz
auf identischen Y-Positionen309,238 und480,252. Demo-Spindel ein sperrt Homen
und Antasten, STOP schaltet sie aus und gibt beide wieder frei. Das entspricht
der bestehenden Panel-Abhängigkeit von Spindel/Kühlung. Homen/Parken/Antasten
im neuen Entwurf sind nur Layouttasten mit Statusrückmeldung, keine simulierten
oder realen Abläufe. Laufendes Panel auf dem Pi weiterhin unverändert.
Nach Trennung von Vor-/Nachkomma im Browser gemessene horizontale Abweichung
zwischen Relativ- und Absolut-Komma je Achse unter0,01 CSS-Pixel. Zahlen bleiben
als vollständige Werte zugänglich; nur ihre Darstellung wird aufgeteilt.
Achsentaste im Browser geprüft: X nullen zeigte0,000 und Hinweis lösen;
erneutes Tippen löschte den Offset und zeigte199,608, identisch zum unveränderten
Maschinenwert199,608. Rein lokale Demowerte. Die neue Doppelaktion ist noch
nicht im Live-Backend/Panel integriert; dort bestehende Referenz-/Idle- und
Sitzungsregeln beibehalten und Offset-Löschen ausdrücklich anbinden.
