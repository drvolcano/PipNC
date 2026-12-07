"use strict";
const PipNcStatusText=(()=>{
  const messages={
    1:'Unbekannte Maschinenmeldung · Code 1',
    1001:'Startparameter konnten nicht gelesen werden',1002:'Rücklesen der Startparameter stimmt nicht überein',1003:'Startparameter konnten nicht geschrieben werden',
    1004:'EtherCAT-Kabelverbindung fehlt.',1005:'Empfangsfrist beim Busstart überschritten',1006:'Ungültiges Antriebssteuerwort',1007:'Unerwartete Bewegung oder Schrittzähleränderung',
    1008:'Buszyklusfrist überschritten',1009:'Zyklisches Telegramm passt nicht zur Busbelegung',1010:'Geschwindigkeit ohne Antriebsfreigabe',1011:'Antrieb nicht synchron',
    1012:'EtherCAT-Watchdog nicht bestätigt',1013:'Ungültiger Ausgangsdatensatz',1014:'EtherCAT-Kabelverbindung fehlt.',1015:'EtherCAT-Kabelverbindung fehlt.',
    1016:'EtherCAT hat OP verlassen',1017:'OP wurde nicht von allen Teilnehmern bestätigt',1018:'OP-Prüfung nicht rechtzeitig abgeschlossen',1019:'Ausgangsdaten unerwartet verändert',
    1020:'Ausgangsdaten ohne Bewegungsfreigabe',1021:'Ausgangswatchdog ist deaktiviert',1022:'PDO-Zuordnung stimmt nicht überein',1023:'PDO-Belegung stimmt nicht überein',
    1024:'Buszyklustermin verpasst',1025:'PREOP nicht erreicht',1026:'Prozessabbild stimmt nicht mit der Busbelegung überein',1027:'Antriebsreset durch Schutzbedingungen gesperrt',
    1028:'EtherCAT-Kabelverbindung fehlt.',1029:'Antrieb nach Reset nicht bereit',1030:'OP während Antriebsreset verloren',1031:'Zyklusfrist beim Antriebsreset überschritten',
    1032:'OP-Prüfung nach Antriebsreset fehlgeschlagen',1033:'Zyklusfrist bei Reset-Prüfung überschritten',1034:'Arbeitszähler bei Reset-Prüfung weicht vom Sollwert ab',
    1035:'Empfangsfrist beim Antriebsreset überschritten',1036:'Arbeitszähler beim Antriebsreset weicht vom Sollwert ab',1037:'Antriebsreset nicht freigegeben',
    1038:'Antriebsreset bei eingeschalteten Ausgängen gesperrt',1039:'Antriebsreset bei Motorfreigabe gesperrt',1040:'EtherCAT-Empfangsfrist überschritten',
    1041:'Keine Empfangszeit mehr im Buszyklus',1042:'SAFEOP nicht erreicht',1043:'Keine Antwort beim Wechsel nach SAFEOP',1044:'EtherCAT-Schnittstelle konnte nicht initialisiert werden',
    1045:'Gültigkeitsfrist des Ausgangsdatensatzes ungültig',1046:'Ausgangsdatensatz beim Senden abgelaufen',1047:'Ausgangsdatensatz vor dem Senden abgelaufen',
    1048:'Frischer Ausgangsdatensatz fehlt',1049:'Reihenfolge der Ausgangsdatensätze ungültig',1050:'Anzahl der EtherCAT-Teilnehmer stimmt nicht überein',
    1051:'EtherCAT-Teilnehmer entspricht nicht der erwarteten Belegung',1052:'EtherCAT-Telegramm konnte nicht gesendet werden',1053:'Rohgeschwindigkeitsgrenze überschritten',1054:'EtherCAT-Arbeitszähler weicht vom Sollwert ab',
    2001:"Beschleunigungsgrenzen werden nicht eingehalten.",
    2002:"Ungültiger Ausgangsauftrag.",
    2003:"Ausgangsänderung erfordert ausgeschaltete Stufen.",
    2004:"Ein Bewegungsauftrag ist bereits aktiv.",
    2005:"Aktuelle Busdaten fehlen.",
    2006:"Zeit- oder Ausgangskennung ist übergelaufen.",
    2007:"Koordinatenkonfiguration wurde geändert.",
    2008:"Schrittzähleränderung überschreitet den zulässigen Bereich.",
    2009:"Bahn enthält eine nicht fahrbare Richtungsumkehr.",
    2010:"Reglerzyklus fehlt oder sein Zeitabstand ist ungültig.",
    2011:"Gültigkeitsfrist des Bewegungsauftrags abgelaufen.",
    2012:"Bahnsegmente schließen nicht zusammen.",
    2013:"Antrieb ist nicht betriebsbereit.",
    2014:"Antrieb wurde beim Quittieren nicht rechtzeitig bereit.",
    2015:"Ausgänge stimmen nicht mit dem Programmereignis überein.",
    2016:"Programmereignisgrenze wurde nicht eingehalten.",
    2017:"Programmereignisse werden bereits verarbeitet.",
    2018:"Verweilzeit im Programm ist unzulässig.",
    2019:"Programmereignisse sind unvollständig.",
    2020:"Ungültiges Programmereignis.",
    2021:"Bestätigungskennungen für den Programmhalt sind ausgeschöpft.",
    2022:"Reihenfolge der Programmereignisse ist ungültig.",
    2023:"Programmereignisse können in diesem Zustand nicht starten.",
    2024:"Istposition ist ungültig.",
    2025:"Zulässiger Schleppabstand überschritten.",
    2026:"Andere Achse bewegt sich während der Referenzfahrt.",
    2027:"Referenzschalter einer anderen Achse unerwartet betätigt.",
    2028:"Bahngeometrie ist ungültig.",
    2029:"Schrittzähler hat sich trotz bestätigtem Halt verändert.",
    2030:"Ungültiger Positionshalteauftrag.",
    2031:"Referenzfahrt ist in diesem Zustand nicht möglich.",
    2032:"Referenzauftrag gehört nicht zur aktuellen Fahrt.",
    2033:"Ungültiger Referenzauftrag.",
    2034:"Bewegung während der Referenzfahrt fehlgeschlagen.",
    2035:"Neue Bewegung erfordert bestätigten Stillstand.",
    2036:"Bewegungskennung passt nicht zum laufenden Auftrag.",
    2037:"Ungültiger Bewegungsauftrag oder ungültige Bewegungsdaten.",
    2038:"Bestätigung des Tempowechsels passt nicht zum Auftrag.",
    2039:"Ein Tempowechsel wird bereits vorbereitet.",
    2040:"Tempowechsel an dieser Programmereignisgrenze nicht zulässig.",
    2041:"Bahngeometrie erlaubt den Tempowechsel nicht.",
    2042:"Kennung oder Revision des Tempowechsels ist ungültig.",
    2043:"Bewegung trotz angefordertem Tempowechsel erkannt.",
    2044:"Tempowechsel erfordert bestätigten Bewegungshalt.",
    2045:"Angefordertes Tempo liegt außerhalb des zulässigen Bereichs.",
    2046:"Tempowechsel ist in diesem Zustand nicht möglich.",
    2047:"Zeitgrenze der Referenzfahrtphase überschritten.",
    2048:"Ein Programmauftrag ist bereits aktiv.",
    2049:"Programm wurde abgebrochen.",
    2050:"Programmkennung passt nicht zum aktuellen Auftrag.",
    2051:"Istposition oder Ausgangszustand passt nicht zum Programmstart.",
    2052:"Antrieb wurde nicht rechtzeitig betriebsbereit.",
    2053:"Antriebsquittierung läuft bereits.",
    2054:"Ungültiger Auftrag zur Antriebsquittierung.",
    2055:"Antriebsquittierung erfordert ausgeschaltete Stufen und Ausgänge.",
    2056:"Referenzschalter außerhalb der Referenzfahrt betätigt.",
    2057:"Maximaler Freifahrweg der Referenzfahrt überschritten.",
    2058:"Maximaler Suchweg der Referenzfahrt überschritten.",
    2059:"Fahrgrenze wird nicht eingehalten.",
    2060:"Geschwindigkeitsgrenze wird nicht eingehalten.",
    2061:"Istposition passt nicht zum Bahnstart.",
    2062:"Bahnvorlauf wurde abgebrochen.",
    2063:"Bahnvorlauf meldet einen Fehler.",
    2064:"Referenzschalter wird beim Betätigen nicht stabil.",
    2065:"Referenzschalter wird beim Freifahren nicht stabil.",
    2066:"Bahnübertragung ist unvollständig.",
    2067:"Reihenfolge der Bahnübertragung ist ungültig.",
    2068:"Referenzfahrt läuft entgegen der vorgesehenen Richtung.",
    3001:"Busfehler hat den Ablauf gestoppt.",
    3002:"EtherCAT-Verbindung wurde unterbrochen.",
    3003:"EtherCAT-Bus ist nicht betriebsbereit.",
    3004:"Bus- und Reglerverarbeitung überschreiten eine Millisekunde.",
    3005:"EtherCAT-Start fehlgeschlagen.",
    3006:"Motionregler meldet eine Störung.",
    3007:"Motionregler konnte nach der Antriebsquittierung nicht neu initialisiert werden.",
    3008:"Motionregler konnte nicht neu initialisiert werden.",
    3009:"Busfehler während der Antriebsquittierung.",
    3010:"Antriebsquittierung wurde abgebrochen.",
    3011:"Ausgangsfreigabe wurde abgelehnt.",
    3012:"Ausgangsauftrag wurde abgelehnt.",
    3013:"Ein vollständiger Ein-Millisekunden-Termin wurde verpasst.",
    3014:"Übernahme der NC-Parameter wurde abgebrochen.",
    3015:"Übernahme der NC-Parameter wurde abgelehnt.",
    3016:"Sicherer Ablaufstopp wurde abgelehnt.",
    3017:"Ablauf vom Bediener gestoppt.",
    3018:"Bedienfreigabe ist abgelaufen.",
    3019:"Programmfreigabe passt nicht mehr zum Controllerzustand.",
    3020:"Übernahme der Programmfreigabe wurde abgebrochen.",
    3021:"Veröffentlichung der Steuerungsdaten überschreitet eine Millisekunde.",
    3022:"Antriebsquittierung angefordert.",
    3023:"Bedienauftrag im aktuellen Controllerzustand abgelehnt.",
    3024:"Steuerung meldet eine Störung.",
    3025:"Virtuelle Echtzeitprüfung abgeschlossen.",
    3026:"Virtuelle Echtzeitprüfung fehlgeschlagen.",
    3027:"Virtuelle Echtzeitprüfung konnte nicht starten.",
    3028:"Start der virtuellen Echtzeitprüfung wurde abgebrochen.",
    3029:"Startauftrag wurde abgebrochen.",
    3030:"POS-Fahrgrenzen konnten nicht übernommen werden.",
    4001:"Bahnabschnitt enthält zu viele Teilstücke für den begrenzten Vorlauf.",
    4002:"Geschwindigkeit am Übergang der Bahnfenster passt nicht zusammen.",
    4003:"Generation des Bahnfensters ist ungültig.",
    4004:"Geometrie des Bahnvorlaufs ist ungültig.",
    4005:"Bahnvorlauf konnte nicht vorbereitet werden.",
    4006:"Analytischer Quellblock für den Bahnvorlauf fehlt oder ist ungültig.",
    4007:"Geplanter Bahnvorlauf aufgebraucht.",
    4008:"Programm überschreitet die Fahrgrenze",
    5001:"Virtuelle Echtzeitprüfung wurde abgebrochen.",
    5002:"Virtueller Programmauftrag konnte nicht an den Regler gebunden werden.",
    5003:"Konfiguration für die virtuelle Echtzeitprüfung ist ungültig.",
    5004:"Privater Speicher der virtuellen Echtzeitprüfung wurde freigegeben.",
    5005:"Prüfstart liegt außerhalb der Achsgrenzen.",
    5006:"Virtueller Motionregler konnte nicht initialisiert werden.",
    5007:"Fahrgrenzen der virtuellen Echtzeitprüfung wurden nicht bestätigt.",
    5008:"Programmhalt der virtuellen Echtzeitprüfung konnte nicht bestätigt werden.",
    5009:"Vorbereitete Prüfbahn deckt die erforderlichen Fälle nicht ab.",
    5010:"Ausgeführte Prüfbahn deckt die erforderlichen Fälle nicht ab.",
    5011:"Virtuelle Echtzeitprüfung überschreitet ihre Zeitgrenze.",
    5012:"Zeitabstand der virtuellen Echtzeitprüfung ist ungültig.",
    6001:'Start quittieren',6002:'EtherCAT-Ausfall',6003:'Abschaltzweig offen',6004:'Maschine ausgeschaltet',6005:'Antriebsreset abgelehnt',6006:'1-ms-Timer: Termin ausgefallen',
    6007:'Startprüfung fehlgeschlagen',6008:'Seite neu laden.',6009:'CPU1-Echtzeitprüfung mit Nullausgängen läuft.',6010:'Rechentest läuft',6011:'Keine aktuellen Busdaten.',
    6012:'Bewegungsparameter fehlen',6013:'Regler nicht konfiguriert',6014:'CPU1-Echtzeitprüfung noch nicht bestätigt',6015:'Fahrgrenzen noch nicht bestätigt',6016:'Antriebswarnung',6017:'Echtzeitprüfung konnte nicht vorbereitet werden',
    7001:'Externer Stopp',7002:'Bahnplanung für Echtzeitprüfung fehlgeschlagen',7003:'Programmzuordnung nicht mehr aktuell',7004:'Tempoänderung nicht mehr aktuell',
    7005:'Parameterübernahme abgebrochen',7006:'Übernahme der POS-Grenzen abgebrochen',
    8001:'Programmvorbereitung ungültig',8002:'Nicht genug Speicher für die Programmantwort',8003:'Nicht genug Speicher für den Programmstatus',8004:'Bedienfreigabe verloren',
    8005:'Programmvorbereitung abgelaufen',8006:'Programmzuordnung ungültig',8007:'Programmstart abgelehnt',8008:'Programm beendet oder abgebrochen',
    8009:'Programmstart nicht bestätigt',8010:'Programmantwort nicht übertragen',8011:'Bedienfenster geschlossen',
    9001:'Bedienfreigabe fehlt.',9002:'Voraussetzungen nicht erfüllt.',9003:'Bewegungsstarts gesperrt.',9004:'Auftrag läuft.',9005:'Referenz erforderlich.',
    9006:'Stillstand erforderlich.',9007:'Ausgangszustand sperrt den Auftrag.',9008:'CORE STOP · Meldungen',9009:'Nicht unterstützt.',9010:'Gespeichert · Bereinigung erforderlich'
  };
  const cpuMessages={
    10000:"Unbekannte Diagnose · Code 10000",
    10001:"Ausgabespeicher fehlt.",
    10002:"Datei überschreitet 4096 Byte.",
    10003:"Datei ist leer oder fehlt.",
    10004:"Ungültige Zeichen oder UTF-8-Daten.",
    10005:"Zeilenumbruch muss LF oder CRLF sein.",
    10006:"Ungültiger Zeilenumbruch.",
    10007:"Unbekannter oder ungültiger Abschnitt.",
    10008:"Abschnitt ist doppelt vorhanden.",
    10009:"Eintrag benötigt Abschnitt und Gleichheitszeichen.",
    10010:"Unbekannter Eintrag.",
    10011:"Eintrag ist doppelt vorhanden.",
    10012:"Wert ist zu lang, enthält Steuerzeichen oder ungültige Anführungszeichen.",
    10013:"WLAN-Modus muss station oder ap sein.",
    10014:"WLAN-Passwort benötigt 8 bis 63 Byte oder 64 Hex-Zeichen.",
    10015:"Admin-Schlüssel benötigt genau 48 kleine Hex-Zeichen oder einen leeren Wert.",
    10016:"Hostname benötigt 1 bis 63 ASCII-Buchstaben/Ziffern oder innere Bindestriche.",
    10017:"WLAN-Modus fehlt.",
    10018:"WLAN benötigt eine nichtleere SSID aus Network.ini.",
    10019:"Hostname fehlt in Network.ini.",
    10020:"Ungültige Antriebswerte.",
    10021:"Achsdaten ohne Abschnitt.",
    10022:"Achsenabschnitt benötigt alle Motion-/HOME-Werte ausdrücklich.",
    10023:"Achswert ist nicht endlich.",
    10024:"Ungültige mechanische Kalibrierung.",
    10025:"Kalibrierung benötigt eine ganzzahlige Inkrementzahl je mm.",
    10026:"Motion-Werte außerhalb der Kalibrierung oder Achskappen.",
    10027:"Ungültige HOME-Werte oder Maschinenbox.",
    10028:"Maschinenbox nicht nach innen in Inkrementen darstellbar.",
    10029:"Positionsdaten ohne Abschnitt.",
    10030:"Position benötigt XYZ und vollständige Achskonfiguration.",
    10031:"Positionswert außerhalb der Maschinenbox oder Inkrementdarstellung.",
    10032:"POS-Konfiguration-Daten ohne Abschnitt.",
    10033:"POS-Konfiguration benötigt alle elf Eintraege und vollständige Achsen.",
    10034:"POS-Konfiguration verweist auf fehlende Position.",
    10035:"POS-Konfiguration-Min/Max ist nicht ohne Erweiterung in Inkrementen darstellbar.",
    10036:"POS.ini benötigt gueltige Maschinendaten.",
    10037:"Unbekannter oder doppelter Abschnitt.",
    10038:"Ungültiger Zahlenwert.",
    10039:"Unbekannte oder doppelte Dateiversion.",
    10040:"Ungültige oder doppelte POS-Abschnittsmaske.",
    10041:"Unbekannter Dateiformateintrag.",
    10042:"Unbekannter, doppelter oder ungültiger Antriebseintrag.",
    10043:"Unbekannter oder doppelter Achseintrag.",
    10044:"Achswert benötigt eine endliche Dezimalzahl.",
    10045:"HOME-Richtung benötigt 1 oder -1.",
    10046:"HOME-Entprellung benötigt eine Ganzzahl.",
    10047:"Unbekannter, doppelter oder ungültiger POS-Konfiguration-Eintrag.",
    10048:"Unbekannter, doppelter oder ungültiger Positionseintrag.",
    10049:"POS.ini benötigt [pos] version=1 und sections.",
    10050:"Abschnitt [drive] fehlt.",
    10051:"POS-Abschnitte fehlen oder widersprechen der deklarierten Maske.",
    10052:"Machine.ini version=2 darf keine POS-Abschnitte enthalten.",
    10053:"Ungültige Konfiguration oder Ausgabepuffer.",
    10054:"Konfiguration ist nicht vollständig innerhalb 4096 Byte darstellbar.",
    11000:"Ungültige Konfigurations-Ladeparameter.",
    11001:"Konfigurations-Quellpuffer ist zu klein.",
    11002:"Datei konnte nicht geöffnet werden.",
    11003:"Nicht genug Speicher zum Laden der Datei.",
    11004:"Datei konnte nicht vollständig gelesen werden.",
    11005:"Datei ist größer als 4096 Bytes.",
    11006:"Network.ini darf nur einmal beim Start geladen werden.",
    11007:"SD-Karte und Konfigurationsspeicher sind nicht verfügbar.",
    11008:"Datei fehlt; POS wird nicht still gelöscht.",
    11009:"Datei konnte nicht gelesen werden.",
    11010:"Nicht genug Speicher.",
    11011:"Datei konnte nicht vollständig gelesen/geschlossen werden.",
    11012:"Datei größer als 4096 Bytes.",
    11013:"POS.ini widerspricht den unveränderten Legacy-POS-Werten in Machine.ini.",
    11014:"Machine.ini: Kein Konfigurationsspeicher eingebunden.",
    11015:"Machine.ini darf nur einmal beim Start geladen werden.",
    11016:"Sicherung vorhanden; zuerst ausdrücklich prüfen.",
    11017:"Dateistatus der Sicherung nicht prüfbar; keine Datei geändert.",
    11018:"Temporäre Datei konnte nicht exklusiv angelegt werden.",
    11019:"Temporäre Datei konnte nicht geöffnet werden.",
    11020:"Schreiben oder Kontrolllesen fehlgeschlagen; alte Datei erhalten.",
    11021:"Aktuelle Datei konnte vor dem Austausch nicht geprüft werden.",
    11022:"Aktuelle Datei konnte nicht gesichert werden; alter Stand erhalten.",
    11023:"Dateiaustausch fehlgeschlagen; vorheriger Stand erhalten.",
    11024:"Dateiaustausch und Rückkehr fehlgeschlagen; Sicherung erhalten.",
    11025:"Datei gespeichert; Sicherung konnte nicht entfernt werden.",
    11026:"Ungültige Speicherparameter.",
    11027:"Speichern benötigt die ausgewählte SD-Karte.",
    11028:"Temporäre Datei oder Sicherung vorhanden oder nicht prüfbar; SD-Sicherung manuell prüfen.",
    11029:"Ungültige POS-Migrationsparameter.",
    11030:"Nicht genug Speicher zur POS-Migration.",
    11031:"Kein Konfigurationsspeicher für POS-Migration.",
    11032:"Ungültige POS-Konfiguration.",
    11033:"Nicht genug Speicher zum POS-Speichern.",
    11034:"POS-Migration muss vor POS-Aktionen abgeschlossen sein.",
    11035:"POS darf keine Maschinenparameter ändern.",
    11036:"POS.ini gespeichert; POS.bak konnte nicht entfernt werden.",
    11037:"Nicht genug Speicher zum Machine-Speichern.",
    11038:"Machine-Speichern darf bestehende POS-Werte nicht ersetzen.",
    11039:"POS.ini fehlt; bestehende Machine zuerst ausdrücklich migrieren/reparieren.",
    11040:"Machine.ini gespeichert; Machine.bak konnte nicht entfernt werden.",
    11041:"Machine-Dateistatus: Ungültige Parameter.",
    11042:"Machine-Dateistatus benötigt die ausgewählte SD-Karte.",
    11043:"Dateistatus konnte nicht gelesen werden.",
    11044:"Kein regulaerer Dateityp.",
    11045:"Dateigröße ist ungültig oder größer als 4096 Bytes.",
    11046:"Datei konnte nicht zum Prüfen geöffnet werden.",
    11047:"Nicht genug Speicher zur Dateiprüfung.",
    11048:"Datei ist beim Lesen größer als 4096 Bytes.",
    11049:"Wiederherstellung der Maschinenparameter verändert POS.ini nicht; POS-Datei und Sicherung separat prüfen.",
    11050:"Wiederherstellung braucht fehlende Machine.ini (ENOENT) und gueltige Machine.bak; unbekannte Dateifehler blockieren.",
    11051:"Behalten braucht gueltige Machine.ini und prüfbare regulaere Artefakte; Machine.tmp wird niemals übernommen.",
    11052:"Gewählte Machine-Fassung konnte nicht erneut gueltig gelesen werden; nichts geändert.",
    11053:"Machine.bak konnte nicht zurückbenannt werden; Backup erhalten.",
    11054:"Gueltige Machine.ini erhalten/wiederhergestellt; Machine.tmp konnte nicht entfernt werden.",
    11056:"Die Netzwerkeinstellungen wurden inzwischen geändert. Bitte erneut laden.",
    11057:"Die gespeicherte Netzwerkkonfiguration ist nicht verfügbar.",
    11055:"Gueltige Machine.ini erhalten; Machine.bak konnte nicht entfernt werden.",
    12000:"Keine ausgewählte SD-Karte verfügbar.",
    12001:"SD-Verzeichnis ist nicht lesbar oder kein regulaeres Verzeichnis.",
    12002:"SD-Pfad ist zu lang.",
    12003:"G-Code-Verzeichnis konnte nicht angelegt werden.",
    12004:"G-Code-Pfad ist kein regulaeres Verzeichnis.",
    12005:"Ungültiger G-Code-Dateiname (.nc/.ngc/.gcode, kein Pfad).",
    12006:"Dateipfad ist zu lang.",
    12007:"Dateivorgang unterbrochen; temporäre Datei und Sicherung prüfen.",
    12008:"Datei ist unlesbar, verknüpft oder kein regulaerer Dateityp.",
    12009:"Datei konnte nicht geöffnet werden.",
    12010:"Nicht genug Speicher zum Lesen der Datei.",
    12011:"Datei konnte nicht vollständig gelesen werden.",
    12012:"Datei überschreitet das erlaubte Byte-Limit.",
    12013:"Datei enthält unerlaubte NUL-Bytes.",
    12014:"Vorhandene Datei ist kein regulaerer Dateityp.",
    12015:"Temporäre Datei konnte nicht exklusiv angelegt werden.",
    12016:"Temporäre Datei konnte nicht geöffnet werden.",
    12017:"Schreiben/Rücklesen fehlgeschlagen; vorheriger Stand erhalten.",
    12018:"Vorherige Datei konnte nicht gesichert werden.",
    12019:"Dateiaustausch fehlgeschlagen; vorheriger Stand erhalten.",
    12020:"Dateiaustausch/Rückweg fehlgeschlagen; .bak zur Wiederherstellung erhalten.",
    12021:"Ungültige G-Code-Leseparameter.",
    12022:"G-Code-Datei ist nicht vorhanden.",
    12023:"G-Code-Text fehlt, enthält NUL oder ist größer als 512 KiB.",
    12024:"Datei gespeichert; .bak konnte nicht entfernt werden, Wiederherstellung klären.",
    12025:"Zu löschende G-Code-Datei fehlt oder ist kein regulaerer Dateityp.",
    12026:"Datei konnte zum Löschen nicht gesichert werden.",
    12027:"Löschen fehlgeschlagen; Datei erhalten.",
    12028:"Löschen/Rückweg fehlgeschlagen; .bak erhalten.",
    12029:"Ungültige G-Code-Listenparameter.",
    12030:"Nicht genug Speicher für Dateiliste.",
    12031:"G-Code-Verzeichnis konnte nicht gelesen werden.",
    12032:"G-Code-Dateiliste konnte nicht vollständig gelesen werden.",
    12033:"G-Code-Verzeichnis enthält einen unerlaubten Dateityp.",
    12034:"Mehr als 256 G-Code-Dateien; Liste wird nicht abgeschnitten.",
    12035:"Dateigröße konnte nicht gelesen werden.",
    12036:"G-Code-Verzeichnis konnte nicht geschlossen werden.",
    12037:"Werkzeugtabelle/Auswahl ungültig (maximal 200 Werkzeuge).",
    12038:"Werkzeugfelder oder wirksamer Durchmesser ungültig.",
    12039:"Werkzeugnummer ist doppelt vorhanden.",
    12040:"Werkzeugname muss 1 bis 80 gueltige Zeichen ohne Steuerzeichen enthalten.",
    12041:"Nicht genug Speicher für Werkzeugtabelle.",
    12042:"Ausgewähltes Werkzeug ist nicht vorhanden.",
    12043:"Tools.json enthält ein unerlaubtes NUL-Zeichen.",
    12044:"Tools.json ist zu tief verschachtelt.",
    12045:"Tools.json hat eine ungültige Struktur.",
    12046:"Tools.json ist unvollständig.",
    12047:"Werkzeugdatei enthält ungültiges JSON.",
    12048:"Tools.json ist ungültig oder hat eine unbekannte Version.",
    12049:"Werkzeugrevision konnte nicht berechnet werden.",
    12050:"Nicht genug Speicher für verlustfreie Werkzeugdatei.",
    12051:"Werkzeugdatei ist zu gross.",
    12052:"Nicht genug Speicher für Werkzeugdurchmesser.",
    12053:"Nicht genug Speicher für Werkzeugrevision.",
    12054:"Werkzeugpfad ist zu lang.",
    12055:"Tools-Verzeichnis konnte nicht geöffnet werden.",
    12056:"Tools-Verzeichnis konnte nicht vollständig gelesen werden.",
    12057:"Tools enthält unbekannte Dateien oder mehr als 200 Werkzeuge.",
    12058:"Tools enthält einen unlesbaren oder unerlaubten Dateityp.",
    12059:"Tools-Verzeichnis konnte nicht geschlossen werden.",
    12060:"Tools-Bereinigung verweigert: unerlaubter Verzeichnistyp.",
    12061:"Nicht genug Speicher für Tools-Bereinigung.",
    12062:"Tools-Bereinigung unvollständig; Wiederherstellung erforderlich.",
    12063:"Tools/index.json fehlt; keine Auswahl wird erfunden.",
    12064:"Tools/index.json ist ungültig.",
    12065:"Nicht genug Speicher für Werkzeugdateien.",
    12066:"Werkzeugdatei fehlt während des Lesens.",
    12067:"Werkzeugnummer passt nicht zum T0001.json-Dateinamen.",
    12068:"Nicht genug Speicher für Werkzeuge.",
    12069:"Ungültige Werkzeug-Leseparameter.",
    12070:"Tools/Tools.json ist unlesbar oder hat einen unerlaubten Dateityp.",
    12071:"Tools und Tools.json sind gleichzeitig vorhanden; explizite Wiederherstellung erforderlich.",
    12072:"Werkzeugdatei konnte nicht exklusiv angelegt werden.",
    12073:"Werkzeugdatei konnte nicht geöffnet werden.",
    12074:"Werkzeugdatei konnte nicht exakt geschrieben/rückgelesen werden.",
    12075:"Tools-Rücklesen fehlgeschlagen; vorheriger Stand erhalten.",
    12076:"Tools-Rücklesen/Rückweg fehlgeschlagen; Wiederherstellung erforderlich.",
    12077:"Werkzeugrevision und Ergebnisparameter erforderlich.",
    12078:"Werkzeugtabelle wurde inzwischen geändert; zuerst neu laden.",
    12079:"Nicht genug Speicher für Tools-Index.",
    12080:"Nicht genug Speicher für Tools-Auswahl.",
    12081:"Nicht genug Speicher für Tools-Revision.",
    12082:"Nicht genug Speicher für Tools-Ergebnis.",
    12083:"Tools.tmp konnte nicht exklusiv angelegt werden.",
    12084:"Tools-Zwischenstand konnte nicht vollständig bestätigt werden.",
    12085:"Tools vor dem Austausch nicht prüfbar oder kein Verzeichnis; keine Umschaltung.",
    12086:"Vorheriges Tools-Verzeichnis konnte nicht gesichert werden.",
    12087:"Tools-Austausch fehlgeschlagen; vorheriger Stand erhalten.",
    12088:"Tools-Austausch/Rückweg fehlgeschlagen; Backup erhalten.",
    12089:"Tools gespeichert, aber Migration/Bereinigung unvollständig; Wiederherstellung erforderlich.",
    12090:"Wiederherstellung verweigert: unerlaubter/unlesbarer Dateityp.",
    12091:"Backup-Rückkehr benötigt fehlende aktuelle Datei und vorhandenes Backup.",
    12092:"Behalten benötigt eine gueltige aktuelle Datei; tmp wird niemals automatisch übernommen.",
    12093:"Backup konnte nicht wiederhergestellt werden; Backup erhalten.",
    12094:"Aktuelle Datei erhalten; temporäre Datei konnte nicht entfernt werden.",
    12095:"Aktuelle Datei erhalten; Backup konnte nicht entfernt werden.",
    12096:"Kein gueltiger vorheriger Werkzeugbestand.",
    12097:"Tools-Wiederherstellung verweigert: unlesbarer/unerlaubter Dateityp.",
    12098:"Backup-Rückkehr benötigt fehlenden aktuellen Bestand und genau ein Backup.",
    12099:"Tools-Backup konnte nicht wiederhergestellt werden.",
    12100:"Tools.json-Backup konnte nicht wiederhergestellt werden.",
    12101:"Behalten benötigt gueltige Tools oder Tools.json; tmp wird niemals übernommen.",
    12102:"Tools-Bestand gueltig, aber Bereinigung unvollständig.",
    12103:"Die Werkzeugtabelle ist auf 100 Einträge begrenzt.",
    20000:"Befehlsfolge erschöpft; Verbindung neu aufbauen.",
    20001:"Aktuelle Bedienfreigabe und bestätigte Grenzen erforderlich.",
    20002:"REF benötigt Stillstand sowie Spindel und Kühlung aus.",
    20003:"Vor der Fahrt zuerst REF ausführen.",
    20004:"POS benötigt XYZ-HOLD und ausgeschaltete Ausgänge.",
    20005:"Achskonfiguration fehlt.",
    20006:"Grenzslot vor dem Überschreiben abwählen.",
    20007:"Für Z nur die untere Slotgrenze wählen.",
    20008:"Diese Nullpunktaktion ist nicht konfiguriert.",
    20009:"Slot wurde geändert oder Überschreiben nicht bestätigt.",
    20010:"POS-Felder sind unvollständig oder ungültig.",
    20011:"Unbekannte Touch-Felder.",
    20012:"Touchkontakt ist beendet oder unbekannt.",
    20013:"Touchsequenz, Rohalter oder Serverfreigabe ungültig.",
    20014:"Leerer Bedienauftrag.",
    20015:"GUI-/Controllerkennung passt nicht.",
    20016:"GUI-Version passt nicht. Seite neu laden.",
    20017:"Seitenbestellung ist ungültig oder veraltet.",
    20018:"Unbekannte Diagnoseseite.",
    20019:"Heartbeat gehoert nicht zu diesem Controller.",
    20020:"Kontaktkennung fehlt.",
    20021:"Nur Anzeige; Bedienung in dieser Verbindung nicht erlaubt.",
    20022:"Befehlskennung ist ungültig oder bereits verarbeitet.",
    20023:"Ungültiger EtherCAT-Stoppauftrag.",
    20024:"Stopumfang ungültig.",
    20025:"Handstopp gehoert nicht zur eigenen Bedienung.",
    20026:"Aktuelle GUI-/Controllerfreigabe fehlt.",
    20027:"Ungültige Bedienanfrage.",
    20028:"Bedienfreigabe fehlt oder ist abgelaufen.",
    20029:"Ungültige Freigabeanfrage.",
    20030:"Aktuelle Ereigniskennung für Quittierung fehlt.",
    20031:"Ungültige Kontaktfreigabe.",
    20032:"Automatischer Touch-Auslauf ist nicht freigegeben.",
    20033:"Bewegungseingaben gesperrt; entsperren und CORE-Meldungen prüfen.",
    20034:"Vor dem Quittieren stoppen.",
    20035:"Ausgänge nur bei Stillstand ändern.",
    20036:"Bewegungseingaben gesperrt; Ausgänge nicht einschalten.",
    20037:"Ausgänge benötigen XYZ-HOLD oder ausgeschaltete unreferenzierte Stufen.",
    20038:"Stufen sind noch nicht ausgeschaltet.",
    20039:"Vor REF den Kontakt beenden.",
    20040:"Tippbefehl abgelehnt · loslassen, Stillstand abwarten und neu ansetzen.",
    20041:"Serverfreigabe für Touch ist abgelaufen.",
    20042:"Richtung oder Achsgeschwindigkeit ungültig.",
    20043:"Richtung liegt außerhalb der bestätigten Fahrgrenzen.",
    20044:"Distanz, Richtung oder Geschwindigkeit ungültig.",
    20045:"Auftragsrampe liegt außerhalb der Achskappe.",
    20046:"Distanz ist nicht darstellbar.",
    20047:"Ziel liegt außerhalb der bestätigten Fahrgrenzen.",
    20048:"Funktion für diese ESP-Anbindung noch nicht freigegeben.",
    20049:"Bedienfreigabe dieser Sitzung erforderlich.",
    20050:"Nicht genug Speicher für Freigabeprüfung.",
    20051:"Speichern erfordert Stillstand, Spindel/Kühlung aus und keinen bereitgehaltenen Lauf.",
    20052:"Diese Controlleraktion benötigt ein leeres Datenobjekt.",
    20053:"Nicht genug Speicher für Controllerfreigabe.",
    20054:"Controller nur mit aktueller Konfiguration, geschlossenem Master und allen Ausgängen aus starten.",
    20055:"Machine.ini enthält keine gueltige vollständige XYZ-Konfiguration.",
    20056:"Nicht genug Speicher für Parameterrevision.",
    20057:"ESP-Parameter fehlen oder sind nicht unterstützt. Bitte neu laden.",
    20058:"Referenzparameter fehlen oder sind nicht unterstützt.",
    20059:"Nicht genug Speicher für Parameterprüfung.",
    20060:"Impulse/U und die Referenzreihenfolge ZYX sind für diese Klemmen festgelegt.",
    20061:"XYZ-Parameter müssen vollständig und endlich sein.",
    20062:"Maschinenwege benötigen exakte XYZ-Min/Max-Paare.",
    20063:"Ungültige Parameteranfrage.",
    20064:"Maschinenparameter wurden inzwischen geändert. Bitte neu laden.",
    20065:"Nicht genug Speicher für Parameterabgleich.",
    20066:"Ungültige Werkzeuganfrage.",
    20067:"Werkzeugrevision erforderlich.",
    20068:"Dateiname und gegebenenfalls unveränderter G-Code erforderlich.",
    20069:"Unbekannte oder ungültige GUI-Anfrage.",
    20070:"GUI-Antwort konnte nicht erstellt werden.",
    20071:"Nicht genug Speicher für Programmanzeige.",
    20072:"Nicht unterstützte Programmstartparameter.",
    20073:"G-Code, geprüfte Programmkennung, Browserkennung und gueltiges Tempo erforderlich.",
    20074:"Vorschaudurchmesser oder quellengebundene Werkzeugauswahl ungültig.",
    20075:"Nicht genug Speicher für gebundenen Programmkontext.",
    20076:"Nicht genug Speicher für Startprüfung.",
    20077:"Programmstart erst bei XYZ-HOLD, REF, Spindel/Kühlung aus, bestätigten Grenzen und eigener Bedienfreigabe.",
    20078:"Der vorherige Programmauftrag ist noch nicht beendet.",
    20079:"Programmstart wurde zwischenzeitlich verworfen.",
    20080:"Programm- oder Browserkennung gehoert nicht zu diesem eigenen Lauf.",
    20081:"Unbekannte Programmanfrage.",
    20082:"Ungültige Programmanzeigeparameter.",
    20083:"Bewegungsstart gesperrt.",
    20084:"Programmstartantwort konnte nicht erstellt werden; Auftrag verworfen.",
    20085:"Nicht unterstützte Programmparameter.",
    20086:"Dieser Programmlauf ist bereits beendet.",
    20087:"Eigenen aktiven nativen Programmlauf und frischen Prozesszustand abwarten.",
    20088:"Programmtempo zwischen 1 und 100 Prozent für einen aktiven Lauf wählen.",
    20089:"Native Pause oder genau passender M0-Halt ist noch nicht bestätigt.",
    20090:"Programm ist bereits angehalten.",
    20091:"Programmantwort konnte nicht erstellt werden; Auftrag verworfen.",
    21000:"Analytische Programmgeometrie fehlt.",
    21001:"Analytischer Programmblock fehlt.",
    21002:"M6 ist bis zum Messtaster zurückgestellt.",
    21003:"Nicht unterstütztes Programmereignis.",
    21004:"Programm benötigt 1 bis 8192 Bewegungen und Ereignisse.",
    21005:"Speicher für analytische Bewegungsindizes fehlt.",
    21006:"Speicher für Programmereignisse fehlt.",
    21007:"Programm-Zeilenkennung ungültig.",
    21008:"Programmkoordinaten ungültig.",
    21009:"Istposition stimmt nicht mit Programmstart/Nullpunkt überein. Keine automatische Anfahrt.",
    21010:"S-Drehzahl ist ohne Spindelinterface nicht steuerbar.",
    21011:"Programm-Ereignis ungültig.",
    21012:"Achsparameter erlauben keine sichere Bahnplanung.",
    21013:"Ungültige Ausrichtung des Bahnvorlaufs.",
    21014:"Speicher für begrenzten Bahnvorlauf fehlt.",
    21015:"Programmdaten/Werkzeugbindung fehlen, sind ungültig oder zu gross.",
    21016:"Werkzeug-Datenstand konnte nicht gebunden werden.",
    21017:"Speicher für analytische Programmquelle fehlt.",
    21018:"Analytische Programmkennung fehlt.",
    21019:"Speicher für gebundene Quellenanzeige fehlt.",
    21020:"Speicher für gebundene Vorschau fehlt.",
    21021:"Neuer Auftrag, vollständige Referenz, bestätigtes XYZ-HOLD, ausgeschaltete Arbeitsausgänge und gültige Achskonfiguration erforderlich.",
    21022:"Begrenzter Bahnvorlauf konnte nicht initialisiert werden.",
    21023:"Vorschau; vollständige REF und bestätigtes HOLD für Fahrfreigabe erforderlich.",
    21100:"Feste SD-Benchmarkquelle fehlt oder ist nicht lesbar.",
    21101:"Planungsbenchmark abgebrochen oder Master nicht geschlossen.",
    21102:"Speicher für privaten Planungsbenchmark fehlt.",
    21103:"Tempoänderung für diesen Lauf derzeit nicht verfügbar.",
    21104:"Compiler-Task konnte nicht starten.",
    21105:"Vor Programmprüfung Stillstand und Bedienfreigabe abwarten; alten Lauf zuerst beenden.",
    21106:"Nicht genug Speicher.",
    21107:"G-Code oder Tempoänderung ungültig.",
    21108:"POS erfordert frisches XYZ-HOLD, ausgeschaltete Arbeitsausgänge und keinen bereitgehaltenen Lauf.",
    21109:"POS darf keine Achs-, Referenz- oder Antriebsparameter verändern.",
    21110:"Positionsdaten oder vorheriger Stand fehlen.",
    21111:"Aktiven oder vorbereiteten Lauf zuerst sicher beenden.",
    21112:"SD-Wiederherstellung nur bei geschlossenem Master.",
    21113:"Konfiguration nur bei geschlossenem Master speichern.",
    21114:"Dateiauftrag vor Schreibbeginn nicht mehr aktuell.",
    21115:"Dateiänderung erfordert ruhiges HOLD/OFF ohne Ausgänge oder gebundenen Lauf.",
    21116:"NC-Parameter erfordern eigene Bedienhoheit, ruhiges HOLD/OFF, ausgeschaltete Arbeitsausgänge und keinen Lauf.",
    21117:"NC-Parameter duerfen keine Antriebs-, POS- oder festen Profilwerte ändern.",
    21118:"Nicht genug Speicher für NC-Parameter.",
    21119:"NC-Parameter oder Controllerbezug fehlen.",
    21120:"Befehlsdaten fehlen.",
    21121:"Programmkennung ist veraltet; keine Umdeutung auf einen anderen Auftrag.",
    21122:"Neuer Einzelauftrag darf keine alte Bewegungskennung wiederverwenden.",
    21123:"Tippkennung veraltet oder bereits losgelassen; Tempo nicht neu gestartet.",
    21124:"Kein passender Tippauftrag zum Loslassen.",
    21125:"Frischen Prozesszustand und bestätigte Grenzen abwarten.",
    21126:"Gültige Achsparameter sind vor einer Bewegung erforderlich.",
    21127:"Zuerst den Master starten und den aktuellen Zustand abwarten.",
    21128:"Controller wurde neu initialisiert; aktuelle Kennung laden.",
    21129:"CORE steht: aktuelle Meldungen vor einem Bewegungsstart quittieren.",
    21130:"NC-Parameter werden noch gespeichert; neue Auftraege sind gesperrt.",
    21131:"Touch-Eingabefrist ungültig oder abgelaufen.",
    21132:"Bedienkennung oder Befehlsfolge ungültig; Status neu laden.",
    21133:"Aktueller Controllerbezug für Bedienfreigabe fehlt.",
    21134:"Bedienung ist bereits belegt oder das Gerät noch nicht bereit.",
    21135:"Unzulässiger bedienergebundener Startauftrag.",
    21136:"Aktion gesperrt: erst Bus stoppen; laufende Vorbereitung, Benchmark oder Update abwarten.",
    21137:"Master gesperrt: Machine.ini fehlt oder ist ungültig.",
    21138:"Bedienhoheit, Bedienfrist oder Controllerbezug für Startauftrag ungültig.",
    21139:"Aktuelle eigene Meldung erst bei gesundem Bus und bestätigter Konfiguration quittieren.",
    22000:"Falsche oder zu große Datenmenge.",
    22001:"Nicht genug Speicher.",
    22002:"Übertragung unvollständig oder ungültig.",
    22003:"NUL-Zeichen sind nicht erlaubt.",
    22004:"JSON-Struktur ist zu tief oder unvollständig.",
    22005:"Vollständiges JSON-Objekt erforderlich.",
    22006:"Aktion ist im aktuellen Zustand gesperrt.",
    22007:"Daten, Kennung oder Zustand passen nicht zum Auftrag.",
    22008:"POS benoetigt einen vollständigen aktuellen Stillstand und gültige Werte.",
    22009:"Explizite SD-Wiederherstellungswahl fehlt.",
    22010:"Programmkennung, Parameter oder Zustand ungültig.",
    22011:"Dateidaten ungültig oder Aktion gesperrt.",
    22012:"Admin-Schlüssel erforderlich.",
    22013:"Diese Aktion benötigt einen leeren Aufruf ohne URL-Parameter.",
    22014:"Unbekannte Aktion.",
    22015:"Admin-Schlüssel erforderlich.",
    22016:"Keine URL-Parameter erlaubt.",
    22017:"Noch kein passender eingefrorener Programmstand verfuegbar.",
    22018:"Nicht genug Speicher für den Programmabruf.",
    22019:"Programmantwort konnte nicht aufgebaut werden.",
    22020:"Dateiname fehlt oder ist ungültig.",
    22021:"Unbekannter lesender Aufruf.",
    22022:"Antwortspeicher fehlt; nichts gespeichert.",
    22023:"Unbekannter schreibender Aufruf.",
    22024:"Firmware benötigt Content-Length und einen vollständigen X-SHA256-Prüfwert.",
    22025:"Keine passende inaktive Firmwarepartition oder falsche Dateigröße.",
    22026:"Firmwareupdate gesperrt. Stillstand und ausgeschaltete Arbeitsausgänge prüfen.",
    22027:"Ein Datei- oder Anzeigeauftrag läuft bereits.",
    22028:"Auftrag konnte nicht übernommen werden.",
    22029:"Arbeitsplatz belegt.",
    22030:"Firmware konnte nicht geprüft werden.",
    22031:"Start der Firmwareaktualisierung fehlgeschlagen.",
    22032:"Firmware- oder Chipprüfung fehlgeschlagen.",
    22033:"Firmware konnte nicht als Startpartition gewählt werden.",
    22034:"Firmware gehört zu einem anderen Projekt.",
    22035:"SHA256 konnte nicht gestartet werden.",
    22036:"Update-Zeitgrenze von 120 Sekunden erreicht.",
    22037:"Firmwareübertragung unterbrochen.",
    22038:"Firmware ist kürzer als angekündigt oder Verbindung getrennt.",
    22039:"Update-Zeitgrenze erreicht.",
    22040:"Firmware konnte nicht geschrieben oder gehasht werden.",
    22041:"Firmware-Prüfung abgebrochen oder Zeitgrenze erreicht.",
    22042:"SHA256 stimmt nicht mit der gewählten Firmware überein.",
    22043:"Update-Zeitgrenze vor Startfreigabe erreicht.",
    22044:"Neustart konnte nicht vorbereitet werden.",
    22045:"Firmware geprüft. Das Gerät startet gleich neu.",
    22046:"JSON-Zahl ungültig.",
    22200:"Handkontakt vor dem Programmauftrag beenden.",
    22201:"Bedienverbindung nicht mehr aktuell.",
    22202:"Steuerungsstand geändert.",
    22203:"Aktuelle eigene Bedienfreigabe erforderlich.",
    22204:"Antwortspeicher fehlt; Auftrag nicht ausgeführt.",
    22205:"Persistente Aktion über den Dateikanal senden.",
    22206:"Bedienverbindung oder Befehlskennung ist nicht mehr aktuell.",
    22207:"Anfrage zu groß oder leer.",
    22208:"Nicht genug Speicher.",
    22209:"Vollständige JSON-Anfrage erforderlich.",
    22210:"Antwortspeicher fehlt; Aktion nicht ausgeführt.",
    22211:"Unbekannte Anfrage.",
    22212:"Ungültiger Anfragekanal.",
    22213:"Bedienverbindung wurde geschlossen.",
    22214:"Auftrag abgelehnt.",
    22215:"Befehl abgelehnt.",
    22216:"Aktion abgelehnt.",
    22217:"Anfrage abgelehnt.",
    22218:"Anfrage über den separaten Dateikanal senden.",
    22219:"Falscher Ursprung.",
    22220:"Antwort konnte nicht serialisiert werden.",
    22221:"Bedienverbindung fehlt.",
    23000:"G-Code-Quelle für den Planungstest fehlt oder ist ungültig.",
    23001:"Maschinenkonfiguration für den Planungstest ist ungültig.",
    23002:"Nicht genügend Speicher für den privaten Planungstest.",
    23003:"Prüfbahn lässt sich nicht innerhalb der Achsgrenzen zentrieren.",
    23004:"Zeitmessung der Nachfolgeplanung ist ungültig.",
    23005:"Nachfolgeplanung überschreitet ihre Zeitgrenze.",
    23006:"Programm endet vor dem erwarteten Nachfolgefenster.",
    23007:"Nachfolgefenster wurde innerhalb des Vorbereitungslimits nicht bereit.",
    23100:"Gemessene Rechenzeit ist nicht darstellbar.",
    23101:"Virtueller Rechentest überschreitet sein Zykluslimit.",
    23102:"Virtueller Rechentest überschreitet seine Zeitgrenze.",
    23103:"Virtueller Reglerausgang überschreitet die konfigurierte Kappe.",
    23104:"Virtuelle Achsbeschleunigung überschreitet die Grenze.",
    23105:"Virtuelle Vektorbeschleunigung überschreitet die Grenze.",
    23106:"Virtueller Einzelachsauftrag wurde abgelehnt.",
    23107:"Virtueller Einzelachsregler meldet eine Störung.",
    23108:"Virtueller Einzelachsauftrag erreicht den Endpunkt nicht innerhalb der Toleranz.",
    23109:"Virtueller Zyklusschutz hat nicht wie erwartet ausgelöst.",
    23110:"Virtueller Bahnauftrag wurde abgelehnt.",
    23111:"Virtueller Bahnregler meldet eine Störung.",
    23112:"Virtueller Bahnauftrag erreicht den Endpunkt nicht innerhalb der Toleranz.",
    23113:"Virtuelle Trajektorie konnte nicht angelegt werden.",
    23114:"Segment der virtuellen Trajektorie konnte nicht angefügt werden.",
    23115:"Virtuelle Trajektorie konnte nicht bestätigt werden.",
    23116:"Virtuelle Bahnvorbereitung überschreitet ihre Aufrufgrenze.",
    23117:"Virtuelle Bahnvorbereitung meldet eine Störung.",
    23118:"Virtuelle Prüfbahn enthält nicht den erforderlichen Übergang.",
    23119:"Virtuelle Trajektorie konnte nicht gestartet werden.",
    23120:"Virtuelle Trajektorie meldet eine Störung.",
    23121:"Virtuelle Trajektorie erreicht Endpunkt oder geforderte Bahngüte nicht.",
    23122:"Virtueller Nachlauf ist nicht vollständig beendet.",
    23123:"Interner Speicher für den virtuellen Rechentest fehlt.",
    23124:"Speicher für den virtuellen Bahnplan fehlt.",
    23125:"Gesamtdauer des Rechentests ist nicht darstellbar.",
    30000:"Objekt erforderlich.",
    30001:"Unbekannter Parameter.",
    30002:"Anweisungslimit überschritten.",
    30003:"Koordinate ist nicht endlich.",
    30004:"Kreisradius muss größer als null sein.",
    30005:"Kreisbogen: Start- und Endradius stimmen nicht überein.",
    30006:"Ganze Zahl innerhalb des zulässigen Bereichs erforderlich.",
    30007:"Nicht unterstützte NC-Syntax.",
    30008:"Zahl nach dem NC-Wort fehlt.",
    30009:"Zahl zu lang.",
    30010:"Zahl liegt außerhalb des endlichen Bereichs.",
    30011:"Code-/Kennungszahl kann nicht exakt zugeordnet werden.",
    30012:"NC-Wort wird nicht unterstützt.",
    30013:"G-Code wird nicht unterstützt.",
    30014:"Mehrere G-Codes derselben Gruppe.",
    30015:"M-Code wird nicht unterstützt.",
    30016:"Mehrere M-Codes derselben Gruppe.",
    30017:"NC-Wort ist doppelt angegeben.",
    30018:"N muss als Zeilennummer am Anfang stehen.",
    30019:"D ist nur zusammen mit G41/G42 erlaubt.",
    30020:"M6 benötigt eine eigene Zeile, optional mit T.",
    30021:"M0 benötigt eine eigene Zeile ohne weitere Befehle.",
    30022:"O-Programmkennung muss allein stehen.",
    30023:"M98 P benötigt eine exakt ganzzahlige Programmkennung.",
    30024:"M98 benötigt P und optional L, ohne weitere Befehle.",
    30025:"L ist nur bei M98 erlaubt.",
    30026:"M99 muss allein stehen.",
    30027:"G52 benötigt nur X/Y/Z in einer eigenen Zeile.",
    30028:"G61/G64 benötigt eine eigene Zeile; G64 mit expliziter P-Toleranz.",
    30029:"G64 benötigt eine endliche positive P-Konturtoleranz.",
    30030:"G61 akzeptiert keine P-Toleranz.",
    30031:"Zeile ist länger als 4096 Zeichen.",
    30032:"Ungültiger oder verschachtelter Kommentar.",
    30033:"Kommentar nicht geschlossen.",
    30034:"Anweisungen nach schließendem %.",
    30035:"Öffnendes % ist nur vor dem Programm erlaubt.",
    30036:"M99 vor schließendem % fehlt.",
    30037:"Quelldatei überschreitet das Blocklimit.",
    30038:"M99 fehlt vor der nächsten Definition.",
    30039:"Unterprogramme müssen nach M2/M30 stehen.",
    30040:"O-Programmkennung ist doppelt vergeben.",
    30041:"M99 ohne aktives Unterprogramm.",
    30042:"Unterprogramm mit M99 beenden.",
    30043:"Anweisungen nach Programmende.",
    30044:"M99 zum Abschluss des Unterprogramms fehlt.",
    30045:"Schließendes % fehlt.",
    30046:"Unterprogramm ist nicht definiert.",
    30047:"Rekursiver Unterprogrammaufruf.",
    30048:"Zulässige Aufruftiefe überschritten.",
    30049:"Aufgelöstes Programm überschreitet das Blocklimit.",
    30050:"Radiuskorrektur und Abfahrt unterstützen ausschließlich G17.",
    30051:"G64-Konturtoleranz ist nicht endlich.",
    30052:"Werkzeugwechsel erst nach G40 und gültiger Abfahrt.",
    30053:"Einheiten und G52 erst nach G40 und gültiger Abfahrt ändern.",
    30054:"G41/G42 erst nach G40 und gültiger Abfahrt erneut einschalten.",
    30055:"G41/G42 benötigt einen bekannten Werkzeugdurchmesser.",
    30056:"M6 benötigt zuvor eine Werkzeugwahl T.",
    30057:"Lokaler Versatz ist nicht endlich.",
    30058:"F muss eine endliche positive Zahl sein.",
    30059:"S darf nicht negativ sein.",
    30060:"G4 benötigt nichtnegative P-Sekunden ohne Fahrbefehl.",
    30061:"P ist nur mit G4 erlaubt.",
    30062:"Vor Koordinaten muss G0/G1/G2/G3 festgelegt sein.",
    30063:"Vorschub F fehlt vor der Bearbeitung.",
    30064:"Radiuskorrektur unterstützt keine schrägen XYZ-Bahnen/Helix.",
    30065:"Nach G40 ebene lineare X/Y-Abfahrt programmieren.",
    30066:"I/J/K sind nur bei G2/G3 erlaubt.",
    30067:"G2/G3 benötigen eine inkrementelle Kreismitte in der gewählten Ebene.",
    30068:"Kreismittenwort außerhalb der gewählten G17/G18/G19-Ebene.",
    30069:"Ungültiger Unterprogrammaufruf.",
    30070:"Radiuskorrektur würde die benachbarte Kontur verletzen; Anfahrt/Kontur ändern.",
    30071:"Kreisradius ist für den gewählten Fräser zu klein.",
    30072:"Richtungsumkehr bei aktiver Radiuskorrektur ist nicht zulässig.",
    30073:"Tangentiale Konturen lassen sich nicht eindeutig verbinden.",
    30074:"Innenecke besitzt mehrere gleichwertige Schnittpunkte.",
    30075:"Innenecke ist für den Fräser zu eng oder eine Konturstrecke zu kurz.",
    30076:"Außenecke lässt sich nicht als Fräserradiusbogen verbinden.",
    30077:"Anfahrt zum Innenkreis muss innerhalb des korrigierten Kreises beginnen.",
    30078:"Anfahrt zum Außenkreis beginnt innerhalb der korrigierten Kreisbahn.",
    30079:"Tangentiale Anfahrt zum Außenkreis ist zu kurz.",
    30080:"Keine eindeutige kurze tangentiale Anfahrt zum Außenkreis.",
    30081:"Anweisungslimit nach Radiuskorrektur überschritten.",
    30082:"Nicht genügend Speicher.",
    30083:"Koordinatenbereich für Radiuskorrektur überschritten.",
    30084:"Aktive Radiuskorrektur unterstützt ebene X/Y-Konturen und separate Z-Fahrten.",
    30085:"G41/G42 benötigt eine lineare X/Y-Anfahrt und folgende Konturbewegung.",
    30086:"Erste Bewegung mit G41/G42 muss eine lineare X/Y-Anfahrt sein.",
    30087:"Lineare Anfahrt muss länger als der Fräserradius sein.",
    30088:"Radiuskorrektur ist aktiv oder G40-Abfahrt fehlt.",
    30089:"Nach G40 ist eine lineare X/Y-Abfahrt länger als der Fräserdurchmesser erforderlich.",
    30090:"G40 benötigt vor Programmende eine lineare X/Y-Abfahrt.",
    30091:"Radiuskorrektur würde eine unstetige Werkzeugbahn erzeugen.",
    30092:"Ungültiger Werkzeugtabellen-Datenstand.",
    30093:"Ungültiger Werkzeugeintrag.",
    30094:"Doppelte Werkzeugnummer.",
    30095:"Wirksamer Werkzeugdurchmesser außerhalb 0,001…1000 mm.",
    30096:"Werkzeugrevision benötigt eine Werkzeugnummer.",
    30097:"Werkzeugnummer muss ganzzahlig sein.",
    30098:"Werkzeugtabelle wurde geändert. Bitte neu laden und Bahn erneut prüfen.",
    30099:"Gewähltes Werkzeug ist nicht in der Tabelle vorhanden.",
    30100:"Darstellungsgeometrie ist nicht endlich.",
    30101:"Vorschau überschreitet das begrenzte Anweisungslimit.",
    30102:"Nicht genügend Speicher für den analytischen Programmblock.",
    30103:"Segmentlimit der Bahnzeichnung überschritten.",
    30104:"Endliche Zahl erforderlich.",
    30105:"Bearbeitungsart muss clear oder contour sein.",
    30106:"Ungültige Formabmessungen oder Eckenradius.",
    30107:"Fräsparameter müssen größer als null sein.",
    30108:"Fräser passt nicht in die Form oder deren Eckenradius.",
    30109:"Ausräumen: seitliche Zustellung darf höchstens halben Fräserdurchmesser betragen.",
    30110:"Höchstens 100 Bearbeitungen mit gültigem Wiederholungsabstand.",
    30111:"Web-Vorschau zu groß: weniger Wiederholungen/Zustellungen wählen.",
    30112:"Zu viele seitliche Zustellungen.",
    30113:"G-Code überschreitet 512 KiB.",
    30114:"G-Code fehlt.",
    30115:"Vorschau-Fräserdurchmesser muss zwischen 0,001 und 1000 mm liegen.",
    30116:"Unbekannte Programmfunktion.",
    30117:"G-Code überschreitet 512 KiB.",
    30118:"Nicht genügend Speicher für Quellzuordnung.",
    30119:"Analytische Programmkennung konnte nicht erstellt werden.",
    30120:"Analytische Bahnlänge ist nicht endlich.",
    30121:"G-Code-Zeile konnte nicht ausgegeben werden.",
    30200:"Zeichnungsanfrage enthält kein gültiges JSON-Objekt.",
    30201:"Felder der Zeichnungsanfrage fehlen oder sind nicht unterstützt.",
    30202:"Werkzeug- oder Maschinenkontext der Zeichnung fehlt oder ist ungültig.",
    30203:"Geprüfte Programmkennung benötigt 64 kleine Hex-Zeichen.",
    30204:"Zeichnung gehört nicht zum geprüften Programm.",
    30205:"Nicht genügend Speicher für die Bahnzeichnung.",
    30206:"Zeichnung konnte nicht vollständig ausgegeben werden.",
    30207:"Zeichnungsanfrage konnte nicht gelesen werden.",
    30300:"Nominelle Zeit ohne Rampen und Bedienpausen; nicht gemessen.",
    30301:"Aktives Maximaltempo fehlt.",
    30302:"Vorschübe für die Schätzung auf das Maximaltempo begrenzt.",
    30303:"Unbekannte oder nicht darstellbare Bewegungszeit fehlt in der Teilzeit.",
    30304:"Dauer manueller Werkzeugwechsel unbekannt und nicht eingerechnet.",
    30305:"Dauer von M0-Bedienpausen unbekannt und nicht eingerechnet.",
    30306:"Zusätzliches Modell mit Halt an jedem Satz und aktiver Beschleunigung; ohne Übergangsplanung.",
    30307:"Vereinfachte Zeichnung; analytische Bahn unverändert.",
  };
  Object.assign(messages,cpuMessages);
  const phases=['—','Abgebrochen','Ausgänge','Ereignisgrenze','Abgeschlossen','Verweilzeit','Abschluss','Fehlgeschlagen','Störung','Halten','Referenzfahrt','Inaktiv','Laden','M0','Pausiert','Vorbereiten','Prüfung X','Prüfung Y','Prüfung Z','Programm','Resetimpuls','Bereit','Freifahren','Freifahren abbremsen','Lauf','Schalter suchen','Schalter abbremsen','Stillstand bestätigen','Vorbereiten','Tippen','Bremsen','Fahrgrenze','Start abgelehnt'];
  const modes=['Aus','Geschwindigkeit','Zielposition','Referenzfahrt','Halten','Antriebsreset','Ausgänge','Programm','Ereignisbestätigung'];
  const integer=value=>typeof value==='number'&&Number.isSafeInteger(value);
  const validId=value=>integer(value)&&value>=0;
  const scalar=(value,signed=true)=>{
    if(integer(value))return signed||value>=0?String(value):null;
    if(typeof value!=='string'||value.length>21||!(signed?/^-?(?:0|[1-9]\d*)$/:/^(?:0|[1-9]\d*)$/).test(value))return null;
    const n=BigInt(value);return n>=(signed?-9223372036854775808n:0n)&&n<=(signed?9223372036854775807n:18446744073709551615n)?value:null;
  };
  const resources=['','Network.ini','Machine.ini','POS.ini','G-Code','Werkzeuge','Werkzeug','Firmware','GUI','NC-Programm','Bahnzeichnung'];
  const stages=['','Dateistatus','Öffnen','Lesen','Schreiben','Puffer schreiben','Dateikennung','Synchronisieren','Schließen','Kontrolllesen: öffnen','Kontrolllesen: lesen','Kontrolllesen: zu kurz','Kontrolllesen: Inhalt abweichend','Kontrolllesen: zu lang','Kontrolllesen: schließen','Alten Stand sichern','Neuen Stand übernehmen','Vorherigen Stand wiederherstellen','Entfernen','Verzeichnis anlegen','Speicher einbinden','Format prüfen'];
  const probeTypes=['unbekannt','fehlt','Datei','Verzeichnis','anderer Dateityp'];
  const technical=(value,limit)=>typeof value==='string'&&value.length>0?Array.from(value).slice(0,limit).join('').replace(/[\x00-\x1f\x7f]/g,char=>'\\x'+char.charCodeAt(0).toString(16).padStart(2,'0')):null;
  const decimal=value=>typeof value==='number'&&Number.isFinite(value)?String(value).replace('.',','):scalar(value);
  function cpuMessage(value,p){
    const prefix=[],details=[];
    const token=technical(p.token,96),context=technical(p.context,22);
    if(integer(p.resource)&&p.resource>0&&p.resource<resources.length)prefix.push(resources[p.resource]);
    if(integer(p.line)&&p.line>0)prefix.push('Zeile '+p.line);
    if(integer(p.axis)&&p.axis>=0&&p.axis<3)prefix.push('XYZ'[p.axis]);
    if(integer(p.slot)&&p.slot>=0&&p.slot<6)prefix.push('Slot '+'ABCDEF'[p.slot]);
    const text=Object.hasOwn(cpuMessages,value.id)?cpuMessages[value.id]:'Unbekannte Maschinenmeldung · Code '+value.id;
    if(context)details.push('['+context+']');
    if(token&&!prefix.includes(token))details.push('„'+token+'“');
    if(integer(p.word)&&p.word>=65&&p.word<=90)details.push('Wort '+String.fromCharCode(p.word));
    if(integer(p.index)&&p.index>=0)details.push('Index '+p.index);
    if(integer(p.field)&&p.field>=0)details.push('Feldcode '+p.field);
    if(integer(p.stage)&&p.stage>0)details.push(stages[p.stage]??'Dateischritt '+p.stage);
    const fieldUnits={max_speed:'mm/s',home_seek_mm_s:'mm/s',home_release_mm_s:'mm/s',acceleration:'mm/s²',deceleration:'mm/s²',acceleration_cap:'mm/s²',deceleration_cap:'mm/s²',kv:'1/s',path_kv:'1/s',max_error:'mm',tolerance:'mm',path_deadband:'mm',path_tolerance:'mm',mm_per_rev:'mm/U',counts_per_mm:'inc/mm',displacement:'inc'};
    const units={10002:'Byte',10054:'Byte',11001:'Byte',11005:'Byte',11012:'Byte',11045:'Byte',11048:'Byte',12012:'Byte',12023:'Byte',12034:'Dateien',30002:'Anweisungen',30031:'Zeichen',30037:'Blöcke',30048:'Ebenen',30049:'Blöcke',30081:'Anweisungen',30095:'mm',30103:'Segmente',30113:'Byte',30115:'mm',30117:'Byte',20045:'mm/s²',20046:'inc'};
    const unit=units[value.id]??([10023,10026].includes(value.id)&&Object.hasOwn(fieldUnits,token)?fieldUnits[token]:'');
    const number=(key,signed=true)=>{
      const n=['position','got','want','requested','alignment','remainder','items'].includes(key)?scalar(p[key],false):decimal(p[key]);
      if(n!==null)return n;
      const kind=p[key+'_kind'];return integer(kind)?({1:'keine Zahl',2:'+∞',3:'−∞'})[kind]??null:null;
    };
    const addNumber=(key,label,suffix=unit)=>{const n=number(key);if(n!==null)details.push(label+' '+n+(suffix&&n!=='keine Zahl'?' '+suffix:''));};
    addNumber('actual','Ist');addNumber('expected','Soll');addNumber('limit','Grenze');
    const minimum=number('minimum'),maximum=number('maximum');
    if(minimum!==null||maximum!==null)details.push('zulässig '+(minimum!==null?(p.minimum_exclusive===true?'> ':'≥ ')+minimum:'')+(minimum!==null&&maximum!==null?' · ':'')+(maximum!==null?(p.maximum_exclusive===true?'< ':'≤ ')+maximum:'')+(unit?' '+unit:''));
    for(const [key,label,suffix] of [['result','Rückgabe',''],['errno','Fehlercode',''],['position','Byteposition','Byte'],['got','Gelesen/geschrieben','Byte'],['want','Angefordert','Byte'],['requested','Speicherbedarf','Byte'],['alignment','Ausrichtung','Byte'],['remainder','Ausrichtungsrest','Byte'],['items','Elemente','']])addNumber(key,label,suffix);
    for(const [key,label] of [['tmp','Temporäre Datei'],['bak','Sicherung']]){
      const facts=[],type=p[key+'_type'],result=scalar(p[key+'_result']),error=scalar(p[key+'_errno']);
      if(integer(type)&&type>=0&&type<probeTypes.length)facts.push(probeTypes[type]);
      if(result!==null)facts.push('Rückgabe '+result);if(error!==null)facts.push('Fehlercode '+error);
      if(facts.length)details.push(label+': '+facts.join(', '));
    }
    if(validId(value.child_id)&&value.child_id!==0)details.push(message({id:value.child_id}));
    return [...prefix,text,...details].join(' · ');
  }
  function message(value){
    if(value===null||value===undefined)return '';
    if(!value||typeof value!=='object'||Array.isArray(value)||!validId(value.id))return 'Unbekannte Maschinenmeldung';
    if(value.id===0)return '';
    const p=value.params&&typeof value.params==='object'&&!Array.isArray(value.params)?value.params:{};
    if(value.id>=10000)return cpuMessage(value,p);
    let text=Object.hasOwn(messages,value.id)?messages[value.id]:'Unbekannte Maschinenmeldung · Code '+value.id;
    if(integer(p.axis)&&p.axis>=0&&p.axis<3)text='XYZ'[p.axis]+' · '+text;
    if(integer(p.slave)&&p.slave>0)text='Teilnehmer '+p.slave+' · '+text;
    if(integer(p.index)&&p.index>=0&&p.index<=65535){text+=' · 0x'+p.index.toString(16).toUpperCase().padStart(4,'0');if(integer(p.subindex)&&p.subindex>=0&&p.subindex<=255)text+=':'+p.subindex.toString(16).toUpperCase().padStart(2,'0');}
    const sequence=scalar(p.sequence,false);if(sequence!==null)text+=(value.id===4008?' · Zeile ':' · Folge ')+sequence;
    const actual=scalar(p.actual),expected=scalar(p.expected);
    if(value.id===4008&&actual!==null&&expected!==null){
      const mm=n=>(Number(n)/1e6).toLocaleString('de-AT',{maximumFractionDigits:6})+' mm';
      const limit=Number(actual)<Number(expected)?'Untergrenze':'Obergrenze';
      text+=' · Maschinenziel '+mm(actual)+' · '+limit+' '+mm(expected);
    }else if(actual!==null||expected!==null){
      const unit=[1005,1008,1024,1031,1033,1035,1040,1041,1045,1046,1047,2010,2011,3004,3013,3021,6006].includes(value.id)?' µs':'';
      text+=' · '+(actual??'—')+(expected!==null?' / '+expected:'')+unit;
    }
    if(validId(value.child_id)&&value.child_id!==0)text+=' · '+message({id:value.child_id});
    return text;
  }
  const text=(value,p4=false)=>p4?message(value):typeof value==='string'?value:message(value);
  const phase=value=>validId(value)?phases[value]??'Phase '+value:'—';
  const mode=value=>validId(value)?modes[value]??'Reglermodus '+value:'—';
  return Object.freeze({message,text,phase,mode,ids:Object.freeze(Object.keys(messages).map(Number).sort((a,b)=>a-b))});
})();
window.PipNcStatusText=PipNcStatusText;
const PipNcPermissions=Object.freeze({
  native:view=>view?.controller?.runtime==='esp32-p4'&&view.controller.ui_version===12,
  allowed:(view,operation)=>view?.controller?.permissions?.[operation]?.allowed===true,
  reason:(view,operation)=>PipNcStatusText.message(view?.controller?.permissions?.[operation]?.reason)
});
window.PipNcPermissions=PipNcPermissions;
window.PipNcCommitReceipt=(()=>{
  const pending=new Map();
  return Object.freeze({record(commit,resource='storage'){
    if(!commit||commit.committed!==true||typeof commit.cleanup_required!=='boolean')return false;
    const key=typeof resource==='string'&&resource.length>0&&resource.length<=160?resource:'storage';
    if(commit.cleanup_required)pending.set(key,Object.freeze({text:PipNcStatusText.message(commit.message)||PipNcStatusText.message({id:9010}),level:'warning',code:'storage-cleanup'}));
    else pending.delete(key);
    if(typeof renderStatus==='function')renderStatus();return true;
  },notice(resources){
    for(const [key,notice] of pending)
      if(!resources||resources.includes(key.split(':',1)[0]))return notice;
    return null;
  }});
})();
const $ = id => document.getElementById(id);
const pipncGuiRevision='__PIPNC_GUI_REVISION__';
const all = selector => [...document.querySelectorAll(selector)];
const ipadInterface = document.documentElement.dataset.interface === 'ipad';
let coordinateSystem = 'work';
// Appearance belongs to this browser, independently of machine settings or RPCs.
const interfacePreference='volcanonc.interface';
const ipadColorPreference='volcanonc.ipad.color-scheme';
const classicColorPreference='pipnc.appearance';
const pageOptions=new URLSearchParams(location.search);
function appearancePreference(key){try{return localStorage.getItem(key);}catch{return null;}}
function rememberAppearance(key,value){try{localStorage.setItem(key,value);}catch{}}
function applyClassicTheme(view,remember=false){
  const light=view==='light';
  if(light)document.documentElement.dataset.theme='system';
  else delete document.documentElement.dataset.theme;
  document.querySelector('meta[name="theme-color"]')?.setAttribute('content',light?'#f3f4f6':'#000000');
  if(remember)rememberAppearance(classicColorPreference,light?'system':'pipnc');
}
const systemColorScheme=ipadInterface?window.matchMedia('(prefers-color-scheme: dark)'):null;
const savedColor=appearancePreference(ipadColorPreference);
let ipadColor=['light','dark','auto'].includes(savedColor)?savedColor:'auto';
function applyIpadColor(){
  const dark=ipadColor==='dark'||(ipadColor==='auto'&&systemColorScheme.matches);
  document.documentElement.dataset.ipadTheme=dark?'dark':'light';
  document.querySelector('meta[name="theme-color"]')?.setAttribute('content',dark?'#0d1523':'#eaf0f9');
  for(const button of all('[data-ipad-color]'))button.setAttribute('aria-pressed',String(button.dataset.ipadColor===ipadColor));
}
if(ipadInterface){
  applyIpadColor();
  systemColorScheme.addEventListener('change',applyIpadColor);
}else{
  const theme=pageOptions.get('theme');
  if(theme==='classic'||theme==='light')applyClassicTheme(theme,true);
  else applyClassicTheme(appearancePreference(classicColorPreference)==='system'?'light':'classic');
}
function currentInterface(){
  return ipadInterface?'ipad':document.documentElement.dataset.theme==='system'?'light':'classic';
}
function openPreferredInterface(){
  if(location.pathname!=='/'||location.hash)return false;
  const view=appearancePreference(interfacePreference);
  if(view!=='classic'&&view!=='light')return false;
  const destination=new URL('/panel.html',location.href);
  destination.search=location.search;
  destination.searchParams.set('theme',view);
  location.replace(destination);
  return true;
}
window.PipNcTouch?.mount();
const pageNames=['manual',...($('touch-view')?['touch']:[]),'memory','programs','gcode','files','tools','diagnostic','core','settings','help'];
let socket, state = null, commandId = 0, lastStateAt = 0;
const activeJogs = new Map();
let statusError=null,diagnosticsKey=null,motionNotice=null,limitSuppression=null,lastReportedLimit=null;
let touchStatus=null,programStatus=null;
let readyMode = null;
let driveMode = 'endless';
let activePage=null;
let controllerEpoch=null;
let uiReloadRequired=false;
const queries=new Map();
const httpCommands=new Map();
const observerOnly=pageOptions.get('observe')==='1';
const appearanceRoute='settings/appearance';
const pending = new Map();
function createDiagnosticViews({send}){
  let current=null,serial=0;
  function matches(page,next,attempt){
    return !!current&&current.page===page&&current.attempt===attempt&&current.epoch===next?.controller?.epoch&&
      next.controller.view===page&&next.controller.view_id===current.id&&
      (page==='cat'?Array.isArray(next.ethercat?.slaves):page==='core'?!!next.core&&typeof next.core==='object':true);
  }
  return {select(page,attempt,epoch,enabled){
    if(!enabled){current=null;return;}
    if(current?.page===page&&current.attempt===attempt&&current.epoch===epoch)return;
    current={page,attempt,epoch,id:++serial};
    send(attempt,{type:'view',page,view_id:current.id,controller_epoch:epoch});
  },matches,reset(){current=null;}};
}
const diagnosticViews=createDiagnosticViews({send:(attempt,message)=>attempt.send(attempt.hmi?PipNcHmi.encode(message):JSON.stringify(message))});
function syncDiagnosticView(){
  const views={memory:'pos',gcode:'code',tools:'tools',settings:'par',diagnostic:'cat',core:'core'};
  const page=document.hidden?'none':views[activePage]??'none';
  const version=state?.controller?.ui_version;
  diagnosticViews.select(page,socket,controllerEpoch,isConnected()&&state?.controller?.runtime==='esp32-p4'&&
    (version===7||version===8||version===9||version===10||version===11||version===12)&&readyMode===state.mode+':'+controllerEpoch+':'+version);
}
function diagnosticViewMatches(page){
  if(!state)return false;
  return state?.controller?.runtime!=='esp32-p4'||state?.controller?.ui_version<7||
    diagnosticViews.matches(page,state,socket);
}
// Deliberate local gesture; ownership itself remains authoritative on the server.
function controlGestureGuard(root,generation){
  const pressed=new Map(),surface=root.ownerDocument??root;let released=null;
  const button=event=>{const node=event.target?.closest?.('button');return node&&root.contains(node)?node:null;};
  const valid=intent=>intent&&intent.button&&!intent.button.disabled&&!intent.button.hidden
    &&(intent.button.id==='stop'||intent.generation===generation(intent.button));
  root.addEventListener('pointerdown',event=>{
    released=null;const target=button(event);
    pressed.set(event.pointerId,{pointerId:event.pointerId,button:target&&!target.disabled&&!target.hidden?target:null,generation:generation(target)});
  },true);
  surface.addEventListener('pointerup',event=>{
    const intent=pressed.get(event.pointerId);pressed.delete(event.pointerId);
    released=valid(intent)&&intent.button===button(event)?intent:null;
  },true);
  surface.addEventListener('pointercancel',event=>{pressed.delete(event.pointerId);released=null;},true);
  root.addEventListener('click',event=>{
    if(!event.detail&&!event.pointerType)return; // Native keyboard/assistive activation is a new action.
    const intent=released;released=null;
    if(!valid(intent)||intent.button!==button(event)||(event.pointerId!=null&&event.pointerId>=0&&event.pointerId!==intent.pointerId)){
      event.preventDefault();event.stopImmediatePropagation();
    }
  },true);
}
function slideToConfirm(id,caption,commit){
  const node=document.createElement('div');node.id=id;node.className='confirm-slider';
  for(const [key,value] of Object.entries({role:'slider','aria-label':caption+' · nach rechts schieben',
    'aria-valuemin':'0','aria-valuemax':'100','aria-valuetext':'Nach rechts schieben oder Pfeil rechts mehrfach drücken'}))node.setAttribute(key,value);
  node.innerHTML='<span id="'+id+'-caption" class="confirm-caption"></span><span class="confirm-thumb" aria-hidden="true">»</span>';
  let drag=null,progress=0,enabled=false,pinned=false;
  const travel=()=>Math.max(1,node.clientWidth-58);
  const paint=()=>{
    node.setAttribute('aria-valuenow',String(Math.round(pinned?100:progress)));
    node.style.setProperty('--slide-x',(travel()*(pinned?100:progress)/100)+'px');
  };
  const cancel=()=>{const old=drag;drag=null;progress=0;if(old&&node.hasPointerCapture?.(old.id))node.releasePointerCapture(old.id);paint();};
  node.addEventListener('pointerdown',event=>{
    if(!enabled||event.button!==0||event.isPrimary===false){cancel();return;}
    if(event.clientX-node.getBoundingClientRect().left>58)return;
    event.preventDefault();drag={id:event.pointerId,x:event.clientX,y:event.clientY};progress=0;node.setPointerCapture(event.pointerId);paint();
  });
  const updateDrag=event=>{
    if(drag?.id!==event.pointerId)return false;
    event.preventDefault();
    if(Math.abs(event.clientY-drag.y)>45){cancel();return false;}
    progress=Math.max(0,Math.min(100,100*(event.clientX-drag.x)/travel()));paint();return true;
  };
  node.addEventListener('pointermove',updateDrag);
  node.addEventListener('pointerup',event=>{if(!updateDrag(event))return;const accept=enabled&&progress>=95;cancel();if(accept)commit();});
  for(const type of ['pointercancel','lostpointercapture','blur'])node.addEventListener(type,cancel);
  node.addEventListener('keydown',event=>{
    if(!enabled||!['ArrowRight','ArrowLeft','Escape','Home','Enter',' '].includes(event.key))return;
    event.preventDefault();
    if(event.key==='ArrowRight')progress=Math.min(100,progress+10);
    else if(event.key==='ArrowLeft')progress=Math.max(0,progress-10);
    else progress=0;
    paint();
  });
  node.addEventListener('keyup',event=>{if(enabled&&event.key==='ArrowRight'&&progress>=95){cancel();commit();}});
  return {node,cancel,update({visible=true,active=false,busy=false,caption:label=caption}={}){
    enabled=visible&&active&&!busy;pinned=busy;
    node.hidden=!visible;node.tabIndex=enabled?0:-1;
    node.setAttribute('aria-disabled',String(!enabled));node.setAttribute('aria-busy',String(busy));
    document.getElementById(id+'-caption').textContent=label;
    if(enabled)paint();else cancel();
  }};
}
let usbResetSlider=null;

