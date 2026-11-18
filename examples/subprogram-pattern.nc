(Rechenbeispiel, kein freigegebenes Maschinenprogramm)
G21 G90 G17 G91.1 G94
G0 Z5

(Erste Position am Werkstuecknullpunkt)
G52 X0 Y0
M98 P100

(Dieselbe Bearbeitung 30 mm weiter rechts)
G52 X30 Y0
M98 P100

(Lokalen Versatz aufheben; Werkstuecknullpunkt bleibt unveraendert)
G52 X0 Y0
M2

O100 (Kreisbahn relativ zum jeweiligen Mittelpunkt)
G0 Z5
G0 X4 Y0
G1 Z0 F60
G2 I-4 Z-1 F120
G2 I-4 F240
G0 Z5
M99
