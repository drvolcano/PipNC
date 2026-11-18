"use strict";
window.PipNcHelp=(()=>{
  const topics=[
    ["Bewegungen",[
      ['G0','Eilgang','Gerade zur Zielposition ohne programmierten Vorschub.','G0 X10 Y20 Z5'],
      ['G1','Gerade mit Vorschub','F muss vor der ersten Vorschubfahrt gesetzt sein.','G1 X10 Y20 F300'],
      ['G2 / G3','Kreis im / gegen Uhrzeigersinn','Kreise in G17, G18 oder G19 mit relativen I/J/K. Die dritte Achse darf sich für eine Schraubenlinie mitbewegen.','G3 X0 Y10 I-10 J0'],
      ['G17','Kreisebene X/Y','XY mit I/J; beim Programmstart bereits gewählt.','G17'],
      ['G18 / G19','Kreisebene ZX / YZ','G18 verwendet K/I und lineares Y; G19 verwendet J/K und lineares X. Richtung nach der gewählten orientierten Ebene.','G18'],
      ['G61 / G64 P','Exakter Halt / begrenzter Übergang','Jeweils eigene Zeile. G61 ist Standard; G64 verlangt eine positive P-Konturtoleranz in der aktiven Einheit. Native Übergänge bleiben innerhalb dieser Toleranz.','G64 P0.002'],
      ['I J K','Kreismittelpunkt','Relative X-/Y-/Z-Abstände; nur die zwei Wörter der gewählten Kreisebene sind zulässig.','I-10 J0']
    ]],
    ["Koordinaten & Vorschub",[
      ['G20 / G21','Zoll / Millimeter','Gilt für Koordinaten, Kreismittelpunkte und Vorschub.','G21'],
      ['G52','Lokaler XYZ-Versatz','Eigene Zeile mit X, Y und/oder Z. Bleibt bis zur Änderung gesetzt.','G52 X30 Y0'],
      ['G90 / G91','Absolute / relative Koordinaten','G90: Ziel im Werkstücksystem. G91: Weg ab der aktuellen Programmposition.','G91 G1 X5 F100'],
      ['G91.1','Relative Kreismittelpunkte','I/J/K sind Abstände vom Anfangspunkt des Kreises in der gewählten Ebene.','G91.1'],
      ['X Y Z','Zielkoordinaten','Fehlende Achsen bleiben unverändert. Bedeutung nach G90/G91.','X10 Y20 Z-1'],
      ['F','Vorschub','Positive Zahl pro Minute; bleibt für folgende Vorschubfahrten gesetzt.','F300'],
      ['G94','Vorschub pro Minute','F ist mm/min oder bei G20 Zoll/min.','G94 F300'],
    ]],
    ["Werkzeuge & Korrektur",[
      ['T','Werkzeug vorwählen','Ganze Werkzeugnummer1…9999. T allein bewegt oder wechselt nichts.','T3'],
      ['M6','Werkzeugwechsel vormerken','Eigene Zeile, optional mit T. Benötigt eine Werkzeugwahl. Bis zur Einrichtung des Messtasters zurückgestellt.','T3 M6'],
      ['D','Register der Radiuskorrektur','Bei G41/G42: Werkzeugnummer1…9999 aus TOOL, kein Durchmesserwert. Verwendet den gespeicherten wirksamen Ø in mm. Ohne D gilt das mit T/M6 geladene oder ausdrücklich gebundene Planungswerkzeug; unbekannter Ø ist ein Fehler. D allein wechselt kein Werkzeug.','G42 D3'],
      ['G40','Radiuskorrektur aus','Nach aktiver Korrektur eine ebene X/Y-Gerade länger als der Fräserdurchmesser abfahren; vorher ist ein separater Z-Rückzug möglich. Bereits ausgeschaltet ist G40 ohne Wirkung.','G40 G0 X30 Y0'],
      ['G41 / G42','Radiuskorrektur links / rechts','Links bzw. rechts relativ zur Fahrtrichtung, für ebene X/Y-Geraden und Kreise. Lineare Anfahrt länger als der Fräserradius und danach eine Konturbewegung erforderlich. Separate Z-Fahrten sind möglich; aktive Helices und schräge XYZ-Bahnen werden abgewiesen.','G41 D1'],
    ]],
    ["Spindel & Kühlung",[
      ['M3 / M5','Spindel ein / aus','Als Schaltvorgang im Programm erfasst; Vorschau schaltet keine reale Spindel.','M3'],
      ['M8 / M9','Kühlung ein / aus','Als Schaltvorgang im Programm erfasst; Vorschau schaltet keine reale Kühlung.','M8'],
      ['S','Drehzahlwert','Wird als Programmdatum gelesen. Die Relaisanbindung regelt keine Drehzahl; S beim Spindeleinschalten wird abgewiesen. Drehzahl am Gerät einstellen.','S12000']
    ]],
    ["Programmablauf",[
      ['G4','Verweilen','P gibt die Wartezeit in Sekunden an.','G4 P0.5'],
      ['M0','Programmhalt','Eigene Zeile. Hält bis zur ausdrücklichen Bestätigung mit Weiter; die bestätigten Programmausgänge bleiben erhalten. STOP schaltet sie aus.','M0'],
      ['M2 / M30','Programmende','Beendet das Hauptprogramm und erfasst Spindel/Kühlung aus.','M2'],
      ['O','Unterprogrammnummer','Ganze Nummer1…9999; allein in einer Zeile. Definition nach dem Hauptprogramm.','O100'],
      ['M98','Unterprogramm aufrufen','P ist die O-Nummer, L die Wiederholungszahl; ohne L einmal, L0 überspringt.','M98 P100 L4'],
      ['M99','Aus Unterprogramm zurück','Eigene Zeile am Ende eines O-Unterprogramms derselben Datei.','M99'],
      ['P','Aufrufziel, Wartezeit oder Konturtoleranz','Bei M98: O-Nummer1…9999. Bei G4: Sekunden ab0. Bei G64: positive Toleranz in der aktiven Einheit.','M98 P100'],
      ['L','Wiederholungen','Nur bei M98: ganze Zahl0…1000; Vorgabe1.','M98 P100 L3'],
      ['O… M99','Unterprogramme','In derselben Datei nach M2/M30 definieren. Aufrufe dürfen bis zu10 Ebenen verschachtelt sein.','M98 P100'],
    ]],
    ["Syntax",[
      ['N','Zeilennummer','Optionale nicht negative ganze Zahl am Anfang einer Zeile.','N10 G1 X5 F100'],
      ['( … ) / ;','Kommentare','Klammerkommentar oder Kommentar ab Semikolon bis zum Zeilenende. Keine verschachtelten Klammern.','G1 X10 F300 ; Gerade'],
    ]]
  ];
  return {init(){
    const root=document.getElementById('help-view');if(!root||root.dataset.ready)return;root.dataset.ready='true';
    const layout=document.createElement('div');layout.className='page-master-detail help-layout';layout.dataset.detailOpen='false';
    const navigation=document.createElement('nav');navigation.className='page-master page-navigation';
    navigation.setAttribute('aria-label','Hilfe nach Themen');navigation.setAttribute('role','tablist');navigation.setAttribute('aria-orientation','vertical');
    const detail=document.createElement('section');detail.className='page-detail';detail.id='help-detail';detail.setAttribute('role','tabpanel');
    const backRow=document.createElement('div');backRow.className='help-back-row';
    const back=document.createElement('button');back.type='button';back.className='page-back';back.textContent='‹ Inhaltsverzeichnis';backRow.append(back);
    const head=document.createElement('div');head.className='card-head help-topic-head';
    const title=document.createElement('h2');title.id='help-detail-title';head.append(title);
    const body=document.createElement('div');body.className='help-article';
    detail.append(backRow,head,body);let active=null;const buttons=[];
    function select(button,topic,open){
      active=button;
      for(const node of buttons){
        const selected=node===button;node.classList.toggle('selected',selected);node.tabIndex=selected?0:-1;
        node.setAttribute('aria-selected',String(selected));
        if(selected)node.setAttribute('aria-current','true');else node.removeAttribute('aria-current');
      }
      title.textContent=topic[0];detail.setAttribute('aria-labelledby',button.id);body.replaceChildren();
      for(const [command,name,description,example] of topic[1]){
        const entry=document.createElement('article');entry.className='help-entry';
        const heading=document.createElement('h3');heading.className='help-entry-head';
        const token=document.createElement('code');token.className='help-command';token.textContent=command;
        const label=document.createElement('span');label.textContent=name;heading.append(token,label);
        const text=document.createElement('p');text.textContent=description;entry.append(heading,text);
        if(example){const sample=document.createElement('pre');sample.className='help-example';const code=document.createElement('code');code.textContent=example;sample.append(code);entry.append(sample);}
        body.append(entry);
      }
      if(open)layout.dataset.detailOpen='true';
    }
    back.onclick=()=>{layout.dataset.detailOpen='false';active?.focus();};
    topics.forEach((topic,index)=>{
      const button=document.createElement('button');button.type='button';button.className='page-nav-row';button.id='help-topic-'+index;
      button.setAttribute('role','tab');button.setAttribute('aria-controls',detail.id);button.textContent=topic[0];buttons.push(button);
      button.onclick=()=>select(button,topic,true);
      button.onkeydown=event=>{
        const next=event.key==='ArrowDown'?(index+1)%topics.length:event.key==='ArrowUp'?(index+topics.length-1)%topics.length:event.key==='Home'?0:event.key==='End'?topics.length-1:null;
        if(next===null)return;event.preventDefault();select(buttons[next],topics[next],true);buttons[next].focus();
      };
      navigation.append(button);
    });
    select(buttons[0],topics[0],false);layout.append(navigation,detail);root.append(layout);
  }};
})();