function coreAcknowledgement(view){
  const id=view?.controller?.core_ack_id;
  return Number.isSafeInteger(id)&&id>0?id:null;
}

window.PipNcControlGate=(()=>{
  let api=null,view=null,online=false,readonly=false,pending=null,replyId=null,slider=null,requestedAt=0;
  let presentation=null,presentationGeneration=0;
  let acknowledgement=null,acknowledgementGeneration=0;
  const get=id=>document.getElementById(id);
  const owned=()=>online&&!!view?.can_control;
  const motionLocked=()=>owned()&&view?.controller?.motion_locked===true;
  const nativePolicy=()=>window.PipNcPermissions?.native(view)===true;
  const claimAvailable=()=>online&&!readonly&&(nativePolicy()?window.PipNcPermissions.allowed(view,'take_control'):view?.control_available!==false);
  function paint(){
    const root=get('control-shell');if(!root||!slider)return;
    const hasControl=owned(),native=nativePolicy();
    const startsLocked=motionLocked()||pending==='release_control',locked=!hasControl||startsLocked;
    const recovering=!!view?.capabilities?.recover,acknowledgeId=coreAcknowledgement(view);
    const fault=recovering||(native&&view.controller.core_state==='STOP')||!!view?.controller?.core_ack_required_bits||!!acknowledgeId;
    const kind=locked?'locked':fault?'fault':'ready';
    const pauseSlot=hasControl&&startsLocked&&!fault&&view?.program?.status==='running'&&view.program.can_pause!==false&&
      (!native||PipNcPermissions.allowed(view,'program_pause'));
    root.dataset.state=kind;
    root.classList.toggle('motion-locked',pauseSlot);
    const showAcknowledgement=kind==='fault'&&(native?!!acknowledgeId:recovering);
    const nextPresentation=JSON.stringify([kind,pauseSlot,showAcknowledgement,view?.controller?.epoch,acknowledgeId,native?Object.keys(view.controller.permissions??{}).sort().map(key=>[key,view.controller.permissions[key]?.allowed===true]):null]);
    if(nextPresentation!==presentation){presentation=nextPresentation;presentationGeneration++;}
    const nextAcknowledgement=JSON.stringify([native,showAcknowledgement,view?.controller?.epoch,acknowledgeId,!pending&&
      (native?window.PipNcPermissions.allowed(view,'event_ack'):!view?.busy)]);
    if(nextAcknowledgement!==acknowledgement){acknowledgement=nextAcknowledgement;acknowledgementGeneration++;}
    const hidePrograms=kind!=='ready'&&!pauseSlot;
    const programs=root.querySelector('.program-shell');if(programs){programs.style.visibility=hidePrograms?'hidden':'';programs.inert=hidePrograms;programs.setAttribute('aria-hidden',String(hidePrograms));}
    get('home').hidden=kind!=='ready';
    const recover=get('recover');if(recover)recover.hidden=!showAcknowledgement;
    const notice=get('control-fault');
    notice.hidden=kind!=='fault'||showAcknowledgement;
    if(!notice.hidden){
      const primary=view?.controller?.diagnostics?.primary;
      const poweredOff=native&&primary?.severity==='warning'&&primary.message?.id===6004;
      const label=poweredOff?'Ausgeschaltet':'Störung';
      if(notice.textContent!==label)notice.textContent=label;
      notice.dataset.level=poweredOff?'warning':'critical';
    }
    slider.update({visible:locked,active:claimAvailable(),busy:!!pending,
      caption:!online?'Verbindung fehlt':readonly?'Nur Anzeige':pending?'Freigabe …':!claimAvailable()?'Nicht verfügbar':'Bedienen'});
    get('control-lock').hidden=locked;get('control-lock').disabled=!online||!!pending||(native&&!window.PipNcPermissions.allowed(view,'release_control'));
  }
  function claim(){
    if(!claimAvailable()||pending||(owned()&&!motionLocked()))return;
    pending='take_control';requestedAt=performance.now();
    if(!api.command('take_control'))pending=null;
    paint();api.changed();
  }
  function mount(options){
    api=options;if(get('control-shell'))return;
    const stop=get('stop'),programs=document.querySelector('.program-shell');
    const shell=document.createElement('div');shell.id='control-shell';shell.className='control-shell';shell.setAttribute('aria-label','Bedienfreigabe und Steuerung');stop.before(shell);
    controlGestureGuard(shell,button=>button?.id==='recover'?acknowledgementGeneration:presentationGeneration);
    const area=document.createElement('div');area.className='control-area';
    const actions=document.createElement('div');actions.className='control-actions';
    if(programs)actions.append(programs);
    const recover=get('recover');if(recover){recover.classList.add('control-recover');actions.append(recover);}
    actions.append(get('control-fault'));
    const lock=document.createElement('button');lock.id='control-lock';lock.type='button';lock.className='control-lock';lock.setAttribute('aria-label','Neue Bewegungen sperren');lock.title='Neue Bewegungen sperren';lock.innerHTML='<svg class="icon" viewBox="0 0 24 24" aria-hidden="true"><path d="M7 10V7a5 5 0 0 1 10 0v3M5 10h14v11H5ZM12 14v4"/></svg><small>Lock</small>';lock.hidden=true;
    lock.onclick=()=>{if(!owned()||pending||nativePolicy()&&!window.PipNcPermissions.allowed(view,'release_control'))return;api.endManual();pending='release_control';requestedAt=performance.now();if(!api.command('release_control'))pending=null;paint();api.changed();};
    const old=get('claim');slider=slideToConfirm('claim','Bedienen',claim);
    old.replaceWith(slider.node);
    area.append(actions,get('home'),lock,slider.node);
    shell.append(area,stop);paint();
  }
  return {mount,busy:()=>!!pending,
    commandSent(id,action){if(action===pending)replyId=id;},
    reply(id,ok){if(id!==replyId)return;if(!ok){pending=null;replyId=null;paint();api.changed();}},
    update(next,context){view=next;online=context.fresh;readonly=context.observerOnly;
      if(pending==='take_control'&&owned()&&!motionLocked())api.granted?.();
      if(pending&&((pending==='take_control'&&((owned()&&!motionLocked())||view?.control_available===false))||(pending==='release_control'&&(!owned()||motionLocked()))||!online||performance.now()-requestedAt>3000)){pending=null;replyId=null;slider.cancel();}
      paint();
    }
  };
})();
const signalNodes = new Map(), signalGroups = new Map();
function signalLevel(node) {
  const level=document.createElement('span');level.className='signal-level';
  level.setAttribute('aria-hidden','true');level.textContent='—';node.append(level);return level;
}
function createSignalGroup(name, existing) {
  const names={'Eingänge · Box':['Eingänge','Box-Rückmeldung'], 'Zusatzbits · Box':['Bits','Rohwerte'], 'Ausgänge · gesendet':['Ausgänge','Gesendetes Abbild'], 'Achsen · abgeleitet':['Achsen','Aus Zähleränderungen'], 'Controller':['Controller','Statusbyte']};
  const [title,source]=names[name]??[name,''];
  const card=existing??document.createElement('section');card.className='signal-group signal-card';card.dataset.signalGroup=name;
  const rows=[...card.querySelectorAll('[data-signal-id]')];
  const head=document.createElement('div');head.className='card-head';
  const heading=document.createElement('h2');heading.textContent=title;head.append(heading);
  const note=document.createElement('small');note.className='signal-source';note.textContent=source;
  const list=document.createElement('div');list.className='signal-list';list.append(...rows);
  card.replaceChildren(head,note,list);if(!existing)$('signal-groups').append(card);
  signalGroups.set(name,list);return list;
}
all('[data-signal-group]').forEach(group=>createSignalGroup(group.dataset.signalGroup,group));
all('[data-signal-id]').forEach(node=>signalNodes.set(node.dataset.signalId,
  {node,text:node.querySelector('.signal-text'),level:signalLevel(node),value:null,until:0}));
$('diagnostic-view').querySelector('.signal-note').textContent='Ref/Taster: Betätigung, sonst Rohbit. Ausgänge: gesendetes Abbild; Step/Dir: aus Zähleränderungen abgeleitet.';
function offset(axis) {
  return state?.work_offset?.[axis] ?? ((state?.absolute?.[axis]??0)-(state?.relative?.[axis]??0));
}
function numberText(el,value,signed=false) {
  if(!Number.isFinite(value)){el.textContent='—';el.setAttribute('aria-label','Position unbekannt');return;}
  if(!el.firstElementChild)el.innerHTML='<span class="whole" aria-hidden="true"></span><span class="decimal" aria-hidden="true">.</span><span class="fraction" aria-hidden="true"></span>';
  const clean=Math.abs(value)<.0005?0:value;
  const text=signed?(clean<0?'−':'+')+Math.abs(clean).toFixed(3):clean.toFixed(3);
  const parts=text.split('.');
  el.querySelector('.whole').textContent=parts[0];el.querySelector('.fraction').textContent=parts[1];
  el.setAttribute('aria-label',text);
}
function renderAxisTravel(axis, known) {
  const track=$('travel-'+axis);
  const [min,max]=state?.native_limits?.[axis]??state?.limits?.[axis]??[];
  const position=state?.absolute?.[axis];
  track.hidden=!known||state?.motion_limits_ready===false||!Number.isFinite(position)||!Number.isFinite(min)||!Number.isFinite(max)||min>=max;
  if(track.hidden)return;
  const percent=value=>100*Math.max(0,Math.min(1,(value-min)/(max-min)));
  const [low,high]=state.limits?.[axis]??[min,max];
  const zBlocked=axis==='Z'&&state.slot_z_blocked;
  const start=percent(zBlocked?Math.max(low,position):low),end=percent(high);
  track.style.setProperty('--travel-start',start+'%');
  track.style.setProperty('--travel-width',Math.max(0,end-start)+'%');
  track.style.setProperty('--travel-position',percent(position)+'%');
  for(const side of ['min','max']){
    const bound=state.slot_limits?.[axis]?.[side],marker=track.querySelector('.travel-'+side);
    marker.hidden=!bound;
    if(bound){
      marker.style.left=percent(bound.position)+'%';
      marker.title=`${axis} ${side==='min'?'Min':'Max'} · Slot ${bound.slot} · ${bound.position.toFixed(3)} mm`;
    }
  }
}
function renderPositions() {
  if(stateDisplay.syncing())return;
  const fresh=isFresh()&&state?.hardware_connected!==false;
  const homingAxis=fresh&&state?.operation==='home'?state.homing_phase?.axis:null;
  const machine=coordinateSystem==='machine';
  for(const axis of ['X','Y','Z']) {
    const referencing=axis===homingAxis;
    const known=fresh&&!!state?.referenced?.[axis];
    const counter=fresh&&state?.capabilities?.manual_unreferenced===true;
    const label=$('axis-'+axis),relative=$('rel-'+axis);
    label.closest('.coord').classList.toggle('homing-active',referencing);
    numberText(relative,known||counter?(machine?state.absolute?.[axis]:state.relative?.[axis]):NaN,!ipadInterface);
    if(!known&&!counter&&fresh){
      if(referencing)relative.textContent='Ref. …';
      relative.setAttribute('aria-label',referencing?'Referenzfahrt läuft':'Nicht referenziert');
    }
    $('rel-'+axis).classList.toggle('unreferenced',!known);
    renderAxisTravel(axis,known);
    const slot=known&&!machine?state.slot_zeros?.[axis]:null;
    const machineZero=known&&(machine||(!slot&&state.work_offset?.[axis]===0));
    const zeroSource=slot??(machineZero?'M':'');
    const source=label.querySelector('.axis-zero-source');
    source.hidden=!zeroSource;
    if(source.textContent!==zeroSource)source.textContent=zeroSource;
    label.title=slot?`${axis}-Nullpunkt aus Slot ${slot}`:machineZero?`${axis} · Maschinen-Nullpunkt`:'';
  }
  const reference=$('reference-label');
  const referenced=fresh&&['X','Y','Z'].every(axis=>state?.referenced?.[axis]===true);
  reference.textContent=referenced?'Referenziert · mm':state?.capabilities?.manual_unreferenced?'Nicht referenziert · interner Zähler · mm':'Referenz fehlt · mm';
  if(ipadInterface)reference.dataset.reference=String(referenced);
}
let graphicKey='';
function renderMachine() {
  if(stateDisplay.syncing())return;
  const svg=$('machine-graphic'),w=svg.clientWidth,h=svg.clientHeight;
  if(!w||!h)return;
  const fresh=isFresh()&&state?.hardware_connected!==false;
  const knownXY=fresh&&!!state?.referenced?.X&&!!state?.referenced?.Y;
  const knownZ=fresh&&!!state?.referenced?.Z;
  const signals=describedSignals(state?.monitor);
  const inputs={};for(const a of ['RefX','RefY','RefZ','Taster'])inputs[a]=fresh?(signals.find(s=>s.function===a)?.value??null):null;
  const key=JSON.stringify([w,h,knownXY,knownZ,state?.absolute,state?.work_offset,state?.relative,inputs]);
  if(key===graphicKey)return;graphicKey=key;
  const bounds=state?.native_limits??state?.limits??{X:[0,400],Y:[0,650],Z:[0,125]};
  const span={X:400,Y:650,Z:125},pos={},zero={};
  for(const axis of ['X','Y','Z']) {
    const [lo,hi]=bounds[axis],scale=span[axis]/(hi-lo);
    pos[axis]=(state?.absolute?.[axis]-lo)*scale;
    zero[axis]=(offset(axis)-lo)*scale;
  }
  if(!knownXY){pos.X=200;pos.Y=325;}
  if(!knownZ)pos.Z=60;
  const app=$('panel');
  const v={app,pos,offset:zero,knownXY,knownZ,decor:{surfaces:true,trail:false,controls:!app.classList?.contains?.('ipad-shell')},inputs:{refX:inputs.RefX,refY:inputs.RefY,refZ:inputs.RefZ,probe:inputs.Taster},history:[]};
  svg.setAttribute('viewBox',`0 0 ${w} ${h}`);svg.innerHTML=machinePlan(v,w,h);
}
new ResizeObserver(()=>renderMachine()).observe($('machine-graphic'));
const standalone=matchMedia('(display-mode: standalone)'),fullMode=matchMedia('(display-mode: fullscreen)');
function syncFullscreen() {
  $('fullscreen').hidden=!!document.fullscreenElement||standalone.matches||fullMode.matches||!!navigator.standalone||!document.fullscreenEnabled||typeof document.documentElement.requestFullscreen!=='function';
}
$('fullscreen').onclick=async()=>{window.PipNcTouch?.end();endJog();try{await document.documentElement.requestFullscreen({navigationUI:'hide'});}catch{showError('Vollbild ist in diesem Browserfenster nicht verfügbar.');}syncFullscreen();};
document.addEventListener('fullscreenchange',syncFullscreen);
standalone.addEventListener?.('change',syncFullscreen);fullMode.addEventListener?.('change',syncFullscreen);syncFullscreen();
// One severity scale for every source. At equal severity, global conditions win.
// Reference is a downstream prerequisite: do not report it before connection/control.
function chooseStatus({state,fresh,local=[],motion=null,toolsDirty=false,page='manual',receipt=null,programRun=''}) {
  if(!fresh)return [{text:'Verbinde …',level:'info',scope:'global',code:'connecting',rank:1}];
  const ranks={critical:4,error:3,warning:2,active:1,info:1,ready:0};
  const candidates=[];
  const add=(text,level='info',scope='global',code='',tone=null,extra={})=>{if(text)candidates.push({text,level,scope,code,tone,rank:ranks[level]??1,...extra});};
  const native=PipNcPermissions.native(state);
  if(!native&&state?.controller?.core_state==='STOP'&&state.controller.events_pending===true)add('CORE STOP · Meldungen','warning','global','core-event');
  if(native){
    const diagnostics=state.controller.diagnostics;
    const primary=diagnostics?.primary;
    const step=motionStepStatus(primary,state.jog_mask);
    if(!primary||!Object.hasOwn(ranks,primary.severity))add('Maschinenstatus nicht verfügbar.','warning','global','status');
    else if(state.controller.runtime_mode===5&&primary.severity==='info')add('Firmware wird aktualisiert …','active','global','update');
    else if(step&&['info','ready'].includes(primary.severity))add(step,'active','global','motion');
    else if(state.operation==='home'&&['info','ready'].includes(primary.severity))add(referenceStatus(state),'active','global','home');
    else if(!(programRun&&state.operation==='program'&&primary.message?.id===9004)){
      const paused=state.operation==='program'&&['paused','waiting_tool'].includes(state.program?.status);
      const active=primary.severity==='info'&&diagnostics.state==='busy'&&!paused;
      add(PipNcStatusText.message(primary.message),active?'active':primary.severity,'global','machine-primary',null,
        {priority:2,navigate:({core:'core',reference:'manual',config:'settings'})[primary.source]??null});
    }
  }else {
    if(toolsDirty)add('TOOL nicht gespeichert','warning','global','tools-dirty');
    const storage=state.system?.storage;if(storage?.level)add(storage.message,storage.level,'global','storage');
    const controller=state.controller,info=controller?.diagnostics;
    const p4=controller?.runtime==='esp32-p4';
    const numericMessages=p4&&controller.ui_version===12;
    const nativeMessage=value=>PipNcStatusText.text(value,numericMessages);
    const label=controller?.label??(state.mode==='live'?'ncUSB':'Simulator');
    const diagnosis=()=>{
      if(numericMessages)return nativeMessage(info?.detail)||nativeMessage(info?.validation_error)||nativeMessage(state.message)||'Störung';
      const report=diagnosticSummary(state);
      if(controller?.id!=='ethercat')return label+' · '+report.headline;
      const offline=state.hardware_connected===false||info?.connected===false;
      const text=(info?.state==='fault'?report.headline:info?.detail||report.cause||report.headline).trim();
      const generic=text.replace(/[.!]$/,'');
      if(['Keine aktuellen EtherCAT-Prozessdaten','Keine aktuellen EtherCAT-Diagnosedaten','EtherCAT-Prozessdaten nicht bereit'].includes(generic))return p4?'Keine aktuellen Busdaten.':'Keine Verbindung zur Maschine';
      if(generic==='USB-Störung gespeichert')return 'Störung';
      return text.replace(/^EtherCAT(?:\s*[·:]\s*|-|\s+)/,'')||(p4?'Busstörung.':offline?'Keine Verbindung zur Maschine':'Störung');
    };
    if(state.operation==='recover')add(nativeMessage(state.message)||'Antriebsfehler werden quittiert.','warning','global','recover');
    else if(state.operation==='usb_reset')add(nativeMessage(state.message),'warning','global','usb_reset');
    else if(info?.usb_reset_waiting_ack)add(label+' · '+diagnosticSummary(state).headline,'warning','global','usb_reset_ack');
    else if(info?.state==='fault')add(diagnosis(),'critical','global','fault');
    else if(p4&&info?.state==='busy'){
      const activity=({1:'Startet …',4:'Prüfen …',5:'Firmware wird aktualisiert …',6:'Stoppt …',7:'Startet …',8:'Übernehmen …',9:'Quittieren …',10:'Prüfen …'})[controller.runtime_mode];
      add(state.operation==='home'?referenceStatus(state):activity||nativeMessage(info.detail)||'Auftrag läuft …','active','global','busy');
    }
    else if(!(p4&&info?.state==='stopped')&&(state.hardware_connected===false||info?.connected===false))add(controller?.id==='ethercat'?diagnosis():label+' · keine aktuelle USB-Rückmeldung.'+(info?.detail?' '+info.detail:''),'error','global','usb');
    else if(info?.state==='warning')add(diagnosis(),'warning','global','drive-warning');
    else if(state.capabilities?.recover)add((controller?.id==='ethercat'?'':label+' · ')+'Freigabe fehlt. '+(nativeMessage(state.message)||'Ursache prüfen und Quittieren wählen.'),'error','global','release');
    else if(!state.can_control)add(state.control_available?'Keine Bedienfreigabe · zum Bedienen schieben.':'Bedienfreigabe derzeit nicht verfügbar.','warning','global','owner');
    else if(state.operation==='home')add(referenceStatus(state),'active','global','home');
    else if(!state.busy&&!state.operation&&controller?.motion_ready!==false&&['manual','touch','gcode','memory'].includes(page)){
      const missing=['X','Y','Z'].filter(a=>!state.referenced?.[a]);
      if(missing.length)add(state.capabilities?.manual_unreferenced?'Tippbetrieb ohne Referenz · absolute Fahrgrenzen inaktiv.':'Referenz fehlt: '+missing.join(', ')+' · Ref. wählen.','warning','global','reference');
    }
    if(motion?.text)add(motion.text,'warning','global','limit','stop');
    if(state.message)add(nativeMessage(state.message),'info','global','machine');
    if(receipt?.text)add(receipt.text,receipt.level??'warning','global',receipt.code??'storage-cleanup',null,{priority:1});
    for(const item of local)if(item?.text)add(item.text,item.level??(item.warning?'warning':'info'),'local',item.code??'local');
  }
  candidates.sort((a,b)=>b.rank-a.rank||(b.priority??0)-(a.priority??0)||(a.scope==='global'?0:1)-(b.scope==='global'?0:1));
  const selected=[];
  for(const item of candidates){
    if(selected.some(other=>other.text===item.text))continue;
    // Historical idle messages add noise beside a current problem.
    if(item.code==='machine'&&selected.length)continue;
    selected.push(item);if(selected.length===2)break;
  }
  return selected;
}
function referenceStatus(state){
  const {axis,phase}=state.homing_phase??{};
  const phases={prepare:'Antrieb bereitstellen',seek:'Schalter suchen',seek_braking:'am Schalter bremsen',release:'Schalter freifahren',release_braking:'freien Stillstand bestätigen'};
  const detail=Number.isInteger(phase)&&phase>0?PipNcStatusText.phase(phase):Object.hasOwn(phases,phase)?phases[phase]:null;
  const text=['X','Y','Z'].includes(axis)?'Referenziere '+axis:'Referenziere';
  return text+(detail?' · '+detail:' …');
}
function motionStepStatus(status,jogMask){
  if([29,30,31].includes(status?.step)){
    const axes=['X','Y','Z'].filter((axis,i)=>jogMask?jogMask&(1<<i):axis===status.axis).join(', ');
    if(!axes)return '';
    if(status.step===29)return 'Tippe '+axes;
    if(status.step===30)return 'Bremse '+axes;
    return 'Fahrgrenze '+axes+' erreicht';
  }
  if(!['X','Y','Z'].includes(status?.axis))return '';
  switch(status.step){
    case 15:case 22:case 23:case 25:case 26:return referenceStatus({homing_phase:{axis:status.axis,phase:status.step}});
    default:return '';
  }
}
// A short operational diagnosis; raw transport details remain separately available.
function diagnosticSummary(state,fresh=true){
  const controller=state?.controller??{},info=controller.diagnostics??{};
  const missing=info.reference_missing??['X','Y','Z'].filter(a=>!state?.referenced?.[a]);
  const result={label:controller.label??'Anbindung',level:'info',headline:'Bereit',cause:'',
    connection:info.connected===true?'Aktuell':info.connected===false?'Keine Rückmeldung':'Unbekannt',
    reference:missing.length?'Fehlt: '+missing.join(', '):'Vorhanden'};
  if(!state||!fresh)return {...result,level:'error',headline:'Verbindung zum PipNC-Server fehlt',
    cause:'Angezeigte Boxdaten sind nicht aktuell.'};
  if(state.operation==='usb_reset')return {...result,level:'warning',headline:state.message};
  if(state.operation==='recover')return {...result,level:'warning',headline:PipNcStatusText.text(state.message,controller.runtime==='esp32-p4'&&controller.ui_version===12)||'Antriebsfehler werden quittiert.'};
  if(state.system?.storage?.level==='critical')return {...result,level:'critical',headline:'Systemspeicher fast voll',
    cause:state.system.storage.message};
  if(info.usb_reset_waiting_ack)return {...result,level:'warning',headline:'USB neu verbunden · Quittieren ausstehend'};
  const fault=info.fault_event,flags=fault?.status_flags??info.status_flags;
  const numericMessages=controller.runtime==='esp32-p4'&&controller.ui_version===12;
  if(numericMessages&&(info.state==='fault'||info.state==='warning'))return {...result,level:info.state==='fault'?'critical':'warning',
    headline:PipNcStatusText.message(info.detail)||PipNcStatusText.message(info.validation_error)||'Störung'};
  if(info.state==='fault'){
    result.level='critical';
    result.connection=info.connected?'Aktuell':info.worker_running===false||/^USB angehalten:/.test(info.detail??'')?'USB-Abfrage beendet':'Keine Rückmeldung';
    if(fault?.kind==='motion'){
      result.headline=fault.message||info.detail||'EtherCAT-Motion gestoppt';
      result.cause=info.connected?'Die Verbindung ist aktuell; der Bewegungsauftrag wurde gestoppt.':'EtherCAT-Prozessdaten prüfen.';
    }else if(fault?.kind==='reference'){
      result.headline='Referenzschalter unerwartet betätigt';result.cause=fault.message;
    }else if(fault?.kind==='controller_status'||(!fault&&Number.isInteger(flags)&&(flags&~1))){
      result.headline='Controllerstatus 0x'+Number(flags).toString(16).toUpperCase().padStart(2,'0')+' ungeklärt';
      result.cause=fault?'Die Bedeutung dieses Statusbits ist noch nicht geklärt. Bedienung gesperrt.':
        'Der ursprüngliche Auslöser wurde nicht aufgezeichnet. Dies ist der letzte bekannte Boxstatus.';
    }else{
      result.headline=(fault?.message||info.detail||'USB-Störung gespeichert')
        .replace(/^USB angehalten:\s*/,'').replace(/\s*· Not-Halt lösen und Quittieren wählen\.$/,'');
      result.cause=fault?'PipNC hat die Bedienung gesperrt.':'Der ursprüngliche Auslöser wurde nicht gesondert aufgezeichnet.';
    }
  }else if(info.connected===false||state.hardware_connected===false){
    result.level='error';result.headline=controller.id==='ethercat'?(state.ethercat?.fresh?'EtherCAT-Prozessdaten nicht bereit':'Keine aktuellen EtherCAT-Diagnosedaten'):'Keine aktuelle USB-Rückmeldung';
    result.cause=numericMessages?PipNcStatusText.message(info.detail)||PipNcStatusText.message(info.validation_error)||'':info.detail??'';
  }else if(info.state==='warning'){
    result.level='warning';result.headline=info.detail||'Klemmenwarnung';
  }else if(state.capabilities?.recover){
    result.level='error';result.headline='Controllerfreigabe fehlt';
  }else if(info.state==='busy'||state.busy){
    result.headline=state.operation==='home'?referenceStatus(state):'Bewegung oder Auftrag aktiv';
  }else if(missing.length){
    result.level='warning';result.headline=state.capabilities?.manual_unreferenced?'Tippbetrieb ohne Referenz':'Referenz fehlt';
  }
  return result;
}
function recordMotionLimit(info,fromPointer=false){
  if(!info||!['X','Y','Z'].includes(info.axis)||!Number.isFinite(info.boundary)){
    if(!fromPointer)lastReportedLimit=null;
    return;
  }
  const now=performance.now();
  if(!fromPointer){
    const key=JSON.stringify([info.axis,info.direction,info.boundary,info.kind,info.slot]);
    if(key===lastReportedLimit)return;
    lastReportedLimit=key;
  }
  if(!fromPointer&&limitSuppression&&now<limitSuppression.until&&info.axis===limitSuppression.axis&&info.direction===limitSuppression.direction)return;
  if(fromPointer)limitSuppression=null;
  motionNotice={...info,text:info.kind==='slot_xy'?'Z− gesperrt · außerhalb des XY-Safespace.':info.axis+(info.direction>0?'+':'−')+' · '+(info.kind==='slot'?'Slotgrenze '+info.slot+' · ':info.kind==='test'?'Testgrenze ':'Maschinengrenze ')+Number(info.boundary).toLocaleString('de-AT',{maximumFractionDigits:3})+' mm erreicht.',expires:now+4000};
  renderStatus();
}
function motionIntent(info){
  if(motionNotice&&(info.axis!==motionNotice.axis||info.direction!==motionNotice.direction)){
    limitSuppression={axis:motionNotice.axis,direction:motionNotice.direction,until:performance.now()+150};motionNotice=null;renderStatus();
  }
}
function showError(message,level='error',duration=5000,retryAfter=null,page=activePage) {
  statusError={text:message,level,code:'request',expires:performance.now()+duration,retryAfter,page};
  renderStatus();renderDiagnostics();
}
function programRunStatus(state,submittedTempo=null){
  const program=state?.program;
  if(!program?.run_id||program.native_phase===32||
     (PipNcPermissions.native(state)&&['completed','aborted','error'].includes(program.status)))return '';
  const step=state.controller?.diagnostics?.primary?.step;
  const status=step===14?'paused':program.status;
  const labels={running:'läuft',pausing:'wird pausiert',paused:'pausiert',waiting_tool:'wartet auf Werkzeugwechsel',completed:'fertig',aborted:'abgebrochen',error:'mit Fehler beendet'};
  const label=step===13||program.wait_reason==='m0'?'wartet bei M0':program.wait_reason==='dwell'?(status==='paused'?'Verweilzeit pausiert':'Verweilzeit G4'):labels[status];if(!label)return '';
  const preparing=status==='running'&&[12,28,'loading','preparing'].includes(program.native_phase);
  const pendingPercent=submittedTempo?.run===program.run_id?submittedTempo.percent:null;
  const override=Number.isFinite(pendingPercent)||program.override_preparing;
  const ramping=['running','pausing','paused'].includes(status)&&program.override_revision>program.override_applied_revision&&Number.isFinite(program.override_requested_percent);
  const loadingTempo=preparing&&Number.isFinite(program.override_requested_percent)&&program.override_requested_percent!==program.override_percent;
  const programLabel=`G-Code ${label}`;
  let text=preparing?'G-Code wird vorbereitet':programLabel;
  if(override)text+=` · Tempo ${pendingPercent??program.override_requested_percent} % wird bestätigt`;
  else if(ramping)text+=` · Tempo ${program.override_requested_percent} % wird angepasst`;
  if(preparing&&Number.isFinite(program.loaded_blocks)&&Number.isFinite(program.total_blocks))text+=` · ${program.loaded_blocks} / ${program.total_blocks} Blöcke`;
  if(loadingTempo&&!override)text+=` · Tempo ${program.override_requested_percent} % angefordert`;
  if(Number.isInteger(program.progress_percent)&&program.progress_percent>=0&&program.progress_percent<=100)text+=` · ${program.progress_percent} %`;
  if(Number.isInteger(program.source_line)&&program.source_line>0)text+=` · Zeile ${program.source_line}`;
  if(Number.isFinite(program.elapsed_active_seconds)&&program.elapsed_active_seconds>=0)text+=` · Aktiv ${Math.round(program.elapsed_active_seconds)} s`;
  if(!override&&!loadingTempo&&!ramping&&['running','pausing','paused','waiting_tool'].includes(program.status)&&Number.isFinite(program.remaining_seconds)&&program.remaining_seconds>=0){
    const seconds=Math.ceil(program.remaining_seconds),minutes=Math.ceil(seconds/60);
    text+=seconds<60?` · Rest ca. ${seconds} s`:` · Rest ca. ${minutes} min`;
    if(program.remaining_manual_tool_changes)text+=' + Wechselpause';
    if(program.wait_reason==='m0')text+=' + Bedienpause';
  }
  if(program.wait_reason==='dwell'&&Number.isFinite(program.dwell_remaining_seconds)&&program.dwell_remaining_seconds>=0)
    text+=` · G4 noch ${Math.ceil(program.dwell_remaining_seconds)} s`;
  return text;
}
function paintActionFeedback(notice) {
  const feedback=$('action-feedback');
  const text=notice?.text??'';
  if(feedback.textContent!==text)feedback.textContent=text;
  feedback.hidden=!text;
  if(!text)return;
  const level=notice.level??(notice.warning?'warning':'info');
  if(feedback.dataset.level!==level)feedback.dataset.level=level;
  const host=activePage==='manual'?$('speed').closest('.drive-fields'):
    activePage==='gcode'?$('program-run'):$(activePage+'-view');
  if(host&&feedback.parentElement!==host){
    if(activePage==='manual')host.append(feedback);
    else host.prepend(feedback);
  }
}
function renderStatus() {
  const fresh=isFresh();
  const now=performance.now();
  paintConnectionLabels(fresh);
  const reload=typeof uiReloadRequired!=='undefined'&&uiReloadRequired;
  const native=PipNcPermissions.native(state);
  const motion=motionNotice&&now<motionNotice.expires?motionNotice:null;
  const actionError=statusError?.expires&&now>=statusError.expires?null:statusError;
  const pageNotice=activePage==='touch'?touchStatus:activePage==='gcode'?programStatus:null;
  const receipts=typeof window!=='undefined'?window.PipNcCommitReceipt:null;
  const resources={files:['program'],tools:['tools'],settings:['machine','network'],memory:['pos']}[activePage];
  if(native&&!reload){
    const feedback=[actionError?.page===activePage?actionError:null,
      fresh&&['manual','touch'].includes(activePage)&&motion?{text:motion.text,level:'warning'}:null,
      fresh?pageNotice:null,resources?receipts?.notice(resources):null].find(item=>item?.text);
    paintActionFeedback(feedback);
  }else paintActionFeedback(null);
  const primaryStatus=state?.controller?.diagnostics?.primary;
  const step=primaryStatus?.step;
  const run=fresh&&step!==8&&!primaryStatus?.axis?programRunStatus(state,native?null:programStatus?.submittedTempo):'';
  const list=reload?[{text:'GUI veraltet · Seite neu laden',level:'error',rank:3}]:chooseStatus({state,fresh,page:activePage,programRun:run,
    motion,receipt:native?null:receipts?.notice(),
    toolsDirty:typeof window!=='undefined'&&!!window.PipNcTools?.hasChanges(),
    local:[actionError,pageNotice]});
  if(fresh){
    if(run)list.push({text:run,code:'program',level:step!==13&&step!==14&&['running','pausing'].includes(state.program.status)?'active':'info',navigate:activePage==='gcode'?null:'gcode'});
    else if(!list.length)list.push({text:'Kein Ablauf aktiv',code:'program-idle'});
  }
  const text=list.map(item=>item.text).join(' | ');
  if($('message').textContent!==text)$('message').textContent=text;
  $('message').title=text;
  $('message').classList.toggle('error',list.some(item=>item.rank>=2));
  const primary=list[0];
  $('message').dataset.level=(primary?.rank??0)<2&&list.some(item=>item.level==='active')?'active':primary?.level??'info';
  $('message').classList.toggle('motion-limit',list.some(item=>item.tone==='stop'));
  $('message').classList.toggle('unsaved-warning',list.some(item=>['tools-dirty','core-event'].includes(item.code)));
  const noticePage=list.find(item=>item.navigate&&item.code!=='program')?.navigate??
    (list.some(item=>item.code==='core-event')?'core':list.some(item=>item.code==='tools-dirty')?'tools':list.find(item=>item.code==='program')?.navigate??null);
  const activate=noticePage!==null&&activePage!==noticePage?()=>setView(noticePage):null;
  $('message').classList.toggle('tools-link',!!activate);$('message').tabIndex=activate?0:-1;
  $('message').setAttribute('role',activate?'button':'status');
  $('message').onclick=activate;
  $('message').onkeydown=activate?event=>{if(event.key==='Enter'||event.key===' '){event.preventDefault();activate();}}:null;
}
function mountDiagnostics(){
  if(!state?.controller||typeof state.controller.id!=='string')return;
  if(state?.controller?.id==='ethercat'||state?.controller?.runtime==='esp32-p4'){usbResetSlider?.cancel();usbResetSlider=null;$('adapter-diagnostics')?.remove();return;}
  if($('adapter-diagnostics'))return;
  const section=document.createElement('section');section.id='adapter-diagnostics';
  section.setAttribute('aria-label','Diagnose');
  const summary=document.createElement('div');summary.id='diagnostic-summary';
  const details=document.createElement('details');details.id='diagnostic-details';
  const heading=document.createElement('summary');heading.textContent='Technische Details';
  const body=document.createElement('div');body.id='diagnostic-detail-body';details.append(heading,body);
  const requestError=document.createElement('p');requestError.id='diagnostic-request-error';
  const clear=document.createElement('button');clear.type='button';clear.id='diagnostic-clear-message';clear.textContent='Meldung gelesen';
  clear.onclick=()=>{statusError=null;renderStatus();renderDiagnostics();};
  usbResetSlider=slideToConfirm('diagnostic-usb-reset','USB-Reset',()=>command('usb_reset'));
  usbResetSlider.node.hidden=true;
  section.append(summary,requestError,usbResetSlider.node,clear,details);$('diagnostic-view').prepend(section);
}
function renderDiagnostics(){
  if(state?.controller?.id==='ethercat'||state?.controller?.runtime==='esp32-p4'){usbResetSlider?.cancel();usbResetSlider=null;$('adapter-diagnostics')?.remove();diagnosticsKey=null;return;}
  if(!state?.controller||typeof state.controller.id!=='string')return;
  if(!$('adapter-diagnostics'))mountDiagnostics();
  if(!$('adapter-diagnostics'))return;
  const controller=state?.controller;
  const key=JSON.stringify([controller?.id,controller?.diagnostics,state?.system,state?.operation,state?.controller_restart_required,statusError,isFresh()]);
  if(key===diagnosticsKey)return;diagnosticsKey=key;
  const info=controller?.diagnostics??{},report=diagnosticSummary(state,isFresh());
  const summary=$('diagnostic-summary');summary.replaceChildren();summary.dataset.level=report.level;
  const text=(parent,tag,className,value)=>{const n=document.createElement(tag);n.className=className;n.textContent=value;parent.append(n);return n;};
  const heading=text(summary,'div','diagnostic-heading','');
  text(heading,'span','diagnostic-adapter',report.label);
  text(heading,'h2','',report.headline);
  const facts=text(summary,'dl','diagnostic-facts','');
  for(const [label,value] of [['Rückmeldung',report.connection],['Referenz',report.reference]]){
    const row=document.createElement('div');text(row,'dt','',label);text(row,'dd','',value);facts.append(row);
  }
  const body=$('diagnostic-detail-body'),logWasOpen=body.querySelector('.diagnostic-event-log')?.open;body.replaceChildren();
  const row=(label,value)=>{const r=text(body,'div','diagnostic-detail-row','');text(r,'dt','',label);text(r,'dd','',value);};
  const stamp=at=>new Date(at*1000).toLocaleTimeString('de-AT');
  if(report.cause)row('Einordnung',report.cause);
  if(state?.controller_restart_required)row('USB-Neustart','Bestätigung ausstehend.');
  const event=info.fault_event;
  if(event)row('Erster Fehler · '+stamp(event.at),event.message+(event.operation?' · '+event.operation:''));
  if(event?.motion?.axis){const m=event.motion;row('Fahrt beim Fehler',m.axis+' · geplant '+Number(m.velocity_mm_s??0).toFixed(1)+' mm/s · '+m.pending_packets+' Pakete / '+m.pending_ms+' ms voraus');}
  if(info.recovery_error)row('Quittieren · '+stamp(info.recovery_error.at),info.recovery_error.message);
  if(info.detail&&info.detail!==event?.message)row('Letzte Meldung',info.detail);
  if(info.status_flags!=null)row('Letzter Boxstatus','0x'+Number(info.status_flags).toString(16).toUpperCase().padStart(2,'0')+(info.connected?'':' · nicht aktuell'));
  if(info.status_fault_bits)row('Fehlerbits (Maske 0x22)','0x'+Number(info.status_fault_bits).toString(16).toUpperCase().padStart(2,'0'));
  if(info.status_hint_bits)row('Zusätzliche Statusbits','0x'+Number(info.status_hint_bits).toString(16).toUpperCase().padStart(2,'0')+' · Bedeutung nicht zugeordnet');
  const storage=state?.system?.storage;
  if(storage)row('Systemspeicher',storage.message||(storage.free_bytes!=null?(storage.free_bytes/1024**3).toFixed(1)+' GiB frei':'Unbekannt'));
  if(info.trace)row('USB-Rohmitschnitt',info.trace.error?'Protokollfehler: '+info.trace.error:info.trace.budget_reached?'Pausiert · Speicherbudget belegt. Kein Fahrfehler.':info.trace.truncated?'Pausiert · Größenlimit erreicht. Kein Fahrfehler.':Math.round(info.trace.bytes/1024)+' KiB aufgezeichnet');
  const history=info.events??[];
  if(history.length){
    const log=document.createElement('details');log.className='diagnostic-event-log';log.open=!!logWasOpen;
    const head=document.createElement('summary');head.textContent='Ereignisverlauf ('+history.length+')';log.append(head);
    const list=document.createElement('ol');
    for(const item of [...history].reverse())text(list,'li','',stamp(item.at)+' · '+({recovered:'Quittiert',recovery_failed:'Quittieren fehlgeschlagen',status_hint:'Statushinweis',usb_reset:'USB-Reset'}[item.kind]??'Störung')+' · '+item.message);
    log.append(list);body.append(log);
  }
  const request=statusError?.text??'';
  $('diagnostic-request-error').textContent=request;$('diagnostic-request-error').hidden=!request;
  $('diagnostic-clear-message').hidden=!statusError;
}
function updateProgramStatus(notice) {
  programStatus=notice;renderStatus();
}
function isConnected() { return socket?.readyState === WebSocket.OPEN; }
function isFresh() { return !!state&&!(typeof uiReloadRequired!=='undefined'&&uiReloadRequired)&&isConnected() && performance.now() - lastStateAt < freshnessWindow(state); }
function controls() {
  const connected=isFresh(),displayFresh=connected&&!stateDisplay.syncing();
  window.PipNcControlGate?.update(state,{fresh:connected,observerOnly:observerOnly||stateDisplay.syncing()});
  const native=PipNcPermissions.native(state),localPending=!!window.PipNcControlGate?.busy();
  const control=displayFresh&&state?.can_control&&!localPending,limitsReady=state?.motion_limits_ready!==false;
  const permitted=operation=>displayFresh&&!localPending&&PipNcPermissions.allowed(state,operation);
  const channelBusy=typeof bulkChannelBusy==='function'&&bulkChannelBusy();
  const programActive=['running','pausing','paused','waiting_tool'].includes(state?.program?.status);
  const baseReady = native?displayFresh:control && state?.hardware_connected !== false && state?.controller?.motion_ready!==false && state?.controller?.diagnostics?.state!=='fault';
  const motionLocked=state?.controller?.motion_locked===true,ready=baseReady&&!motionLocked;
  const touchActive=!!window.PipNcTouch?.active();
  const baseIdle=baseReady&&!state.busy&&!activeJogs.size&&!touchActive,idle=baseIdle&&!motionLocked;
  const cap = state?.capabilities ?? {axes:["X","Y","Z"],home:true,park:true,probe:true,outputs:true};
  const referenced = state && Object.values(state.referenced).every(Boolean);
  const rawOutputs=native?undefined:state?.ethercat?.do,actuatorsOff=state?.controller?.runtime==='esp32-p4'
    ?Number.isInteger(rawOutputs)&&rawOutputs>=0&&rawOutputs<=255&&(rawOutputs&0xfe)===0:rawOutputs===0;
  $("stop").disabled = !isConnected()||!!(socket?.hmi&&(!socket.hmiEpoch||uiReloadRequired));
  const acknowledgeId=coreAcknowledgement(state);
  const acknowledging=!!acknowledgeId&&[...pending.values()].some(entry=>entry.coreAckId===acknowledgeId);
  $("recover").disabled = native?!acknowledgeId||acknowledging||!permitted('event_ack'):!control || !cap.recover || !!state?.busy;
  $("recover").textContent = (native?acknowledging:state?.operation==='recover')?'Quittieren …':'Quittieren';
  $("recover").title = native?'CORE-Meldung quittieren':state?.controller?.id==='ethercat'
    ? 'Antriebsfehler quittieren · Motorfreigaben bleiben aus; danach REF'
    : 'Controllerstörung quittieren';
  const resetting=state?.operation==='usb_reset';
  usbResetSlider?.update({visible:!!cap.usb_reset,active:!!control&&activePage==='diagnostic',
    busy:resetting,caption:resetting?'USB-Reset …':'USB-Reset'});
  $("probe-check").hidden = !cap.probe_check;
  $("probe-check").disabled = native?!permitted('probe_check'):!idle || !!state?.spindle || !!state?.coolant;
  $("home").disabled = native?!permitted('home'):!idle || !cap.home || !!state?.spindle || !!state?.coolant || (state?.controller?.id==='ethercat'&&!actuatorsOff);
  $("park").disabled = native?!permitted('park'):!idle || !cap.park || !referenced || !limitsReady;
  $("probe").disabled = native?!permitted('probe'):!idle || !cap.probe || !referenced || !!state?.spindle || !!state?.coolant;
  all("[data-drive]").forEach(b => {
    if(native){
      const blocked=window.PipNcTouchModel?.directionBlocked?.(state,b.dataset.axis,Number(b.dataset.sign));
      const contact=activeJogs.get(b.dataset.axis);
      const held=contact?.button===b;
      b.disabled=!!blocked||!!(contact&&!held)||!(permitted(driveMode==='distance'?'move':'jog')||(displayFresh&&state?.can_control===true&&held));
      return;
    }
    const axisReady = ready && limitsReady && !touchActive && cap.axes.includes(b.dataset.axis) && (referenced||cap.manual_unreferenced===true);
    b.disabled = driveMode === 'distance' ? !(axisReady && idle && cap.distance!==false) : !(axisReady && (!state.busy || activeJogs.get(b.dataset.axis)?.button===b));
  });
  const outputLocked=!baseReady||!cap.outputs||programActive||['home','probe','probe_check','recover','path','program'].includes(state?.operation);
  $("spindle").disabled = native?!permitted(state?.spindle?'spindle_off':'spindle_on'):outputLocked || (!state?.spindle && (motionLocked || !limitsReady || !!state?.busy || touchActive));
  $("coolant").disabled = native?!permitted(state?.coolant?'coolant_off':'coolant_on'):outputLocked || (!state?.coolant && (motionLocked || !limitsReady || !!state?.busy || touchActive));
  ["distance", "speed"].forEach(id => $(id).disabled = native?!displayFresh||!PipNcPermissions.allowed(state,'edit_machine'):!baseIdle);
  const speedLimits=$('manual-axis-speed-limits'),limitText=window.PipNcTouchModel?.speedLimitText(state,connected)??'';
  speedLimits.textContent=limitText;speedLimits.hidden=!limitText;
  all('[data-drive-mode]').forEach(b=>b.disabled=native?!displayFresh||!!activeJogs.size||touchActive:!!state?.busy||!!activeJogs.size||touchActive);
  const commitReady=displayFresh&&!localPending&&!touchActive&&!activeJogs.size&&!channelBusy;
  const editing={connected,nativePolicy:native,canEdit:native?displayFresh&&!observerOnly&&PipNcPermissions.allowed(state,'edit_machine'):state?.controller?.runtime==='esp32-p4'?displayFresh&&!observerOnly&&state?.can_control===true:undefined,
    canSave:!!control&&!touchActive&&!state?.busy&&!programActive&&!state?.spindle&&!state?.coolant,simulation:state?.mode!=='live',controllerEpoch:state?.controller?.epoch,controllerId:state?.controller?.id,page:activePage,
    changeToken:displayFresh&&diagnosticViewMatches('par')?state?.par?.change_token:undefined};
  const legacyReads=state?.controller?.runtime!=='esp32-p4'||state?.controller?.ui_version<7;
  window.PipNcSettings?.update({...editing,canSave:native?commitReady&&PipNcPermissions.allowed(state,'settings_save'):editing.canSave,
    canSaveNetwork:displayFresh&&!channelBusy&&!observerOnly&&PipNcPermissions.allowed(state,'network_save'),readReady:legacyReads||(displayFresh&&activePage==='settings'&&diagnosticViewMatches('par'))});
  window.PipNcTools?.update({...editing,canSave:native?commitReady&&PipNcPermissions.allowed(state,'tools_save'):editing.canSave,readReady:legacyReads||(displayFresh&&activePage==='tools'&&diagnosticViewMatches('tools'))});
  window.PipNcProgramFiles?.update({...editing,visible:activePage==='files',connected:displayFresh&&(!native||!!httpRequestTransport()),
    canSave:native?PipNcPermissions.allowed(state,'file_save'):editing.canSave,commitBlocked:native&&channelBusy,connection:socket});
  window.PipNcMaintenance?.update(displayFresh?state:null);
  window.PipNcAdapterDiagnostics?.update(state?.controller);
  window.PipNcEthercat?.update(state,{fresh:displayFresh,details:displayFresh&&diagnosticViewMatches('cat'),canRecover:native?permitted('recover'):!!control,protect:controlGestureGuard,
    onRecover:()=>{statusError=null;command('recover');}});
  window.PipNcCore?.update(state,{fresh:displayFresh,details:displayFresh&&diagnosticViewMatches('core')});
  window.PipNcMemory?.update(state,{fresh:native?displayFresh:displayFresh&&state?.hardware_connected!==false,
    idle:native?commitReady&&PipNcPermissions.allowed(state,'workspace_save'):!!baseIdle&&!programActive,page:activePage,details:displayFresh&&diagnosticViewMatches('pos')});
  window.PipNcTouch?.update({...state,can_control:native?displayFresh&&state?.can_control===true:!!ready},{fresh:displayFresh,page:activePage});
}
function command(action, data = {}) {
  if((action!=='stop'||socket?.hmi)&&typeof uiReloadRequired!=='undefined'&&uiReloadRequired){showError('Seite neu laden.','warning');return false;}
  if (action==='stop'?(!isConnected()||socket?.hmi&&!socket.hmiEpoch):!isFresh()) { showError("Keine aktuelle Verbindung. Befehl nicht gesendet."); return false; }
  if(stateDisplay.syncing()&&!['stop','jog_stop','touch_end','touch_release','touch_brake','release_control'].includes(action)){
    showError('Anzeige wird synchronisiert · keine neue Bedienaktion.','warning');return false;
  }
  if (action !== "stop" && action !== "take_control" && !state?.can_control) {
    showError("Ein anderes Fenster bedient die Maschine."); return false;
  }
  if(action==='take_control'&&state?.control_available===false&&!state?.can_control){showError('Bedienfreigabe derzeit nicht verfügbar.','warning');return false;}
  if(state?.controller?.motion_locked===true&&(['home','jog_start','move','touch_begin','touch_grab','touch_delta','park','probe','probe_check','path_move'].includes(action)||(action==='output'&&data.value!==false)||(action==='touch_release'&&data.coast===true))){showError('Bewegungsstarts gesperrt.','warning');return false;}
  if(window.PipNcControlGate?.busy()&&!['stop','take_control','release_control','jog_stop','touch_release','touch_brake','touch_end','event_ack'].includes(action)){showError('Bedienfreigabe wird aktualisiert.','warning');return false;}
  const bulk=state?.controller?.runtime==='esp32-p4'&&Array.isArray(state.controller.bulk_commands)&&['clear_offsets','clear_offset','slot_zero_all','slot_store','slot_zero','slot_limit','slot_z_guard'].includes(action)&&state.controller.bulk_commands.includes(action);
  const transport=bulk?httpRequestTransport():null;
  if(bulk&&!transport){showError('Dateikanal noch nicht verfügbar. Aktion nicht gesendet.');return false;}
  const bulkRelease=bulk?reserveBulkChannel():null;
  if(bulk&&!bulkRelease){showError('Dateizugriff läuft. Bitte warten.','warning');return false;}
  const id = ++commandId;
  const attempt=socket,epoch=controllerEpoch,message={type:"command", id, action, ...data,...(action==='stop'&&data.scope!=='manual'?{}:{controller_epoch:epoch})};
  window.PipNcTouch?.commandSent?.(id,action,data);window.PipNcControlGate?.commandSent(id,action);
  pending.set(id, {at:performance.now(),page:activePage,coreAckId:action==='event_ack'?data.event_id:null,manualInput:['touch_begin','touch_grab','touch_delta','jog_start','move'].includes(action),
    jogToken:(action==='jog_start'||action==='jog_stop')&&state?.controller?.runtime==='esp32-p4'?data.token:null,
    touchToken:action.startsWith('touch_')&&state?.controller?.runtime==='esp32-p4'?data.token:null});
  if(bulk){
    const abort=new AbortController();httpCommands.set(id,{attempt,epoch,abort:()=>abort.abort()});
    sendHttpMessage(message,transport,attempt,epoch,abort.signal).finally(bulkRelease);
  }else attempt.send(attempt.hmi?PipNcHmi.encode(message):JSON.stringify(message));
  return true;
}
// Only idempotent view reads may wait for the bulk channel. Writes and motion
// requests are never queued or retried. Queued reads remain bound to the
// originating socket, epoch and page; obsolete navigation cannot become work.
let bulkChannelActive=null;
const bulkReadQueue=[];
const bulkViewReads=new Set(['settings_read','network_read','tools_read','program_read','program_list']);
function bulkReadContext(){return {attempt:socket,epoch:controllerEpoch,page:typeof activePage==='string'?activePage:null};}
function bulkReadCurrent(context){return context.attempt===socket&&context.epoch===controllerEpoch&&context.page===(typeof activePage==='string'?activePage:null)&&isFresh();}
function obsoleteBulkRead(){const error=new Error('Leseansicht wurde gewechselt.');error.name='AbortError';return error;}
function cancelQueuedBulkReads(message){while(bulkReadQueue.length)bulkReadQueue.shift().reject(new Error(message));}
function drainBulkReads(){
  if(bulkChannelActive)return;
  while(bulkReadQueue.length){
    const entry=bulkReadQueue.shift();
    if(!bulkReadCurrent(entry.context)){entry.reject(obsoleteBulkRead());continue;}
    const release=reserveBulkChannel();
    Promise.resolve().then(entry.run).then(entry.resolve,entry.reject).finally(release);
    return;
  }
}
function reserveBulkChannel(){
  if(bulkChannelActive)return null;
  const reservation={};bulkChannelActive=reservation;
  return ()=>{if(bulkChannelActive===reservation){bulkChannelActive=null;drainBulkReads();}};
}
function bulkChannelBusy(){return bulkChannelActive!==null;}
function shortProgramRequest(action){
  return state?.controller?.runtime==='esp32-p4'&&state.controller.ui_version===12&&
    ['program_pause','program_resume','program_abort','program_override'].includes(action)&&
    Array.isArray(state.controller.command_requests)&&state.controller.command_requests.includes(action);
}
function request(action,data={}) {
  if(state?.controller?.runtime!=='esp32-p4'||action==='state_barrier'||shortProgramRequest(action))return requestNow(action,data);
  const context=bulkReadContext(),run=()=>bulkReadCurrent(context)?requestNow(action,data):Promise.reject(obsoleteBulkRead());
  if(!bulkReadCurrent(context))return requestNow(action,data);
  const release=reserveBulkChannel();
  if(release)return run().finally(release);
  if(!bulkViewReads.has(action))return Promise.reject(new Error('Dateizugriff läuft. Bitte warten.'));
  // A bounded set of page reads; repeated reads of the same dataset share the
  // pending operation. No command or persistent mutation enters this queue.
  const key=action+':'+JSON.stringify(data);
  const prior=bulkReadQueue.find(entry=>entry.key===key&&entry.context.attempt===context.attempt&&entry.context.epoch===context.epoch&&entry.context.page===context.page);
  if(prior)return prior.promise;
  for(let i=bulkReadQueue.length-1;i>=0;i--)if(!bulkReadCurrent(bulkReadQueue[i].context)){bulkReadQueue.splice(i,1)[0].reject(obsoleteBulkRead());}
  if(bulkReadQueue.length>=4)return Promise.reject(new Error('Leseanfrage bereits vorgemerkt.'));
  let resolve,reject;const promise=new Promise((yes,no)=>{resolve=yes;reject=no;});
  bulkReadQueue.push({key,context,run,resolve,reject,promise});return promise;
}
function requestNow(action,data={}) {
  if(typeof uiReloadRequired!=='undefined'&&uiReloadRequired)return Promise.reject(new Error('Seite neu laden.'));
  if(!isFresh())return Promise.reject(new Error('Keine aktuelle Verbindung.'));
  if(state?.controller?.motion_locked===true&&['program_start','program_resume','program_park','program_override'].includes(action))return Promise.reject(new Error(action==='program_override'?'Bedienung gesperrt.':'Bewegungsstarts gesperrt.'));
  if(stateDisplay.syncing()&&!['state_barrier','settings_read','network_read','tools_read','program_read','program_compile','program_pause','program_abort'].includes(action))return Promise.reject(new Error('Anzeige wird synchronisiert · keine neue Bedienaktion.'));
  if(['program_start','program_park','program_resume','program_override'].includes(action)&&(!state?.can_control||window.PipNcControlGate?.busy()))return Promise.reject(new Error('Bedienung gesperrt · zuerst zum Bedienen schieben.'));
  const http=state?.controller?.runtime==='esp32-p4'&&action!=='state_barrier'&&!shortProgramRequest(action);
  const transport=http?httpRequestTransport():null;
  if(http&&!transport)return Promise.reject(new Error('Dateikanal noch nicht verfügbar. Bitte aktuellen Zustand abwarten.'));
  const id='request-'+(++commandId);
  const epoch=controllerEpoch,attempt=socket,abort=http?new AbortController():null;
  return new Promise((resolve,reject)=>{
    const timer=setTimeout(()=>failRequestTransport(id,attempt,epoch,new Error('Anfrage nicht bestätigt. Bitte erneut laden.')),http?transport.timeout:15000);
    const receiptResource=action==='settings_save'?'machine':action==='network_save'?'network':action==='tools_save'?'tools':['program_save','program_delete'].includes(action)?'program:'+data.name:null;
    queries.set(id,{resolve,reject,timer,epoch,attempt,action,receiptResource,receiptStarted:false,abort:abort?()=>abort.abort():null,uncertainMotion:state?.controller?.runtime==='esp32-p4'&&['program_start','program_resume'].includes(action)});
    const message={type:'request',id,action,data,controller_epoch:epoch};
    if(http)sendHttpMessage(message,transport,attempt,epoch,abort.signal);
    else attempt.send(attempt.hmi?PipNcHmi.encode(message):JSON.stringify(message));
  });
}
function httpRequestTransport(){
  const c=state?.controller;
  if(c?.runtime!=='esp32-p4'||c.request_url!=='/api/ui-request'||typeof c.request_token!=='string'||!/^[0-9a-f]{32}$/.test(c.request_token))return null;
  const value=c.request_timeout_ms;
  return {url:c.request_url,token:c.request_token,timeout:Number.isInteger(value)&&value>=1000&&value<=150000?value:150000};
}
async function httpFailureMessage(response){
  const fallback=`Dateikanal: HTTP ${response.status}. Stand neu laden.`;
  if(!/^application\/json(?:\s*;|$)/i.test(response.headers?.get?.('Content-Type')??''))return fallback;
  const reader=response.body?.getReader?.();if(!reader)return fallback;
  try{
    let bytes=0,text='';const decoder=new TextDecoder('utf-8',{fatal:true});
    for(;;){
      const part=await reader.read();if(part.done)break;
      bytes+=part.value.byteLength;
      if(bytes>4096){await reader.cancel();return fallback;}
      text+=decoder.decode(part.value,{stream:true});
    }
    text+=decoder.decode();const message=JSON.parse(text);
    const detail=message?.ok===false?(message.message&&typeof message.message==='object'?PipNcStatusText.message(message.message):
      typeof message.error==='string'&&message.error.trim()&&message.error.length<=512?message.error:''):'';
    return detail?`Dateikanal: ${detail} (HTTP ${response.status})`:fallback;
  }catch{return fallback;}finally{reader.releaseLock();}
}
function acceptedWriteReceipt(query,attempt){return ['settings_save','network_save','tools_save','program_save','program_delete'].includes(query?.action)&&query.receiptStarted===true&&query.attempt===attempt;}
function receiveReply(message,attempt,channel='WebSocket',boundEpoch=null){
  if(attempt!==socket)return;
  const currentQuery=queries.get(message.id),receipt=acceptedWriteReceipt(currentQuery,attempt);
  if(boundEpoch!==null&&boundEpoch!==controllerEpoch&&!(receipt&&currentQuery.epoch===boundEpoch))return;
  if(message.type==='result'){
    const query=queries.get(message.id);
    if(query&&(!query.attempt||query.attempt===attempt)){
      clearTimeout(query.timer);queries.delete(message.id);
      if(query.epoch!==controllerEpoch&&!receipt)query.reject(new Error('Steuerung neu verbunden · Antwort verworfen.'));
      else if(message.ok){
        if(query.receiptResource)window.PipNcCommitReceipt?.record(message.data?.commit,query.receiptResource);
        query.resolve(message.data);
      }else query.reject(new Error(PipNcStatusText.message(message.message)||message.error||'Anfrage abgelehnt.'));
    }
  }else if(message.type==='ack'||message.type==='error'){
    const sent=pending.get(message.id);
    if(sent!==undefined){
      $('latency').textContent=`${channel} · ${Math.round(performance.now()-sent.at)} ms`;
      pending.delete(message.id);httpCommands.delete(message.id);
      if(message.type==='ack'&&message.commit)window.PipNcCommitReceipt?.record(message.commit,'pos');
      if(message.type==='ack'&&sent.jogToken)
        for(const jog of activeJogs.values())if(jog.token===sent.jogToken)jog.acknowledged=true;
      if(message.type==='ack'&&sent.manualInput&&statusError?.retryAfter!=null&&message.id>statusError.retryAfter){
        statusError=null;renderStatus();renderDiagnostics();
      }
      window.PipNcTouch?.acknowledged?.(message.id,message.type==='ack');window.PipNcControlGate?.reply(message.id,message.type==='ack');
    }
    if(message.type==='error'){
      if(sent?.jogToken){
        for(const jog of activeJogs.values())if(jog.token===sent.jogToken)forgetJog(jog);
      }
      if(sent?.touchToken){
        const touch=window.PipNcTouch;
        if(!(touch?.tokens?.()??[touch?.token()]).includes(sent.touchToken))return;
        if(message.message?.id===20013)return; // An old sample cannot authorize motion.
        if(message.message?.id===20012){
          if(!touch.contactEnded?.(sent.touchToken)&&!touch.cancelToken?.(sent.touchToken,false))touch.end();
          return;
        }
        if(!touch.cancelToken?.(sent.touchToken))touch.end();
      }
      if(!sent?.jogToken&&!sent?.touchToken)window.PipNcTouch?.end();
      const text=message.message&&typeof message.message==='object'?PipNcStatusText.message(message.message):message.error||
        ((state?.controller?.runtime!=='esp32-p4'||state.controller.ui_version!==12)&&typeof message.message==='string'?message.message:'')||'Befehl abgelehnt.';
      if([20040,20042].includes(message.message?.id))showError(text,'warning',4000,sent?.manualInput?message.id:null,sent?.page);
      else if([20043,20047].includes(message.message?.id))showError(text,'warning',4000,null,sent?.page);
      else showError(text,'error',undefined,null,sent?.page);
      if(sent?.jogToken||sent?.coreAckId)controls();
      else if(activeJogs.size)endJog();
    }
  }
}
function failRequestTransport(id,attempt,epoch,error){
  const query=queries.get(id);if(!query||query.attempt!==attempt)return;
  clearTimeout(query.timer);queries.delete(id);query.abort?.();query.reject(error);
  // A failed HTTP exchange cannot establish whether an accepted start/resume
  // reached the browser. Withdraw only this still-current owner connection.
  if(query.uncertainMotion&&attempt===socket&&epoch===controllerEpoch&&attempt?.readyState===WebSocket.OPEN){
    try{stopAll('manual');}finally{attempt.close();}
  }
}
function sendHttpMessage(message,transport,attempt,epoch,signal){
  const current=()=>attempt===socket&&attempt?.readyState===WebSocket.OPEN&&epoch===controllerEpoch;
  const replyCurrent=()=>attempt===socket&&attempt?.readyState===WebSocket.OPEN&&(epoch===controllerEpoch||
    (acceptedWriteReceipt(queries.get(message.id),attempt)&&queries.get(message.id).epoch===epoch));
  return Promise.resolve().then(()=>{
    if(!current()||signal.aborted)throw new Error('Anbindung wurde gewechselt.');
    const exchange=fetch(transport.url,{method:'POST',credentials:'same-origin',headers:{'Content-Type':attempt.hmi?'application/octet-stream':'application/json','X-PipNC-Session':transport.token},
      body:attempt.hmi?PipNcHmi.encode(message):JSON.stringify(message),signal});
    const query=queries.get(message.id);if(message.type==='request'&&acceptedWriteReceipt({...query,receiptStarted:true},attempt)&&query.epoch===epoch)query.receiptStarted=true;
    return exchange;
  }).then(async response=>{
    if(!replyCurrent())throw new Error('Anbindung wurde gewechselt. Antwort verworfen.');
    if(!response.ok)throw new Error(await httpFailureMessage(response));
    const reply=attempt.hmi?PipNcHmi.decode(await response.arrayBuffer()):await response.json();
    if(!replyCurrent())throw new Error('Anbindung wurde gewechselt. Antwort verworfen.');
    if(!reply||reply.id!==message.id||(message.type==='request'?(reply.type!=='result'||typeof reply.ok!=='boolean'):!['ack','error'].includes(reply.type)))throw new Error('Dateikanal: Antwort passt nicht zur Anfrage. Stand neu laden.');
    receiveReply(reply,attempt,'HTTP',epoch);
  }).catch(error=>{
    if(message.type==='request'){
      failRequestTransport(message.id,attempt,epoch,error);
    }else if(httpCommands.has(message.id)){
      httpCommands.delete(message.id);
      if(!current()){pending.delete(message.id);return;}
      // No invented ACK: the existing unacknowledged-command watchdog still
      // stops/closes the connection if this mutation's outcome is unknown.
      showError(error.message||'Dateiaktion nicht bestätigt. Stand neu laden.');
    }
  });
}
function abortHttpCommands(){cancelQueuedBulkReads('Verbindung getrennt. Bitte erneut laden.');for(const entry of httpCommands.values())entry.abort();httpCommands.clear();}
function numeric(id, label) {
  const raw = $(id).value.trim().replace(",", ".");
  const value = raw === "" ? NaN : Number(raw);
  if (!Number.isFinite(value) || value <= 0) { showError(`${label}: bitte eine positive Zahl eingeben.`); $(id).focus(); return null; }
  return value;
}
function manualSpeed(axis) {
  const speed=numeric('speed','Geschwindigkeit');
  if(speed===null||!PipNcPermissions.native(state))return speed;
  const limit=state.axis_max_speed?.[axis],hasLimit=Number.isFinite(limit)&&limit>0;
  if(speed>=.1&&(!hasLimit||speed<=limit))return speed;
  const range=hasLimit?'0,1 bis '+limit.toLocaleString('de-AT',{maximumFractionDigits:3}):'mindestens 0,1';
  showError(`${axis} · Tempo ${range} mm/s eingeben.`,'warning',4000,commandId);
  return null;
}
function endJog(target=null,refresh=true) {
  let ended=false;
  for(const jog of target?[target]:activeJogs.values()){
    if(!forgetJog(jog))continue;
    command("jog_stop",{token:jog.token});
    ended=true;
  }
  if(ended&&refresh)controls();
}
function forgetJog(jog) {
  if(activeJogs.get(jog.axis)!==jog)return false;
  activeJogs.delete(jog.axis);
  jog.button.classList.remove("held");
  return true;
}
function clearJogs() {
  for(const jog of activeJogs.values())forgetJog(jog);
}
function startJog(button,contact) {
  const {axis,sign}=button.dataset;
  if(driveMode!=='endless'||button.disabled||!isFresh()||!['X','Y','Z'].includes(axis)||
    activeJogs.has(axis)||(!PipNcPermissions.native(state)&&activeJogs.size))return;
  if(contact.pointerId!==undefined&&[...activeJogs.values()].some(jog=>jog.pointerId===contact.pointerId))return;
  const speed=manualSpeed(axis);
  if(speed===null)return;
  if(contact.pointerId!==undefined){
    try{button.setPointerCapture(contact.pointerId);}catch{return;}
  }
  const token=`${Date.now()}-${++commandId}`;
  const jog={...contact,button,axis,token,observed:false};
  activeJogs.set(axis,jog);
  button.classList.add('held');
  if(!command('jog_start',{axis,direction:Number(sign),speed,token}))forgetJog(jog);
  controls();
}
function endPointerJog(event) {
  for(const jog of activeJogs.values())if(jog.pointerId===event.pointerId){endJog(jog);return;}
}
function stopAll(scope) {
  window.PipNcTouch?.end(false);
  clearJogs();
  command("stop",scope==='manual'?{scope:'manual'}:{});controls();
}
const ethercatSignalCatalog=Object.fromEntries(['X','Y','Z'].map(axis=>['ethercat-ref-'+axis,{
  label:'Ref'+axis,function:'Ref'+axis,group:'Eingänge · EtherCAT',description:`EL7041 ${axis} Input 1 · Statusbit 11 · aktiv high`
}]));
function describedSignals(monitor){
  return (monitor?.signals??[]).map(item=>ethercatSignalCatalog[item.id]?{...item,...ethercatSignalCatalog[item.id]}:item);
}
function renderSignals(monitor) {
  if (!monitor) return;
  const signals=describedSignals(monitor);
  for (const node of all('[data-input-function]')) {
    const item = signals.find(item => item.function === node.dataset.inputFunction);
    node.classList.toggle("on",item?.value === true);
    node.classList.toggle("unknown",item?.value == null);
    node.title = item?.description ?? "Keine Boxdaten";
    node.setAttribute("aria-label",`${node.dataset.inputFunction}: ${item?.value == null ? "unbekannt" : item.value ? "betätigt" : "frei"}`);
  }
  $("signal-raw").textContent = monitor.simulated ? "SIMULATION · keine Hardwarewerte" : `IO ${monitor.io_hex} · ST ${monitor.status_hex} · Seq ${monitor.sequence ?? "—"}`;
  for (const item of signals) {
    let entry = signalNodes.get(item.id);
    if (!entry) {
      const group = signalGroups.get(item.group)??createSignalGroup(item.group);
      const node = document.createElement("span"); node.className = "signal";
      node.dataset.signalId = item.id;
      const dot = document.createElement("i"); dot.className = "signal-dot";
      const text = document.createElement("span"); text.className='signal-text'; node.append(dot,text); group.append(node);
      entry = {node,text,level:signalLevel(node),value:item.value,until:0}; signalNodes.set(item.id,entry);
    }
    if (entry.value !== item.value) {entry.until = performance.now()+1200; entry.value=item.value;}
    entry.text.textContent = item.label + (item.display ? ` ${item.display}` : "");
    entry.level.textContent=item.value==null?'—':item.value?'1':'0';
    entry.node.title = item.description;
    entry.node.classList.toggle("on",item.value === true);
    entry.node.classList.toggle("unknown",item.value === null);
    entry.node.classList.toggle("changed",performance.now()<entry.until);
  }
}
function render(next) {
  const epoch=next.controller?.epoch??null;
  if(controllerEpoch!==null&&epoch!==controllerEpoch){
    cancelQueuedBulkReads('Steuerung neu verbunden · Anfrage verworfen.');
    window.PipNcTouch?.end(false);
    clearJogs();
    pending.clear();readyMode=null;programStatus=null;statusError=null;motionNotice=null;limitSuppression=null;lastReportedLimit=null;graphicKey='';
    for(const [id,query] of queries){if(acceptedWriteReceipt(query,socket))continue;clearTimeout(query.timer);queries.delete(id);query.abort?.();query.reject(new Error('Steuerung neu verbunden · Anfrage verworfen.'));}
    abortHttpCommands();
    window.PipNcSettings?.invalidateController();window.PipNcTools?.invalidateController();
  }
  controllerEpoch=epoch;
  state = next; lastStateAt = performance.now();
  if(activeJogs.size){
    if(!state.can_control||state.controller?.motion_locked===true)clearJogs();
    else if(PipNcPermissions.native(state)){
      for(const jog of activeJogs.values()){
        if(window.PipNcTouchModel?.directionBlocked?.(state,jog.axis,Number(jog.button.dataset.sign))){
          endJog(jog,false);
        }else if(jog.acknowledged&&Number.isInteger(state.jog_mask)){
          if(state.jog_mask&(1<<"XYZ".indexOf(jog.axis)))jog.observed=true;
          else if(jog.observed)forgetJog(jog);
        }
      }
    }else if(!state.busy&&pending.size===0)clearJogs();
  }
  if(state.hardware_connected===false||state.capabilities?.recover||!['X','Y','Z'].every(a=>state.referenced?.[a])){motionNotice=null;lastReportedLimit=null;}
  else {
    if(state.touch?.target_velocity_mm_s&&['X','Y','Z'].includes(state.touch.axis))
      motionIntent({axis:state.touch.axis,direction:Math.sign(state.touch.target_velocity_mm_s)});
    recordMotionLimit(state.touch?.limit);
  }
  // UI5/6 legacy, UI7 views and explicit UI8–12 receipts. UI12 machine
  // diagnostics carry numeric IDs; unknown future majors get no ACK.
  const advertised=state.controller?.ui_version;
  const uiVersion=Number.isInteger(advertised)&&advertised>=12?12:advertised===11?11:advertised===10?10:advertised===9?9:advertised===8?8:advertised===7?7:advertised===6?6:5;
  const readyKey=state.mode+':'+controllerEpoch+':'+uiVersion;
  if(socket?.hmi&&socket.hmiEpoch===controllerEpoch)readyMode=readyKey;
  else if (readyMode !== readyKey && socket?.readyState === WebSocket.OPEN) {
    const ready={type:'ready',ui_version:uiVersion,mode:state.mode,controller_epoch:controllerEpoch};
    if(state.controller?.gui_revision!==undefined)ready.gui_revision=pipncGuiRevision;
    socket.send(JSON.stringify(ready));
    readyMode = readyKey;
  }
  syncDiagnosticView();
  window.PipNcPrograms?.updateState(next,{details:isFresh()&&!stateDisplay.syncing()&&diagnosticViewMatches('code')});
  // Faults, ownership, touch tickets and control gates are accepted for every
  // state. Expensive position/SVG painting uses only the latest state below.
  renderStatus();controls();
}
function paintConnectionLabels(online) {
  const indicator=$('mode');
  const stale=typeof uiReloadRequired!=='undefined'&&uiReloadRequired;
  const text=stale?'Veraltet':online?'Online':'Offline';
  if(indicator.textContent!==text)indicator.textContent=text;
  indicator.dataset.connection=stale?'stale':online?'online':'offline';
  $('reload-gui').hidden=!stale;
  if(stale)indicator.title='Seite neu laden.';
  else if(online)indicator.title='';
}
function paintState() {
  if(!state)return;
  $('panel').dataset.displayStale='false';
  $('build').textContent=typeof state.firmware_version==='string'?' '+state.firmware_version:'';
  renderSignals(state.monitor);
  renderDiagnostics();
  renderPositions();
  renderMachine();
  $('machine-graphic').style.visibility='';
  $('machine-graphic').setAttribute('aria-busy','false');
  for (const name of ["spindle", "coolant"]) {
    $(name).classList.toggle("on", state[name]);
    $(name).setAttribute("aria-pressed", String(state[name]));
  }
  renderStatus();
}
function createStateDisplay({now,frame,cancel,paint,sync,barrier,visible,timer,clearTimer,stall=500}) {
  let generation=0,pendingFrame=0,latest=null,lastSeq=0,epoch=null;
  let receivedAt=null,paintedAt=null,waiting=false,started=false,answered=false,failed=false;
  let waitAfter=0,afterReply=0,phaseAt=0,deadline=null;
  function invalidate() {
    generation++;
    if(pendingFrame)cancel(pendingFrame);pendingFrame=0;
    if(deadline!==null)clearTimer(deadline);deadline=null;
    started=false;answered=false;failed=false;afterReply=0;
  }
  function fail() {
    if(deadline!==null)clearTimer(deadline);deadline=null;
    failed=true;sync(true,true);
  }
  function arm(token) {
    if(deadline!==null)clearTimer(deadline);
    deadline=timer(()=>{if(token===generation&&waiting)fail();},stall);
  }
  function begin() {
    invalidate();waiting=true;waitAfter=lastSeq;sync(true,false);
  }
  function startBarrier() {
    if(!waiting||started||!visible()||lastSeq<=waitAfter)return;
    started=true;phaseAt=now();const token=generation;arm(token);
    // A reply is ordered behind already sent states on this exact socket.
    // At most one older, unsent state can remain in the server's state slot.
    Promise.resolve().then(()=>{if(token===generation&&!failed)return barrier();throw new Error('Synchronisierung verworfen.');}).then(()=>{
      if(token!==generation||!waiting||failed)return;
      if(now()-phaseAt>=stall){fail();return;}
      answered=true;afterReply=0;
    },()=>{if(token===generation&&waiting)fail();});
  }
  function schedule() {
    if(pendingFrame||!latest||!visible())return;
    const token=generation;
    pendingFrame=frame(()=>{
      if(token!==generation)return;
      pendingFrame=0;
      if(!visible()||!latest)return;
      if(!waiting&&paintedAt!==null&&now()-paintedAt>=stall)begin();
      if(waiting){startBarrier();return;}
      paintedAt=now();paint(latest);
    });
  }
  return {
    syncing:()=>waiting,
    receive(next,accept) {
      if(!Number.isSafeInteger(next.seq)||next.seq<=lastSeq)return false;
      const nextEpoch=next.controller?.epoch??null;
      if(latest&&nextEpoch!==epoch){
        const wasWaiting=waiting;invalidate();paintedAt=null;
        if(wasWaiting){waitAfter=lastSeq;sync(true,false);}
      }
      if(!waiting&&visible()&&((receivedAt!==null&&now()-receivedAt>=stall)||(paintedAt!==null&&now()-paintedAt>=stall)))begin();
      epoch=nextEpoch;lastSeq=next.seq;latest=next;receivedAt=now();
      accept(next);
      if(waiting&&answered&&!failed) {
        if(now()-phaseAt>=stall)fail();
        else if(++afterReply>=2){
          if(deadline!==null)clearTimer(deadline);deadline=null;
          waiting=false;paintedAt=null;sync(false,false);
        }
      }
      startBarrier();schedule();return true;
    },
    requestPaint:schedule,
    resume(){begin();schedule();},
    reset(){invalidate();latest=null;lastSeq=0;epoch=null;receivedAt=paintedAt=null;waiting=false;sync(false,false);}
  };
}
function syncPositionDisplay(waiting,failed) {
  // Retain the last picture during a transport/barrier gap. It is explicitly
  // stale and cannot grant authority; only a newly accepted picture replaces it.
  if(waiting||!state)$('panel').dataset.displayStale='true';
  $('machine-graphic').setAttribute('aria-busy',String(waiting||!state));
  window.PipNcPrograms?.displaySynchronized?.(!waiting,{retain:true});
  if(waiting){
    $('reference-label').textContent=failed?'Anzeige nicht synchron · neu laden':'Anzeige wird synchronisiert …';
  }
  controls();renderStatus();
}
const stateDisplay=createStateDisplay({now:()=>performance.now(),frame:callback=>requestAnimationFrame(callback),
  cancel:id=>cancelAnimationFrame(id),paint:paintState,sync:syncPositionDisplay,
  barrier:()=>request('state_barrier'),visible:()=>!document.hidden,
  timer:(callback,ms)=>setTimeout(callback,ms),clearTimer:id=>clearTimeout(id)});
const guiReloadKey='pipnc.gui-auto-reload';
let guiReloadPending=false,guiRevisionConfirmed=false;
function validGuiRevision(value){
  return typeof value==='string'&&/^[a-f0-9]{64}$/.test(value);
}
function hasGuiDrafts(){
  return window.PipNcSettings?.hasChanges()||window.PipNcTools?.hasChanges()||window.PipNcPrograms?.hasChanges?.();
}
function maybeAutoReloadGui(){
  if(!guiReloadPending||document.hidden)return;
  guiReloadPending=false;
  if(hasGuiDrafts())return;
  // Keep one attempt across document loads until a matching state is adopted.
  try{
    if(sessionStorage.getItem(guiReloadKey)!==null)return;
    sessionStorage.setItem(guiReloadKey,'1');
  }catch{return;}
  location.reload();
}
function requireGuiReload(autoReload){
  guiReloadPending=autoReload;uiReloadRequired=true;readyMode=null;
  for(const query of queries.values()){clearTimeout(query.timer);query.abort?.();query.reject(new Error('Seite neu laden.'));}
  queries.clear();abortHttpCommands();pending.clear();window.PipNcTouch?.end(false);
  clearJogs();
  stateDisplay.reset();diagnosticViews.reset();
  window.PipNcPrograms?.updateState(null,{details:false});controls();renderStatus();
  maybeAutoReloadGui();
}
function connect() {
  if(typeof uiReloadRequired!=='undefined'&&uiReloadRequired)return;
  const scheme = location.protocol === "https:" ? "wss" : "ws";
  try {
    const hmi=typeof PipNcHmi!=='undefined';
    const query=hmi?(observerOnly?'?hmi=1&observe=1':'?hmi=1'):(observerOnly?'?observe=1':'');
    socket = new WebSocket(`${scheme}://${location.host}/ws${query}`);
    if(hmi){socket.binaryType='arraybuffer';socket.hmi=true;}
  } catch (error) {
    $("mode").title = `Verbindung blockiert: ${error}`;
    controls();renderStatus();
    setTimeout(connect,3000);
    return;
  }
  const attempt = socket;
  stateDisplay.reset();
  const connectTimeout = setTimeout(() => {
    if (attempt === socket && (!lastStateAt || performance.now()-lastStateAt>3000)) {
      $("mode").title = "Keine Serverantwort";
      attempt.close();
    }
  },3000);
  socket.onmessage = event => {
    if(attempt!==socket||(attempt.hmi&&uiReloadRequired))return;
    let message;
    try{message=attempt.hmi?PipNcHmi.decode(event.data,!!attempt.hmiEpoch):JSON.parse(event.data);}
    catch{attempt.close();return;}
    if(message.type==='hello'){
      if(uiReloadRequired)return;
      attempt.hmiEpoch=message.epoch;
      attempt.send(PipNcHmi.encode({type:'ready',ui_version:12,mode:'live',controller_epoch:message.epoch,gui_revision:pipncGuiRevision}));
      return;
    }
    if(message.type==='version_mismatch'){
      clearTimeout(connectTimeout);requireGuiReload(false);return;
    }
    if (message.type === "state") {
      clearTimeout(connectTimeout);
      if(typeof uiReloadRequired!=='undefined'&&uiReloadRequired)return;
      const advertised=message.controller;
      const localRevision=typeof pipncGuiRevision==='undefined'?'':pipncGuiRevision;
      const staleBundle=(localRevision.length===64||advertised?.gui_revision!==undefined)&&advertised?.gui_revision!==localRevision;
      if(advertised?.runtime==='esp32-p4'&&(staleBundle||advertised.ui_version_mismatch===true||Number.isInteger(advertised.ui_version)&&advertised.ui_version>12)){
        requireGuiReload(staleBundle&&validGuiRevision(localRevision)&&validGuiRevision(advertised.gui_revision)&&
          message.busy===false&&!state?.busy&&!state?.can_control&&!activeJogs.size&&!window.PipNcTouch?.active()&&
          !pending.size&&!httpCommands.size&&![...queries.values()].some(query=>query.receiptResource||query.uncertainMotion)&&!hasGuiDrafts());
        return;
      }
      if(advertised?.runtime==='esp32-p4'&&advertised.epoch===controllerEpoch)closeStaleConnection(performance.now(),true);
      if(stateDisplay.receive(message,render)){
        const controller=message.controller;
        if(!guiRevisionConfirmed&&controller?.runtime==='esp32-p4'&&validGuiRevision(localRevision)&&controller.gui_revision===localRevision){
          guiRevisionConfirmed=true;
          try{sessionStorage.removeItem(guiReloadKey);}catch{}
        }
        // Receipt flow control is independent of painting, visibility and
        // authority. Only the socket/epoch that accepted this known UI8–12 state may ACK.
        if(attempt===socket&&attempt.readyState===WebSocket.OPEN&&controller?.runtime==='esp32-p4'&&(controller.ui_version===8||controller.ui_version===9||controller.ui_version===10||controller.ui_version===11||controller.ui_version===12)&&
           typeof controller.epoch==='string'&&/^p4-[0-9a-f]{16}$/.test(controller.epoch)&&controller.epoch===controllerEpoch&&
           Number.isSafeInteger(message.seq)&&message.seq>0){
          const ack={type:'state_ack',seq:message.seq,controller_epoch:controller.epoch};
          attempt.send(attempt.hmi?PipNcHmi.encode(ack):JSON.stringify(ack));
        }
        window.PipNcPrograms?.connected();
      }
    }
    else receiveReply(message,attempt);
  };
  socket.onclose = () => {
    if(attempt!==socket)return;
    clearTimeout(connectTimeout);
    readyMode = null;
    diagnosticViews.reset();
    for(const query of queries.values()){clearTimeout(query.timer);query.abort?.();query.reject(new Error('Verbindung getrennt. Bitte erneut versuchen.'));}queries.clear();
    abortHttpCommands();
    window.PipNcTouch?.end(false);
    pending.clear(); state = null;
    window.PipNcPrograms?.updateState(null,{details:false});
    stateDisplay.reset();
    clearJogs();
    $("latency").textContent = "WebSocket · — ms";
    lastStateAt = 0;
    renderStatus();
    $('reference-label').textContent='Letzter Stand · Verbindung fehlt';
    controls();
    if(!(typeof uiReloadRequired!=='undefined'&&uiReloadRequired))setTimeout(connect, 1500);
  };
  socket.onerror = () => {if(attempt===socket)$("mode").title = "Verbindungsfehler";};
}
$("reload-gui").onclick = () => {if(uiReloadRequired)location.reload();};
$("stop").onclick = () => stopAll();

$("probe-check").onclick = () => command("probe_check");
$("recover").onclick = () => {
  if($("recover").disabled||$("recover").hidden)return;
  statusError=null;
  const event_id=coreAcknowledgement(state);
  if(event_id){if(command('event_ack',{event_id}))controls();}
  else if(!PipNcPermissions.native(state))command('recover');
};
all("[data-action]").forEach(b => b.onclick = () => {
  if(b.disabled)return;
  if(b.dataset.action==='park'&&state?.controller?.id==='ethercat'){
    const parking=window.PipNcPrograms?.park();
    parking?.catch(error=>showError(error.message||'Parkfahrt konnte nicht gestartet werden.'));
  }
  else command(b.dataset.action);
});
function setView(page) {
  const openAppearance=page===appearanceRoute;
  if(openAppearance)page='settings';
  if(!pageNames.includes(page))page='manual';
  window.PipNcTouch?.end();endJog();if(page!==activePage)window.scrollTo(0,0);activePage=page;$('panel').dataset.view=page;
  for(const name of pageNames)$(name+'-view').hidden=name!==page;
  all('[data-page]').forEach(button=>{const selected=button.dataset.page===page;button.classList.toggle('selected',selected);if(selected)button.setAttribute('aria-current','page');else button.removeAttribute('aria-current');});
  $('view-switch').setAttribute('aria-expanded',String(page==='diagnostic'));
  syncDiagnosticView();
  if(state?.controller?.ui_version>=7)window.PipNcPrograms?.updateState(state,{details:diagnosticViewMatches('code')});
  window.PipNcPrograms?.viewChanged(page);
  history.replaceState(null,'','#'+(openAppearance?appearanceRoute:page));
  if(page==='manual')stateDisplay.requestPaint();
  if(page==='settings')window.PipNcSettings?.open(openAppearance?'appearance':null);
  if(page==='tools')window.PipNcTools?.open();
  if(page==='help')window.PipNcHelp?.init();
  renderStatus();controls();
}
const navigationItems={
  touch:{short:'TOUCH',name:'Touchachsen',path:'M5 3v18M12 3v18M19 3v18M3 7h4M10 12h4M17 17h4'},
  manual:{short:'MAN',name:'Manuell',path:'M12 3v18M3 12h18M9 6l3-3 3 3M9 18l3 3 3-3M6 9l-3 3 3 3M18 9l3 3-3 3'},
  memory:{short:'POS',name:'Positionen',symbol:'#i-zero'},
  programs:{short:'GEN',name:'Generator',path:'M4 4h6v6H4ZM14 4h6v6h-6ZM4 14h6v6H4ZM14 14h6v6h-6Z'},
  gcode:{short:'CODE',name:'G-Code',path:'M4 5h16M4 10h12M4 15h16M4 20h12'},
  files:{short:'CARD',name:'SD-Dateien',path:'M5 3h10l4 4v14H5ZM8 5v5m4-5v5m4-3v3M8 17h8'},
  tools:{short:'TOOL',name:'Werkzeuge',path:'M8 3h8v7H8ZM9 10v7l3 4 3-4v-7M9 13l6 2m-6 0 6 2'},
  help:{short:'HLP',name:'Befehlsreferenz',path:'M4 3h16v18H4ZM9 8a3 3 0 0 1 6 0c0 2-3 2-3 4m0 4v1'},
  diagnostic:{short:'CAT',name:'EtherCAT-Diagnose',path:'M5 3h14v10h-4v4H9v-4H5ZM8 3v5m3-5v5m3-5v5m3-5v5M12 17v4M5 21h14'},
  core:{short:'CORE',name:'Steuerungswerte',path:'M7 7h10v10H7ZM9 1v4m6-4v4M9 19v4m6-4v4M1 9h4m-4 6h4M19 9h4m-4 6h4'},
  settings:{short:'PAR',name:'Parameter',path:'M9.19 5.05 10.26 2.15 13.74 2.15 14.81 5.05 16.62 6.09 19.66 5.57 21.40 8.58 19.43 10.96 19.43 13.04 21.40 15.42 19.66 18.43 16.62 17.91 14.81 18.95 13.74 21.85 10.26 21.85 9.19 18.95 7.38 17.91 4.34 18.43 2.60 15.42 4.57 13.04 4.57 10.96 2.60 8.58 4.34 5.57 7.38 6.09Z M15 12a3 3 0 1 0-6 0 3 3 0 0 0 6 0'}
};
all('[data-page]').forEach(button=>{
  const item=navigationItems[button.dataset.page];
  const label=document.createElement('span');label.className='nav-label';
  const icon=document.createElementNS('http://www.w3.org/2000/svg','svg');
  icon.setAttribute('viewBox','0 0 24 24');icon.setAttribute('class','nav-icon');
  icon.setAttribute('aria-hidden','true');icon.setAttribute('focusable','false');
  const shape=document.createElementNS('http://www.w3.org/2000/svg',item.symbol?'use':'path');
  shape.setAttribute(item.symbol?'href':'d',item.symbol??item.path);icon.append(shape);
  const text=document.createElement('span');
  text.textContent=ipadInterface?(button.dataset.ipadName??(button.dataset.page==='touch'?'Touch':item.name)):item.short;
  label.append(icon,text);button.replaceChildren(label);
  button.title=item.name;button.setAttribute('aria-label',item.name);
  button.onclick=()=>setView(button.dataset.page);
});
window.addEventListener('hashchange',()=>setView(location.hash.slice(1)));
if(ipadInterface){
  const coordinateButtons=all('[data-coordinate-system]');
  for(const button of coordinateButtons)button.addEventListener('click',()=>{
    if(stateDisplay.syncing())return;
    coordinateSystem=button.dataset.coordinateSystem;
    for(const choice of coordinateButtons)choice.setAttribute('aria-pressed',String(choice===button));
    renderPositions();
  });
  window.addEventListener('pipnc:layout-change',()=>{window.PipNcTouch?.end();endJog();});
}
all('[data-drive-mode]').forEach(b=>b.onclick=()=>{
  endJog();driveMode=b.dataset.driveMode;
  all('[data-drive-mode]').forEach(button=>{const selected=button===b;button.classList.toggle('selected',selected);button.setAttribute('aria-pressed',String(selected));});
  $('distance-field').hidden=driveMode!=='distance';controls();
});
all("[data-drive]").forEach(b => b.addEventListener('click',()=> {
  if(driveMode!=='distance')return;
  const distance = numeric("distance", "Distanz"), speed = manualSpeed(b.dataset.axis);
  if (distance !== null && speed !== null) command("move", {axis:b.dataset.axis, direction:Number(b.dataset.sign), distance, speed});
}));
for (const name of ["spindle", "coolant"]) $(name).onclick = () => command("output", {output:name, value:!state[name]});
all("input").forEach(input => input.addEventListener("focus", () => input.select()));
all("[data-drive]").forEach(button => {
  button.addEventListener("contextmenu", event => event.preventDefault());
  button.addEventListener("pointerdown",event=>{
    if(driveMode!=='endless'||event.button!==0||button.disabled)return;
    event.preventDefault();
    startJog(button,{pointerId:event.pointerId});
  });
  for(const type of ["pointerup","pointercancel","lostpointercapture"])button.addEventListener(type,event=>{
    const jog=activeJogs.get(button.dataset.axis);
    if(jog?.button===button&&jog.pointerId===event.pointerId)endJog(jog);
  });
  button.addEventListener('keydown',event=>{
    if(driveMode!=='endless'||![' ','Enter'].includes(event.key))return;
    event.preventDefault();if(event.repeat)return;
    startJog(button,{key:event.key});
  });
  button.addEventListener('keyup',event=>{
    const jog=activeJogs.get(button.dataset.axis);
    if(jog?.button===button&&jog.key===event.key){event.preventDefault();endJog(jog);}
  });
  button.addEventListener('blur',()=>{
    const jog=activeJogs.get(button.dataset.axis);
    if(jog?.button===button&&jog.key)endJog(jog);
  });
});
// A bubbling pointerup only stops the MAN contact that owns that pointer.
window.addEventListener("pointerup",endPointerJog);
window.addEventListener("pointercancel",endPointerJog);
window.addEventListener("blur", () => {endJog();window.PipNcTouch?.end();usbResetSlider?.cancel();});
document.addEventListener("visibilitychange", () => {
  if (document.hidden) { if (state?.can_control) stopAll('manual'); }
  else if(uiReloadRequired)maybeAutoReloadGui();
  else if(socket?.readyState===WebSocket.OPEN)stateDisplay.resume();
  syncDiagnosticView();
});
window.addEventListener("pagehide", () => {
  if (socket?.readyState === WebSocket.OPEN) { if (state?.can_control) stopAll('manual'); socket.close(); }
});
window.addEventListener("keydown", event => {
  if (event.key === "Escape") {
    event.preventDefault();stopAll();
    if(document.fullscreenElement)document.exitFullscreen().catch(()=>{});
  }
});
function heartbeatInterval(view) {
  const value=view?.controller?.heartbeat_ms;
  return view?.controller?.runtime==='esp32-p4'&&Number.isInteger(value)&&value>=50&&value<=200?value:200;
}
function freshnessWindow(view){
  if(view?.controller?.runtime!=='esp32-p4')return 1000;
  const value=view.controller.fresh_ms;
  return typeof value==='number'&&Number.isFinite(value)?Math.max(100,Math.min(250,value)):250;
}
let handledStateGapAt=0;
function closeStaleConnection(now,receiving=false){
  if(typeof uiReloadRequired!=='undefined'&&uiReloadRequired)return false;
  const age=now-lastStateAt,freshness=freshnessWindow(state);
  if(!lastStateAt||age<freshness||socket?.readyState!==WebSocket.OPEN)return false;
  if(state?.controller?.runtime!=='esp32-p4'){
    if(activeJogs.size)endJog();
    window.PipNcTouch?.end();
    renderStatus();controls();socket.close();return true;
  }
  if(handledStateGapAt!==lastStateAt){
    handledStateGapAt=lastStateAt;
    if(state?.can_control&&(activeJogs.size||state.jog_mask||window.PipNcTouch?.token()||state.touch?.active))stopAll('manual');
    else{
      clearJogs();
      window.PipNcTouch?.end(false);
    }
    stateDisplay.resume();
  }
  // Withdraw manual input at the freshness cutoff. Give TCP time to recover
  // without reconnecting or renewing any old contact during this gap.
  if(age>=1000&&!receiving)socket.close();
  return true;
}
let lastHeartbeatAt=performance.now();
setInterval(() => {
  if(uiReloadRequired)return;
  const now=performance.now();
  if(state?.controller?.runtime==='esp32-p4'&&closeStaleConnection(now))return;
  if (socket?.readyState === WebSocket.OPEN && !document.hidden) {
    if(now-lastHeartbeatAt<heartbeatInterval(state))return;
    const heartbeat={type:"heartbeat",controller_epoch:controllerEpoch};
    if(state?.controller?.runtime==='esp32-p4'){
      heartbeat.jog_tokens=['X','Y','Z'].map(axis=>activeJogs.get(axis)?.token??null);
      heartbeat.touch_tokens=window.PipNcTouch?.tokens?.()??[null,null];
    }else{
      heartbeat.jog_token=activeJogs.values().next().value?.token??null;
      heartbeat.touch_token=window.PipNcTouch?.token()??null;
    }
    socket.send(socket.hmi?PipNcHmi.encode(heartbeat):JSON.stringify(heartbeat));
  }
  lastHeartbeatAt=now;
}, 50);
setInterval(() => {
  const now=performance.now();
  closeStaleConnection(now);
  if(statusError?.expires<=now||motionNotice?.expires<=now){
    if(statusError?.expires<=now){statusError=null;renderDiagnostics();}
    if(motionNotice?.expires<=now)motionNotice=null;
    renderStatus();
  }
  for (const [id, sent] of pending) if (now - sent.at > 2000) {
    pending.delete(id);
    if(sent.touchToken){
      const touch=window.PipNcTouch;
      if((touch?.tokens?.()??[touch?.token()]).includes(sent.touchToken)&&!touch?.cancelToken?.(sent.touchToken))
        stopAll('manual');
      continue;
    }
    showError("Befehl nicht bestätigt. Bitte Verbindung prüfen.",'error',undefined,null,sent.page);
    if (socket?.readyState === WebSocket.OPEN) { command("stop",{scope:'manual'}); socket.close(); }
    break;
  }
}, 200);
function initializePages(){
  if(openPreferredInterface())return;
  window.PipNcTouch?.init({command,endJog,motionIntent,motionLimit:info=>recordMotionLimit(info,true),changed:()=>controls(),status:notice=>{touchStatus=notice;renderStatus();},error:showError,connectionFresh:isFresh,transportReady:()=>isFresh()&&socket.bufferedAmount===0});
  const interfaceLinks=all('a[data-interface-link]');
  const markInterface=()=>{
    for(const link of interfaceLinks){
      if(link.dataset.interfaceLink===currentInterface())link.setAttribute('aria-current','true');
      else link.removeAttribute('aria-current');
    }
  };
  markInterface();
  for(const link of interfaceLinks){
    if(observerOnly){
      const target=new URL(link.href);target.searchParams.set('observe','1');link.href=target.href;
    }
    link.addEventListener('click',event=>{
      const view=link.dataset.interfaceLink,current=currentInterface();
      const changesLayout=(view==='ipad')!==ipadInterface;
      if(changesLayout&&hasGuiDrafts()&&!window.confirm('Lokale Entwürfe können beim Wechsel der Oberfläche verloren gehen. Ansicht wechseln?')){
        event.preventDefault();return;
      }
      rememberAppearance(interfacePreference,view);
      if(changesLayout)return;
      event.preventDefault();
      if(view!==current){applyClassicTheme(view,true);history.replaceState(null,'',link.href);markInterface();}
    });
  }
  if(ipadInterface){
    $('ipad-color-preference').hidden=false;
    for(const button of all('[data-ipad-color]'))button.onclick=()=>{
      ipadColor=button.dataset.ipadColor;rememberAppearance(ipadColorPreference,ipadColor);applyIpadColor();
    };
  }
  window.PipNcMemory?.init({command,formatPosition:numberText});
  mountDiagnostics();window.PipNcEthercat?.mount();window.PipNcCore?.mount();
  window.PipNcSettings?.init({request,onGroupChange:group=>{
    history.replaceState(null,'','#'+(group==='appearance'?appearanceRoute:'settings'));
  }});
  window.PipNcMaintenance?.init({request,command,status:notice=>{if(notice?.text)showError(notice.text);}});
  window.PipNcPrograms?.init({request,onNavigate:setView,onStatus:updateProgramStatus});
  window.PipNcControlGate.mount({command,granted:()=>{statusError=null;renderStatus();},changed:()=>controls(),endManual:()=>{window.PipNcTouch?.end(false);endJog();}});
  window.PipNcTools?.init({request});
  window.PipNcProgramFiles?.init({request,getSource:()=>window.PipNcPrograms.source(),
    canLoad:()=>window.PipNcPrograms.canLoadFile(),
    canSave:()=>isFresh()&&!stateDisplay.syncing()&&!observerOnly&&
      (PipNcPermissions.native(state)?PipNcPermissions.allowed(state,'file_save'):state?.can_control===true),
    onLoad:file=>{window.PipNcPrograms.loadFile(file);setView('gcode');}});
  window.PipNcHelp?.init();
  setView(location.hash.slice(1)||$('panel').dataset.defaultView||'manual');connect();
}
if(document.readyState==='complete')initializePages();
else window.addEventListener('load',initializePages,{once:true});

function machinePlan(v,w,h) {
  const compact=w<350;
  const controls=v.decor.controls!==false;
  // Keep the metric projection and reserve space for the moving outlines.
  // The classic layout also fits the 64px keys around the bed.
  const headHalf=20,portalGap=32,portalHalf=11,bedPad=7,keyHalf=32,controlGap=16;
  const topPad=portalGap+portalHalf+bedPad,bottomPad=headHalf+bedPad+(controls?controlGap+2*keyHalf:24);
  const s=Math.min((w-(controls?(compact?84:250):112))/400,(h-topPad-bottomPad-16)/650);
  const tw=400*s,th=650*s,left=controls?(compact?(w-tw)/2:(w-tw-250)/2+100):(w-tw-38)/2;
  const cx=left+tw/2,up=(h-th-topPad-bottomPad)/2+topPad;
  const P=(x,y)=>[left+x*s,up+th-y*s];
  const tool=P(v.pos.X,v.pos.Y),zero=P(v.offset.X,v.offset.Y);
  const line=(a,b,color='var(--machine-detail,#36722b)',sw=1,extra='')=>`<line x1="${a[0]}" y1="${a[1]}" x2="${b[0]}" y2="${b[1]}" stroke="${color}" stroke-width="${sw}" ${extra}/>`;
  const plateTop=P(0,650)[1]-portalGap-portalHalf,plateBottom=P(0,0)[1]+headHalf;
  let out=`<title>Draufsicht: X nach rechts, Y nach hinten; Z separat rechts</title><rect x="${left-15}" y="${plateTop-bedPad}" width="${tw+30}" height="${plateBottom-plateTop+2*bedPad}" fill="${v.decor.surfaces?'var(--machine-bed,#071807)':'var(--bg)'}" stroke="var(--machine-outline,#428d32)" stroke-width="1.5"/>`;
  for(let x=25;x<400;x+=50) out+=line(P(x,0),P(x,650),'var(--machine-grid,#173a18)',2);
  out+=line([left,plateTop],[left,plateBottom],'var(--machine-rail,#2c6326)',3)+line([left+tw,plateTop],[left+tw,plateBottom],'var(--machine-rail,#2c6326)',3);
  const portalY=tool[1]-portalGap;
  if(v.knownXY){
    out+=`<rect x="${left-17}" y="${portalY-11}" width="${tw+34}" height="22" fill="${v.decor.surfaces?'var(--machine-gantry,#173916)':'var(--bg)'}" stroke="var(--machine-gantry-line,#6acc49)" stroke-width="1.5"/>`;
    out+=`<rect x="${tool[0]-15}" y="${tool[1]-20}" width="30" height="40" fill="var(--machine-tool-head,#10280e)" stroke="var(--green)" stroke-width="1.5"/><circle cx="${tool[0]}" cy="${tool[1]}" r="9" fill="var(--machine-tool-center,#244a1b)" stroke="var(--green)"/>`;
  }
  if(v.knownXY)out+=line([left,zero[1]],[left+tw,zero[1]],'var(--amber)',1,'stroke-opacity=".65"')+line([zero[0],plateTop],[zero[0],plateBottom],'var(--amber)',1,'stroke-opacity=".65"');
  if(v.knownXY)out+=`<circle cx="${tool[0]}" cy="${tool[1]}" r="4.5" fill="var(--amber)"/>`;
  if(v.knownXY&&v.decor.trail&&v.history.length) out+=`<polyline points="${v.history.concat([v.pos]).map(p=>P(p.X,p.Y).join(',')).join(' ')}" stroke="var(--amber)" fill="none" stroke-width="1" stroke-dasharray="3 5"/>`;
  const zx=left+tw+(compact?28:55),zMiddle=(P(0,650)[1]+P(0,0)[1])/2,zt=zMiddle-125*s/2,zb=zMiddle+125*s/2;
  out+=line([zx,zt],[zx,zb],'var(--machine-outline,#428d32)',1.5)+line([zx-7,zt],[zx+7,zt])+line([zx-7,zb],[zx+7,zb]);
  const zy=zb-v.pos.Z*s;
  if(v.knownZ)out+=`<rect x="${zx-13}" y="${zy-12}" width="26" height="24" fill="var(--machine-axis-bg,#193b12)" stroke="var(--green)"/><path d="M ${zx-5} ${zy+12} L ${zx} ${zy+25} L ${zx+5} ${zy+12}" fill="var(--amber)"/>`;
  const sensor=(x,y,label,active)=>{
    const known=active===true||active===false,role={'Ref X':'RefX','Ref Y':'RefY','Ref Z':'RefZ','Werkzeugtaster':'Taster'}[label];
    return `<circle cx="${x}" cy="${y}" r="4.5" fill="${active===true?'var(--amber)':'var(--bg)'}" stroke="${active===true?'var(--amber)':known?'var(--sensor-inactive,#766b26)':'var(--sensor-unknown,#394435)'}" stroke-width="1.5" ${known?'':'stroke-dasharray="2 2"'} data-input-function="${role}" role="img" aria-label="${label}: ${known?(active?'aktiv':'inaktiv'):'unbekannt'}"><title>${label}: ${known?(active?'aktiv':'inaktiv'):'unbekannt'}</title></circle>`;
  };
  const rx=[left+tw,portalY],ry=P(0,0);
  if(v.knownXY)out+=sensor(rx[0]+20,rx[1],'Ref X',v.inputs.refX);
  out+=sensor(ry[0]-18,ry[1],'Ref Y',v.inputs.refY);
  out+=sensor(zx,zt-15,'Ref Z',v.inputs.refZ)+sensor(zx,zb+16,'Werkzeugtaster',v.inputs.probe);
  if(!controls){
    out+=`<g class="ipad-table-axes" aria-hidden="true"><text x="${left-29}" y="${plateTop}">Y+</text><text x="${left+tw}" y="${plateBottom+25}">X+</text><text x="${zx+13}" y="${zMiddle+4}">Z</text></g>`;
    return out;
  }
  const xy=plateBottom+bedPad+controlGap+keyHalf,yx=left-65,zxControls=zx+55,topY=P(0,650)[1],bottomY=P(0,0)[1];
  const topZ=zt-keyHalf-8,bottomZ=zb+keyHalf+8;
  if(w>=350) {
    out+=line([left,xy],[left+tw,xy],'var(--machine-guide,#244c1e)',1,'stroke-dasharray="3 6"');
    out+=line([yx,topY],[yx,bottomY],'var(--machine-guide,#244c1e)',1,'stroke-dasharray="3 6"');
    out+=line([zxControls,topZ],[zxControls,bottomZ],'var(--machine-guide,#244c1e)',1,'stroke-dasharray="3 6"');
  }
  position(v,'X',-1,left,xy,180);position(v,'X',1,left+tw,xy,0);tag(v,'X',cx,xy);
  position(v,'Y',1,yx,topY,-90);position(v,'Y',-1,yx,bottomY,90);tag(v,'Y',yx,(topY+bottomY)/2);
  position(v,'Z',1,zxControls,topZ,-90);position(v,'Z',-1,zxControls,bottomZ,90);tag(v,'Z',zxControls,zMiddle);
  return out;
}

function position(v,axis,sign,x,y,angle=0) {
  const b=v.app.querySelector(`.pip-dir[data-axis="${axis}"][data-sign="${sign}"]`);
  if(b){b.style.left=`${x}px`;b.style.top=`${y}px`;b.style.setProperty('--turn',`${angle}deg`);b.style.setProperty('--counter',`${-angle}deg`);}
}
function tag(v,axis,x,y){const el=v.app.querySelector(`[data-axis-tag="${axis}"]`);if(el){el.style.left=`${x}px`;el.style.top=`${y}px`;}}
