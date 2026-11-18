"use strict";

// Pure source editing, deliberately separate from interpreting/executing G-code.
window.PipNcLineEditorModel = (() => {
  const number=/^[+-]?(?:\d+(?:\.\d*)?|\.\d+)$/;
  const supportedG=new Set([0,1,2,3,4,17,18,19,20,21,40,41,42,52,61,64,90,91,91.1,94]);
  const supportedM=new Set([0,2,3,5,6,8,9,30,98,99]);
  const labels={X:'X · Koordinate',Y:'Y · Koordinate',Z:'Z · Koordinate',I:'I · Kreismitte X',J:'J · Kreismitte Y',K:'K · Kreismitte Z',F:'F · Vorschub',P:'P · Wert',L:'L · Wiederholungen',S:'S · Drehzahl',N:'N · Satznummer',O:'O · Programmnummer',T:'T · Werkzeugnummer',D:'D · Korrekturregister'};
  function problem(message,field){const error=new Error(message);error.field=field;return error;}
  function scan(raw,kind) {
    if(typeof raw!=='string'||raw.length>4096)throw problem('Diese Zeile bitte direkt im Code bearbeiten.');
    if(/[\n\r\v\f\x1c-\x1e\x85\u2028\u2029]/.test(raw))throw problem('Bitte genau eine Codezeile auswählen.');
    let clean='',depth=0;const positions=[];
    for(let i=0;i<raw.length;i++){
      const char=raw[i];
      if(char==='('){if(depth)throw problem('Verschachtelten Kommentar bitte im Code bearbeiten.');depth=1;continue;}
      if(char===')'){if(!depth)throw problem('Kommentarende ohne Anfang.');depth=0;continue;}
      if(!depth&&char===';')break;
      if(!depth){clean+=char;positions.push(i);}
    }
    if(depth)throw problem('Kommentar zuerst im Code schließen.');
    const word=/([A-Za-z])(\s*)([+-]?(?:\d+(?:\.\d*)?|\.\d+))/y;
    const tokens=[],byLetter=new Map(),codes=new Set();let pos=0;
    while(pos<clean.length){
      if(/\s/.test(clean[pos])){pos++;continue;}
      word.lastIndex=pos;const match=word.exec(clean);
      if(!match)throw problem('Diese Syntax bitte direkt im Code bearbeiten.');
      const letter=match[1].toUpperCase(),value=match[3],numeric=Number(value);
      if(!'NOGMXYZIJKFPLSTD'.includes(letter)||!Number.isFinite(numeric))throw problem('Nicht unterstütztes Wort bitte im Code bearbeiten.');
      if(letter==='G'&&!supportedG.has(numeric)||letter==='M'&&!supportedM.has(numeric))throw problem(`${letter}${value} bitte im Code bearbeiten.`);
      const numberAt=pos+1+match[2].length,numberPositions=positions.slice(numberAt,word.lastIndex);
      if(numberPositions.some((p,i)=>i&&p!==numberPositions[i-1]+1))throw problem('Durch Kommentare geteilte Zahl bitte im Code bearbeiten.');
      const ranges=[];
      for(const p of positions.slice(pos,word.lastIndex)){
        const last=ranges[ranges.length-1];if(last&&last[1]===p)last[1]=p+1;else ranges.push([p,p+1]);
      }
      const token={letter,value,numberStart:numberPositions[0],numberEnd:numberPositions[numberPositions.length-1]+1,ranges,end:positions[word.lastIndex-1]+1};
      tokens.push(token);
      if(letter==='G'||letter==='M')codes.add(letter+numeric);
      else {if(byLetter.has(letter))throw problem(`${letter} ist doppelt angegeben; bitte im Code auflösen.`);byLetter.set(letter,token);}
      pos=word.lastIndex;
    }
    if(!tokens.length)throw problem('Diese Zeile enthält keine bearbeitbaren Werte.');
    const letters=new Set(byLetter.keys());
    if(codes.has('M98')){letters.add('P');letters.add('L');}
    else if(codes.has('G52')){letters.add('X');letters.add('Y');letters.add('Z');}
    else if(codes.has('G4')||codes.has('G64'))letters.add('P');
    else if(['rapid','line','cw','ccw'].includes(kind)||[0,1,2,3].some(n=>codes.has('G'+n))||[...letters].some(l=>'XYZIJK'.includes(l))){
      for(const l of 'XYZF')letters.add(l);
      if(['cw','ccw'].includes(kind)||codes.has('G2')||codes.has('G3')||letters.has('I')||letters.has('J')||letters.has('K')){for(const l of 'IJK')letters.add(l);}
    }
    if(codes.has('M3')||codes.has('M5'))letters.add('S');
    if(codes.has('G41')||codes.has('G42'))letters.add('D');
    if(codes.has('M6'))letters.add('T');
    const fields=[...'XYZIJKFPLSTDNO'].filter(letter=>letters.has(letter)).map(letter=>({
      letter,value:byLetter.get(letter)?.value??'',present:byLetter.has(letter),
      label:letter==='P'&&codes.has('M98')?'P · Unterprogramm':letter==='P'&&codes.has('G4')?'P · Dauer (s)':letter==='P'&&codes.has('G64')?'P · Konturtoleranz':labels[letter]
    }));
    return {raw,kind,tokens,fields,byLetter,appendAt:tokens[tokens.length-1].end,editable:fields.length>0,error:fields.length?'':'Diese Zeile hat keine numerischen Parameter.'};
  }
  function inspect(raw,kind) {
    try{return scan(raw,kind);}catch(error){return {raw,kind,editable:false,fields:[],error:error.message};}
  }
  function patch(raw,values,kind) {
    const model=scan(raw,kind),allowed=new Set(model.fields.map(field=>field.letter)),ops=[],added=[];
    for(const [letter,input] of Object.entries(values)){
      if(!allowed.has(letter))throw problem(`Parameter ${letter} ist hier nicht bearbeitbar.`,letter);
      if(typeof input!=='string')throw problem(`${letter}: Zahl erforderlich.`,letter);
      const value=input.trim().replace(',','.'),token=model.byLetter.get(letter);
      if(value&&( !number.test(value)||!Number.isFinite(Number(value))))throw problem(`${letter}: Bitte eine endliche Dezimalzahl eingeben.`,letter);
      if(token&&value===token.value||!token&&!value)continue;
      if(!value){for(const [start,end] of token.ranges)ops.push({start,end,text:''});}
      else if(token)ops.push({start:token.numberStart,end:token.numberEnd,text:value});
      else added.push(letter+value);
    }
    if(added.length)ops.push({start:model.appendAt,end:model.appendAt,text:' '+added.join(' ')});
    let result=raw;
    for(const op of ops.sort((a,b)=>b.start-a.start||b.end-a.end))result=result.slice(0,op.start)+op.text+result.slice(op.end);
    return result;
  }
  return {inspect,patch};
})();

// Flat-end cutter footprint in X/Y, assuming the declared work surface Z0.
// This is geometry only; it never changes the source or compensates the path.
window.PipNcPreviewFootprint = {prepare:(...args)=>window.PipNcPreviewProjection.footprint(...args)};

// Presentation only: unknown time is never turned into a zero-duration move.
window.PipNcRuntime = (() => {
  const valid=value=>typeof value==='number'&&Number.isFinite(value)&&value>=0;
  function format(seconds) {
    if(!valid(seconds))return 'offen';
    if(seconds>0&&seconds<1)return '< 1 s';
    const rounded=Math.round(seconds),hours=Math.floor(rounded/3600),minutes=Math.floor(rounded%3600/60),rest=rounded%60;
    if(hours)return `${hours} h ${String(minutes).padStart(2,'0')} min`;
    return minutes?`${minutes} min ${String(rest).padStart(2,'0')} s`:`${rest} s`;
  }
  function describe(estimate) {
    if(!estimate||typeof estimate!=='object')return {
      label:'Fahrzeit',value:'nicht verfügbar',breakdown:[],notes:['Bahn mit aktuellem Server neu prüfen.'],tooltip:'',incomplete:true
    };
    const unknown=Number.isInteger(estimate.unknown_motion_count)&&estimate.unknown_motion_count>0;
    const complete=valid(estimate.total_seconds)&&!unknown;
    const known=valid(estimate.known_seconds)?estimate.known_seconds:null;
    const breakdown=[];
    for(const [field,label] of [['feed_seconds','Vorschub'],['rapid_seconds','Eilgang'],['dwell_seconds','Verweilen']]){
      if(valid(estimate[field])&&estimate[field]>0)breakdown.push(`${label} ${format(estimate[field])}`);
    }
    const notes=[];
    if(!complete)notes.push(estimate.rapid_seconds===null?'Eilgangzeit offen':'Fahrzeit teilweise offen');
    const changes=estimate.manual_tool_changes;
    if(Number.isInteger(changes)&&changes>0)notes.push(`+ ${changes} Werkzeugwechsel · Dauer offen`);
    const stops=estimate.manual_stops;
    if(Number.isInteger(stops)&&stops>0)notes.push(`+ ${stops} Programmhalt${stops===1?'':'e'} · Dauer offen`);
    if(estimate.feed_limited_count>0)notes.push('Vorschub durch Maschinenlimit begrenzt');
    const assumptions='Ohne Rampen und Bedienpausen';
    const tooltip=[assumptions,...(Array.isArray(estimate.note_codes)?estimate.note_codes.map(note=>window.PipNcStatusText?.message(note)).filter(Boolean):Array.isArray(estimate.notes)?estimate.notes.filter(n=>typeof n==='string'):[])].join('\n');
    return {
      label:complete?'Fahrzeit ca.':'Teilzeit ca.',
      value:complete?format(estimate.total_seconds):known>0?format(known):'offen',
      breakdown,notes,assumptions,tooltip,incomplete:!complete
    };
  }
  return {format,describe};
})();

// Pure UI math and capability gates for the selected controller's program.
window.PipNcProgramModel = (() => {
  const active = status=>['running','pausing','paused','waiting_tool'].includes(status);
  const sameSource=(left,right)=>typeof left==='string'&&typeof right==='string'&&left.replace(/^\uFEFF+/,'')===right.replace(/^\uFEFF+/,'');
  function override(value,minimum=1,maximum=10000) {
    const text=String(value).trim();
    const number=text===''?NaN:Number(text.replace(',','.'));
    if(!Number.isFinite(number)||number<minimum||number>maximum)throw new Error(`Programmtempo: ${minimum} bis ${maximum} % wählen.`);
    return number;
  }
  function lower(indices,value) {
    let low=0,high=indices.length;
    while(low<high){const middle=(low+high)>>1;if(indices[middle]<value)low=middle+1;else high=middle;}
    return low;
  }
  function ranges(indices,state) {
    if(state.status==='completed')return {start:indices.length,end:indices.length,partial:0,whole:0};
    const index=state.instruction_index;
    if(!Number.isInteger(index)||index<1)return {start:0,end:0,partial:0,whole:0};
    const start=lower(indices,index),end=lower(indices,index+1);
    const fraction=Number.isFinite(state.motion_fraction)?Math.max(0,Math.min(1,state.motion_fraction)):0;
    const amount=(end-start)*fraction,whole=Math.min(end-start,Math.floor(amount));
    return {start,end,whole,partial:whole===end-start?0:amount-whole};
  }
  const contiguous=paths=>paths.map((path,i)=>i?path.slice(path.indexOf('L')):path).join('');
  function matches(preview,state) {
    return Boolean(preview?.document_key&&preview.document_key===state?.document_key&&state?.run_id);
  }
  const states={idle:'Bereit',running:'Läuft',pausing:'Wird pausiert',paused:'Pausiert',waiting_tool:'Werkzeugwechsel',completed:'Fertig',aborted:'Abgebrochen',error:'Fehler'};
  function permissions({online,supported,canStart,canControl,canPause=true,canResume=true,limitsReady=true,readOnly,switching,pending,page,status,prepared,matches,editing,manualBusy}) {
    const available=Boolean(online&&supported&&!readOnly&&!switching&&!pending);
    const resume=['paused','waiting_tool'].includes(status),running=active(status);
    return {available,start:Boolean(available&&limitsReady&&page==='gcode'&&!editing&&!manualBusy&&(running?resume&&canResume&&canControl&&matches:canStart&&prepared)),pause:Boolean(available&&canControl&&canPause&&status==='running'),resume};
  }
  return {active,override,ranges,matches,sameSource,contiguous,permissions,status:state=>states[state]??'Nicht verfügbar'};
})();

// Geometry stays independent of controller-specific execution. Program requests use the selected controller.
window.PipNcPrograms = (() => {
  // BEGIN GENERATED LUPUS DEMO
  const DEMO_SOURCE="(LUPUS DEMO - gefuellte Konturen aus Lupus REV3.dxf)\n(Nur Vorschau - keine freigegebenen Fraesparameter)\n(80 x 80 mm mittig - Werkzeug D1 - Raster 0.6 mm)\n(Eine Lage Z-0.2 - Freistellen Z2 zwischen allen Bahnen)\n(Augen ausgespart - kleine Spitzen bleiben Restmaterial)\n(Keine Spindel- oder Kuehlungseinschaltung)\nG21 G90 G17 G94\nG0 Z2\n(Logohaelfte 1)\nG0 X-8.7915 Y-38.5000\nG1 Z-0.2 F60\nG1 X-8.7054 Y-38.5000 F180\nG0 Z2\nG0 X-8.7854 Y-37.9000\nG1 Z-0.2 F60\nG1 X-9.3915 Y-37.9000 F180\nG0 Z2\nG0 X-9.9915 Y-37.3000\nG1 Z-0.2 F60\nG1 X-8.8654 Y-37.3000 F180\nG0 Z2\nG0 X-8.9454 Y-36.7000\nG1 Z-0.2 F60\nG1 X-10.5915 Y-36.7000 F180\nG0 Z2\nG0 X-11.1915 Y-36.1000\nG1 Z-0.2 F60\nG1 X-9.0254 Y-36.1000 F180\nG0 Z2\nG0 X-9.1054 Y-35.5000\nG1 Z-0.2 F60\nG1 X-11.7915 Y-35.5000 F180\nG0 Z2\nG0 X-12.3915 Y-34.9000\nG1 Z-0.2 F60\nG1 X-9.1854 Y-34.9000 F180\nG0 Z2\nG0 X-9.2654 Y-34.3000\nG1 Z-0.2 F60\nG1 X-12.9915 Y-34.3000 F180\nG0 Z2\nG0 X-13.5915 Y-33.7000\nG1 Z-0.2 F60\nG1 X-9.3454 Y-33.7000 F180\nG0 Z2\nG0 X-9.4254 Y-33.1000\nG1 Z-0.2 F60\nG1 X-14.1915 Y-33.1000 F180\nG0 Z2\nG0 X-14.4946 Y-32.5000\nG1 Z-0.2 F60\nG1 X-9.5054 Y-32.5000 F180\nG0 Z2\nG0 X-9.5854 Y-31.9000\nG1 Z-0.2 F60\nG1 X-14.5746 Y-31.9000 F180\nG0 Z2\nG0 X-14.6546 Y-31.3000\nG1 Z-0.2 F60\nG1 X-9.6654 Y-31.3000 F180\nG0 Z2\nG0 X-9.7454 Y-30.7000\nG1 Z-0.2 F60\nG1 X-14.7346 Y-30.7000 F180\nG0 Z2\nG0 X-14.8146 Y-30.1000\nG1 Z-0.2 F60\nG1 X-9.8254 Y-30.1000 F180\nG0 Z2\nG0 X-9.3650 Y-29.5000\nG1 Z-0.2 F60\nG1 X-14.8946 Y-29.5000 F180\nG0 Z2\nG0 X-14.9746 Y-28.9000\nG1 Z-0.2 F60\nG1 X-3.9854 Y-28.9000 F180\nG0 Z2\nG0 X-4.0654 Y-28.3000\nG1 Z-0.2 F60\nG1 X-15.0546 Y-28.3000 F180\nG0 Z2\nG0 X-15.1346 Y-27.7000\nG1 Z-0.2 F60\nG1 X-4.1454 Y-27.7000 F180\nG0 Z2\nG0 X-4.2254 Y-27.1000\nG1 Z-0.2 F60\nG1 X-15.2146 Y-27.1000 F180\nG0 Z2\nG0 X-15.2946 Y-26.5000\nG1 Z-0.2 F60\nG1 X-4.3054 Y-26.5000 F180\nG0 Z2\nG0 X-4.3854 Y-25.9000\nG1 Z-0.2 F60\nG1 X-15.3746 Y-25.9000 F180\nG0 Z2\nG0 X-15.4546 Y-25.3000\nG1 Z-0.2 F60\nG1 X-4.4654 Y-25.3000 F180\nG0 Z2\nG0 X-4.5454 Y-24.7000\nG1 Z-0.2 F60\nG1 X-15.5346 Y-24.7000 F180\nG0 Z2\nG0 X-15.6146 Y-24.1000\nG1 Z-0.2 F60\nG1 X-4.6254 Y-24.1000 F180\nG0 Z2\nG0 X-4.7054 Y-23.5000\nG1 Z-0.2 F60\nG1 X-15.6946 Y-23.5000 F180\nG0 Z2\nG0 X-15.7746 Y-22.9000\nG1 Z-0.2 F60\nG1 X-4.7854 Y-22.9000 F180\nG0 Z2\nG0 X-4.8654 Y-22.3000\nG1 Z-0.2 F60\nG1 X-15.8546 Y-22.3000 F180\nG0 Z2\nG0 X-15.9346 Y-21.7000\nG1 Z-0.2 F60\nG1 X-4.9454 Y-21.7000 F180\nG0 Z2\nG0 X-5.0254 Y-21.1000\nG1 Z-0.2 F60\nG1 X-16.0146 Y-21.1000 F180\nG0 Z2\nG0 X-16.0946 Y-20.5000\nG1 Z-0.2 F60\nG1 X-5.1054 Y-20.5000 F180\nG0 Z2\nG0 X-5.1854 Y-19.9000\nG1 Z-0.2 F60\nG1 X-16.1746 Y-19.9000 F180\nG0 Z2\nG0 X-16.2546 Y-19.3000\nG1 Z-0.2 F60\nG1 X-5.2654 Y-19.3000 F180\nG0 Z2\nG0 X-5.3454 Y-18.7000\nG1 Z-0.2 F60\nG1 X-16.3346 Y-18.7000 F180\nG0 Z2\nG0 X-19.4085 Y-18.7000\nG1 Z-0.2 F60\nG1 X-20.5915 Y-18.7000 F180\nG0 Z2\nG0 X-21.1915 Y-18.1000\nG1 Z-0.2 F60\nG1 X-18.8085 Y-18.1000 F180\nG0 Z2\nG0 X-16.4146 Y-18.1000\nG1 Z-0.2 F60\nG1 X-5.4254 Y-18.1000 F180\nG0 Z2\nG0 X-5.5054 Y-17.5000\nG1 Z-0.2 F60\nG1 X-16.4946 Y-17.5000 F180\nG0 Z2\nG0 X-18.2085 Y-17.5000\nG1 Z-0.2 F60\nG1 X-21.7915 Y-17.5000 F180\nG0 Z2\nG0 X-22.3915 Y-16.9000\nG1 Z-0.2 F60\nG1 X-17.6085 Y-16.9000 F180\nG0 Z2\nG0 X-16.5837 Y-16.9000\nG1 Z-0.2 F60\nG1 X-5.5854 Y-16.9000 F180\nG0 Z2\nG0 X-5.6654 Y-16.3000\nG1 Z-0.2 F60\nG1 X-22.9915 Y-16.3000 F180\nG0 Z2\nG0 X-23.5915 Y-15.7000\nG1 Z-0.2 F60\nG1 X-5.7454 Y-15.7000 F180\nG0 Z2\nG0 X-5.8254 Y-15.1000\nG1 Z-0.2 F60\nG1 X-24.1915 Y-15.1000 F180\nG0 Z2\nG0 X-24.7915 Y-14.5000\nG1 Z-0.2 F60\nG1 X-5.9054 Y-14.5000 F180\nG0 Z2\nG0 X-5.9854 Y-13.9000\nG1 Z-0.2 F60\nG1 X-25.3915 Y-13.9000 F180\nG0 Z2\nG0 X-25.9915 Y-13.3000\nG1 Z-0.2 F60\nG1 X-6.0654 Y-13.3000 F180\nG0 Z2\nG0 X-6.1454 Y-12.7000\nG1 Z-0.2 F60\nG1 X-26.5915 Y-12.7000 F180\nG0 Z2\nG0 X-27.1915 Y-12.1000\nG1 Z-0.2 F60\nG1 X-6.2254 Y-12.1000 F180\nG0 Z2\nG0 X-6.3054 Y-11.5000\nG1 Z-0.2 F60\nG1 X-27.7915 Y-11.5000 F180\nG0 Z2\nG0 X-28.3915 Y-10.9000\nG1 Z-0.2 F60\nG1 X-6.3854 Y-10.9000 F180\nG0 Z2\nG0 X-6.4654 Y-10.3000\nG1 Z-0.2 F60\nG1 X-28.9915 Y-10.3000 F180\nG0 Z2\nG0 X-29.5915 Y-9.7000\nG1 Z-0.2 F60\nG1 X-6.5454 Y-9.7000 F180\nG0 Z2\nG0 X-6.6254 Y-9.1000\nG1 Z-0.2 F60\nG1 X-30.1915 Y-9.1000 F180\nG0 Z2\nG0 X-30.7915 Y-8.5000\nG1 Z-0.2 F60\nG1 X-8.0657 Y-8.5000 F180\nG0 Z2\nG0 X-10.4657 Y-7.9000\nG1 Z-0.2 F60\nG1 X-31.3915 Y-7.9000 F180\nG0 Z2\nG0 X-31.9915 Y-7.3000\nG1 Z-0.2 F60\nG1 X-12.8657 Y-7.3000 F180\nG0 Z2\nG0 X-15.2657 Y-6.7000\nG1 Z-0.2 F60\nG1 X-32.5915 Y-6.7000 F180\nG0 Z2\nG0 X-33.1915 Y-6.1000\nG1 Z-0.2 F60\nG1 X-17.6657 Y-6.1000 F180\nG0 Z2\nG0 X-19.0971 Y-5.5000\nG1 Z-0.2 F60\nG1 X-33.7915 Y-5.5000 F180\nG0 Z2\nG0 X-34.3915 Y-4.9000\nG1 Z-0.2 F60\nG1 X-19.1854 Y-4.9000 F180\nG0 Z2\nG0 X-19.2654 Y-4.3000\nG1 Z-0.2 F60\nG1 X-34.9915 Y-4.3000 F180\nG0 Z2\nG0 X-35.5915 Y-3.7000\nG1 Z-0.2 F60\nG1 X-19.3454 Y-3.7000 F180\nG0 Z2\nG0 X-19.4254 Y-3.1000\nG1 Z-0.2 F60\nG1 X-36.1915 Y-3.1000 F180\nG0 Z2\nG0 X-36.7915 Y-2.5000\nG1 Z-0.2 F60\nG1 X-19.5054 Y-2.5000 F180\nG0 Z2\nG0 X-19.5854 Y-1.9000\nG1 Z-0.2 F60\nG1 X-37.3915 Y-1.9000 F180\nG0 Z2\nG0 X-37.9915 Y-1.3000\nG1 Z-0.2 F60\nG1 X-19.6654 Y-1.3000 F180\nG0 Z2\nG0 X-7.9915 Y-1.3000\nG1 Z-0.2 F60\nG1 X-7.6654 Y-1.3000 F180\nG0 Z2\nG0 X-7.7454 Y-0.7000\nG1 Z-0.2 F60\nG1 X-8.5915 Y-0.7000 F180\nG0 Z2\nG0 X-19.7454 Y-0.7000\nG1 Z-0.2 F60\nG1 X-38.5915 Y-0.7000 F180\nG0 Z2\nG0 X-39.1915 Y-0.1000\nG1 Z-0.2 F60\nG1 X-19.8254 Y-0.1000 F180\nG0 Z2\nG0 X-9.1915 Y-0.1000\nG1 Z-0.2 F60\nG1 X-7.8254 Y-0.1000 F180\nG0 Z2\nG0 X-7.9054 Y0.5000\nG1 Z-0.2 F60\nG1 X-9.7915 Y0.5000 F180\nG0 Z2\nG0 X-19.9054 Y0.5000\nG1 Z-0.2 F60\nG1 X-39.1899 Y0.5000 F180\nG0 Z2\nG0 X-38.8899 Y1.1000\nG1 Z-0.2 F60\nG1 X-19.9854 Y1.1000 F180\nG0 Z2\nG0 X-10.3915 Y1.1000\nG1 Z-0.2 F60\nG1 X-7.9854 Y1.1000 F180\nG0 Z2\nG0 X-8.0654 Y1.7000\nG1 Z-0.2 F60\nG1 X-10.9915 Y1.7000 F180\nG0 Z2\nG0 X-20.0654 Y1.7000\nG1 Z-0.2 F60\nG1 X-38.5899 Y1.7000 F180\nG0 Z2\nG0 X-38.2899 Y2.3000\nG1 Z-0.2 F60\nG1 X-20.1454 Y2.3000 F180\nG0 Z2\nG0 X-11.5915 Y2.3000\nG1 Z-0.2 F60\nG1 X-8.1454 Y2.3000 F180\nG0 Z2\nG0 X-8.2254 Y2.9000\nG1 Z-0.2 F60\nG1 X-12.1915 Y2.9000 F180\nG0 Z2\nG0 X-20.2254 Y2.9000\nG1 Z-0.2 F60\nG1 X-37.9899 Y2.9000 F180\nG0 Z2\nG0 X-37.6899 Y3.5000\nG1 Z-0.2 F60\nG1 X-20.3054 Y3.5000 F180\nG0 Z2\nG0 X-12.7915 Y3.5000\nG1 Z-0.2 F60\nG1 X-8.3054 Y3.5000 F180\nG0 Z2\nG0 X-8.3854 Y4.1000\nG1 Z-0.2 F60\nG1 X-13.3915 Y4.1000 F180\nG0 Z2\nG0 X-20.3854 Y4.1000\nG1 Z-0.2 F60\nG1 X-37.3899 Y4.1000 F180\nG0 Z2\nG0 X-37.0899 Y4.7000\nG1 Z-0.2 F60\nG1 X-20.4654 Y4.7000 F180\nG0 Z2\nG0 X-13.9915 Y4.7000\nG1 Z-0.2 F60\nG1 X-8.4654 Y4.7000 F180\nG0 Z2\nG0 X-8.5454 Y5.3000\nG1 Z-0.2 F60\nG1 X-14.5915 Y5.3000 F180\nG0 Z2\nG0 X-20.5454 Y5.3000\nG1 Z-0.2 F60\nG1 X-36.7899 Y5.3000 F180\nG0 Z2\nG0 X-36.4899 Y5.9000\nG1 Z-0.2 F60\nG1 X-20.6254 Y5.9000 F180\nG0 Z2\nG0 X-15.1915 Y5.9000\nG1 Z-0.2 F60\nG1 X-8.6254 Y5.9000 F180\nG0 Z2\nG0 X-8.7054 Y6.5000\nG1 Z-0.2 F60\nG1 X-15.7915 Y6.5000 F180\nG0 Z2\nG0 X-20.7054 Y6.5000\nG1 Z-0.2 F60\nG1 X-36.1899 Y6.5000 F180\nG0 Z2\nG0 X-35.8899 Y7.1000\nG1 Z-0.2 F60\nG1 X-20.7854 Y7.1000 F180\nG0 Z2\nG0 X-16.3915 Y7.1000\nG1 Z-0.2 F60\nG1 X-8.7854 Y7.1000 F180\nG0 Z2\nG0 X-8.8654 Y7.7000\nG1 Z-0.2 F60\nG1 X-16.9915 Y7.7000 F180\nG0 Z2\nG0 X-20.8654 Y7.7000\nG1 Z-0.2 F60\nG1 X-35.5899 Y7.7000 F180\nG0 Z2\nG0 X-35.2899 Y8.3000\nG1 Z-0.2 F60\nG1 X-20.9454 Y8.3000 F180\nG0 Z2\nG0 X-17.5915 Y8.3000\nG1 Z-0.2 F60\nG1 X-9.0085 Y8.3000 F180\nG0 Z2\nG0 X-9.6085 Y8.9000\nG1 Z-0.2 F60\nG1 X-18.1915 Y8.9000 F180\nG0 Z2\nG0 X-21.0254 Y8.9000\nG1 Z-0.2 F60\nG1 X-34.9899 Y8.9000 F180\nG0 Z2\nG0 X-34.6899 Y9.5000\nG1 Z-0.2 F60\nG1 X-21.1054 Y9.5000 F180\nG0 Z2\nG0 X-18.7915 Y9.5000\nG1 Z-0.2 F60\nG1 X-10.2085 Y9.5000 F180\nG0 Z2\nG0 X-10.8085 Y10.1000\nG1 Z-0.2 F60\nG1 X-19.3915 Y10.1000 F180\nG0 Z2\nG0 X-21.1854 Y10.1000\nG1 Z-0.2 F60\nG1 X-34.3899 Y10.1000 F180\nG0 Z2\nG0 X-34.0899 Y10.7000\nG1 Z-0.2 F60\nG1 X-21.2654 Y10.7000 F180\nG0 Z2\nG0 X-19.9915 Y10.7000\nG1 Z-0.2 F60\nG1 X-11.4085 Y10.7000 F180\nG0 Z2\nG0 X-12.0085 Y11.3000\nG1 Z-0.2 F60\nG1 X-33.7899 Y11.3000 F180\nG0 Z2\nG0 X-33.4899 Y11.9000\nG1 Z-0.2 F60\nG1 X-12.6085 Y11.9000 F180\nG0 Z2\nG0 X-13.2085 Y12.5000\nG1 Z-0.2 F60\nG1 X-33.1899 Y12.5000 F180\nG0 Z2\nG0 X-32.8899 Y13.1000\nG1 Z-0.2 F60\nG1 X-13.8085 Y13.1000 F180\nG0 Z2\nG0 X-14.4085 Y13.7000\nG1 Z-0.2 F60\nG1 X-32.5899 Y13.7000 F180\nG0 Z2\nG0 X-32.2899 Y14.3000\nG1 Z-0.2 F60\nG1 X-15.0085 Y14.3000 F180\nG0 Z2\nG0 X-15.6085 Y14.9000\nG1 Z-0.2 F60\nG1 X-31.9899 Y14.9000 F180\nG0 Z2\nG0 X-31.6899 Y15.5000\nG1 Z-0.2 F60\nG1 X-16.2085 Y15.5000 F180\nG0 Z2\nG0 X-16.8085 Y16.1000\nG1 Z-0.2 F60\nG1 X-31.3899 Y16.1000 F180\nG0 Z2\nG0 X-31.0899 Y16.7000\nG1 Z-0.2 F60\nG1 X-17.4085 Y16.7000 F180\nG0 Z2\nG0 X-18.0085 Y17.3000\nG1 Z-0.2 F60\nG1 X-30.7899 Y17.3000 F180\nG0 Z2\nG0 X-30.4899 Y17.9000\nG1 Z-0.2 F60\nG1 X-18.6085 Y17.9000 F180\nG0 Z2\nG0 X-19.2085 Y18.5000\nG1 Z-0.2 F60\nG1 X-30.1899 Y18.5000 F180\nG0 Z2\nG0 X-29.8899 Y19.1000\nG1 Z-0.2 F60\nG1 X-19.8085 Y19.1000 F180\nG0 Z2\nG0 X-20.4012 Y19.7000\nG1 Z-0.2 F60\nG1 X-29.5899 Y19.7000 F180\nG0 Z2\nG0 X-29.4990 Y20.3000\nG1 Z-0.2 F60\nG1 X-20.4012 Y20.3000 F180\nG0 Z2\nG0 X-11.6085 Y20.9000\nG1 Z-0.2 F60\nG1 X-29.4990 Y20.9000 F180\nG0 Z2\nG0 X-29.4990 Y21.5000\nG1 Z-0.2 F60\nG1 X-12.2085 Y21.5000 F180\nG0 Z2\nG0 X-12.8085 Y22.1000\nG1 Z-0.2 F60\nG1 X-29.4990 Y22.1000 F180\nG0 Z2\nG0 X-29.4990 Y22.7000\nG1 Z-0.2 F60\nG1 X-13.4085 Y22.7000 F180\nG0 Z2\nG0 X-14.0085 Y23.3000\nG1 Z-0.2 F60\nG1 X-29.4990 Y23.3000 F180\nG0 Z2\nG0 X-29.4990 Y23.9000\nG1 Z-0.2 F60\nG1 X-14.6085 Y23.9000 F180\nG0 Z2\nG0 X-15.2085 Y24.5000\nG1 Z-0.2 F60\nG1 X-29.4990 Y24.5000 F180\nG0 Z2\nG0 X-29.4990 Y25.1000\nG1 Z-0.2 F60\nG1 X-15.8085 Y25.1000 F180\nG0 Z2\nG0 X-16.4085 Y25.7000\nG1 Z-0.2 F60\nG1 X-29.4990 Y25.7000 F180\nG0 Z2\nG0 X-29.4990 Y26.3000\nG1 Z-0.2 F60\nG1 X-17.0085 Y26.3000 F180\nG0 Z2\nG0 X-17.6085 Y26.9000\nG1 Z-0.2 F60\nG1 X-29.4990 Y26.9000 F180\nG0 Z2\nG0 X-29.4990 Y27.5000\nG1 Z-0.2 F60\nG1 X-18.2085 Y27.5000 F180\nG0 Z2\nG0 X-18.8085 Y28.1000\nG1 Z-0.2 F60\nG1 X-29.4990 Y28.1000 F180\nG0 Z2\nG0 X-29.4990 Y28.7000\nG1 Z-0.2 F60\nG1 X-19.4085 Y28.7000 F180\nG0 Z2\nG0 X-20.0085 Y29.3000\nG1 Z-0.2 F60\nG1 X-29.4990 Y29.3000 F180\nG0 Z2\nG0 X-29.4990 Y29.9000\nG1 Z-0.2 F60\nG1 X-20.6085 Y29.9000 F180\nG0 Z2\nG0 X-21.2085 Y30.5000\nG1 Z-0.2 F60\nG1 X-29.4990 Y30.5000 F180\nG0 Z2\nG0 X-29.4990 Y31.1000\nG1 Z-0.2 F60\nG1 X-21.8085 Y31.1000 F180\nG0 Z2\nG0 X-22.4085 Y31.7000\nG1 Z-0.2 F60\nG1 X-29.4990 Y31.7000 F180\nG0 Z2\nG0 X-29.4990 Y32.3000\nG1 Z-0.2 F60\nG1 X-23.0085 Y32.3000 F180\nG0 Z2\nG0 X-23.6085 Y32.9000\nG1 Z-0.2 F60\nG1 X-29.4990 Y32.9000 F180\nG0 Z2\nG0 X-29.4990 Y33.5000\nG1 Z-0.2 F60\nG1 X-24.2085 Y33.5000 F180\nG0 Z2\nG0 X-24.8085 Y34.1000\nG1 Z-0.2 F60\nG1 X-29.4990 Y34.1000 F180\nG0 Z2\nG0 X-29.4990 Y34.7000\nG1 Z-0.2 F60\nG1 X-25.4085 Y34.7000 F180\nG0 Z2\nG0 X-26.0085 Y35.3000\nG1 Z-0.2 F60\nG1 X-29.4990 Y35.3000 F180\nG0 Z2\nG0 X-29.4990 Y35.9000\nG1 Z-0.2 F60\nG1 X-26.6085 Y35.9000 F180\nG0 Z2\nG0 X-27.2085 Y36.5000\nG1 Z-0.2 F60\nG1 X-29.4990 Y36.5000 F180\nG0 Z2\nG0 X-29.4990 Y37.1000\nG1 Z-0.2 F60\nG1 X-27.8085 Y37.1000 F180\nG0 Z2\nG0 X-28.4085 Y37.7000\nG1 Z-0.2 F60\nG1 X-29.4990 Y37.7000 F180\nG0 Z2\nG0 X-29.4990 Y38.3000\nG1 Z-0.2 F60\nG1 X-29.0085 Y38.3000 F180\nG0 Z2\n(Logohaelfte 2)\nG0 X8.7054 Y-38.5000\nG1 Z-0.2 F60\nG1 X9.0174 Y-38.5000 F180\nG0 Z2\nG0 X9.7374 Y-37.9000\nG1 Z-0.2 F60\nG1 X8.7854 Y-37.9000 F180\nG0 Z2\nG0 X8.8654 Y-37.3000\nG1 Z-0.2 F60\nG1 X10.4574 Y-37.3000 F180\nG0 Z2\nG0 X11.1774 Y-36.7000\nG1 Z-0.2 F60\nG1 X8.9454 Y-36.7000 F180\nG0 Z2\nG0 X9.0254 Y-36.1000\nG1 Z-0.2 F60\nG1 X11.8974 Y-36.1000 F180\nG0 Z2\nG0 X12.6174 Y-35.5000\nG1 Z-0.2 F60\nG1 X9.1054 Y-35.5000 F180\nG0 Z2\nG0 X9.1854 Y-34.9000\nG1 Z-0.2 F60\nG1 X13.3374 Y-34.9000 F180\nG0 Z2\nG0 X14.0574 Y-34.3000\nG1 Z-0.2 F60\nG1 X9.2654 Y-34.3000 F180\nG0 Z2\nG0 X9.3454 Y-33.7000\nG1 Z-0.2 F60\nG1 X14.3346 Y-33.7000 F180\nG0 Z2\nG0 X14.4146 Y-33.1000\nG1 Z-0.2 F60\nG1 X9.4254 Y-33.1000 F180\nG0 Z2\nG0 X9.5054 Y-32.5000\nG1 Z-0.2 F60\nG1 X14.4946 Y-32.5000 F180\nG0 Z2\nG0 X14.5746 Y-31.9000\nG1 Z-0.2 F60\nG1 X9.5854 Y-31.9000 F180\nG0 Z2\nG0 X9.6654 Y-31.3000\nG1 Z-0.2 F60\nG1 X14.6546 Y-31.3000 F180\nG0 Z2\nG0 X14.7346 Y-30.7000\nG1 Z-0.2 F60\nG1 X9.7454 Y-30.7000 F180\nG0 Z2\nG0 X9.8254 Y-30.1000\nG1 Z-0.2 F60\nG1 X14.8146 Y-30.1000 F180\nG0 Z2\nG0 X14.8946 Y-29.5000\nG1 Z-0.2 F60\nG1 X9.3650 Y-29.5000 F180\nG0 Z2\nG0 X3.9854 Y-28.9000\nG1 Z-0.2 F60\nG1 X14.9746 Y-28.9000 F180\nG0 Z2\nG0 X15.0546 Y-28.3000\nG1 Z-0.2 F60\nG1 X4.0654 Y-28.3000 F180\nG0 Z2\nG0 X4.1454 Y-27.7000\nG1 Z-0.2 F60\nG1 X15.1346 Y-27.7000 F180\nG0 Z2\nG0 X15.2146 Y-27.1000\nG1 Z-0.2 F60\nG1 X4.2254 Y-27.1000 F180\nG0 Z2\nG0 X4.3054 Y-26.5000\nG1 Z-0.2 F60\nG1 X15.2946 Y-26.5000 F180\nG0 Z2\nG0 X15.3746 Y-25.9000\nG1 Z-0.2 F60\nG1 X4.3854 Y-25.9000 F180\nG0 Z2\nG0 X4.4654 Y-25.3000\nG1 Z-0.2 F60\nG1 X15.4546 Y-25.3000 F180\nG0 Z2\nG0 X15.5346 Y-24.7000\nG1 Z-0.2 F60\nG1 X4.5454 Y-24.7000 F180\nG0 Z2\nG0 X4.6254 Y-24.1000\nG1 Z-0.2 F60\nG1 X15.6146 Y-24.1000 F180\nG0 Z2\nG0 X15.6946 Y-23.5000\nG1 Z-0.2 F60\nG1 X4.7054 Y-23.5000 F180\nG0 Z2\nG0 X4.7854 Y-22.9000\nG1 Z-0.2 F60\nG1 X15.7746 Y-22.9000 F180\nG0 Z2\nG0 X15.8546 Y-22.3000\nG1 Z-0.2 F60\nG1 X4.8654 Y-22.3000 F180\nG0 Z2\nG0 X4.9454 Y-21.7000\nG1 Z-0.2 F60\nG1 X15.9346 Y-21.7000 F180\nG0 Z2\nG0 X16.0146 Y-21.1000\nG1 Z-0.2 F60\nG1 X5.0254 Y-21.1000 F180\nG0 Z2\nG0 X5.1054 Y-20.5000\nG1 Z-0.2 F60\nG1 X16.0946 Y-20.5000 F180\nG0 Z2\nG0 X16.1746 Y-19.9000\nG1 Z-0.2 F60\nG1 X5.1854 Y-19.9000 F180\nG0 Z2\nG0 X5.2654 Y-19.3000\nG1 Z-0.2 F60\nG1 X16.2546 Y-19.3000 F180\nG0 Z2\nG0 X20.5915 Y-18.7000\nG1 Z-0.2 F60\nG1 X19.4085 Y-18.7000 F180\nG0 Z2\nG0 X16.3346 Y-18.7000\nG1 Z-0.2 F60\nG1 X5.3454 Y-18.7000 F180\nG0 Z2\nG0 X5.4254 Y-18.1000\nG1 Z-0.2 F60\nG1 X16.4146 Y-18.1000 F180\nG0 Z2\nG0 X18.8085 Y-18.1000\nG1 Z-0.2 F60\nG1 X21.1915 Y-18.1000 F180\nG0 Z2\nG0 X21.7915 Y-17.5000\nG1 Z-0.2 F60\nG1 X18.2085 Y-17.5000 F180\nG0 Z2\nG0 X16.4946 Y-17.5000\nG1 Z-0.2 F60\nG1 X5.5054 Y-17.5000 F180\nG0 Z2\nG0 X5.5854 Y-16.9000\nG1 Z-0.2 F60\nG1 X16.5837 Y-16.9000 F180\nG0 Z2\nG0 X17.6085 Y-16.9000\nG1 Z-0.2 F60\nG1 X22.3915 Y-16.9000 F180\nG0 Z2\nG0 X22.9915 Y-16.3000\nG1 Z-0.2 F60\nG1 X5.6654 Y-16.3000 F180\nG0 Z2\nG0 X5.7454 Y-15.7000\nG1 Z-0.2 F60\nG1 X23.5915 Y-15.7000 F180\nG0 Z2\nG0 X24.1915 Y-15.1000\nG1 Z-0.2 F60\nG1 X5.8254 Y-15.1000 F180\nG0 Z2\nG0 X5.9054 Y-14.5000\nG1 Z-0.2 F60\nG1 X24.7915 Y-14.5000 F180\nG0 Z2\nG0 X25.3915 Y-13.9000\nG1 Z-0.2 F60\nG1 X5.9854 Y-13.9000 F180\nG0 Z2\nG0 X6.0654 Y-13.3000\nG1 Z-0.2 F60\nG1 X25.9915 Y-13.3000 F180\nG0 Z2\nG0 X26.5915 Y-12.7000\nG1 Z-0.2 F60\nG1 X6.1454 Y-12.7000 F180\nG0 Z2\nG0 X6.2254 Y-12.1000\nG1 Z-0.2 F60\nG1 X27.1915 Y-12.1000 F180\nG0 Z2\nG0 X27.7915 Y-11.5000\nG1 Z-0.2 F60\nG1 X6.3054 Y-11.5000 F180\nG0 Z2\nG0 X6.3854 Y-10.9000\nG1 Z-0.2 F60\nG1 X28.3915 Y-10.9000 F180\nG0 Z2\nG0 X28.9915 Y-10.3000\nG1 Z-0.2 F60\nG1 X6.4654 Y-10.3000 F180\nG0 Z2\nG0 X6.5454 Y-9.7000\nG1 Z-0.2 F60\nG1 X29.5915 Y-9.7000 F180\nG0 Z2\nG0 X30.1915 Y-9.1000\nG1 Z-0.2 F60\nG1 X6.6254 Y-9.1000 F180\nG0 Z2\nG0 X8.0657 Y-8.5000\nG1 Z-0.2 F60\nG1 X30.7915 Y-8.5000 F180\nG0 Z2\nG0 X31.3915 Y-7.9000\nG1 Z-0.2 F60\nG1 X10.4657 Y-7.9000 F180\nG0 Z2\nG0 X12.8657 Y-7.3000\nG1 Z-0.2 F60\nG1 X31.9915 Y-7.3000 F180\nG0 Z2\nG0 X32.5915 Y-6.7000\nG1 Z-0.2 F60\nG1 X15.2657 Y-6.7000 F180\nG0 Z2\nG0 X17.6657 Y-6.1000\nG1 Z-0.2 F60\nG1 X33.1915 Y-6.1000 F180\nG0 Z2\nG0 X33.7915 Y-5.5000\nG1 Z-0.2 F60\nG1 X19.0971 Y-5.5000 F180\nG0 Z2\nG0 X19.1854 Y-4.9000\nG1 Z-0.2 F60\nG1 X34.3915 Y-4.9000 F180\nG0 Z2\nG0 X34.9915 Y-4.3000\nG1 Z-0.2 F60\nG1 X19.2654 Y-4.3000 F180\nG0 Z2\nG0 X19.3454 Y-3.7000\nG1 Z-0.2 F60\nG1 X35.5915 Y-3.7000 F180\nG0 Z2\nG0 X36.1915 Y-3.1000\nG1 Z-0.2 F60\nG1 X19.4254 Y-3.1000 F180\nG0 Z2\nG0 X19.5054 Y-2.5000\nG1 Z-0.2 F60\nG1 X36.7915 Y-2.5000 F180\nG0 Z2\nG0 X37.3915 Y-1.9000\nG1 Z-0.2 F60\nG1 X19.5854 Y-1.9000 F180\nG0 Z2\nG0 X7.6654 Y-1.3000\nG1 Z-0.2 F60\nG1 X7.9915 Y-1.3000 F180\nG0 Z2\nG0 X19.6654 Y-1.3000\nG1 Z-0.2 F60\nG1 X37.9915 Y-1.3000 F180\nG0 Z2\nG0 X38.5915 Y-0.7000\nG1 Z-0.2 F60\nG1 X19.7454 Y-0.7000 F180\nG0 Z2\nG0 X8.5915 Y-0.7000\nG1 Z-0.2 F60\nG1 X7.7454 Y-0.7000 F180\nG0 Z2\nG0 X7.8254 Y-0.1000\nG1 Z-0.2 F60\nG1 X9.1915 Y-0.1000 F180\nG0 Z2\nG0 X19.8254 Y-0.1000\nG1 Z-0.2 F60\nG1 X39.1915 Y-0.1000 F180\nG0 Z2\nG0 X39.1899 Y0.5000\nG1 Z-0.2 F60\nG1 X19.9054 Y0.5000 F180\nG0 Z2\nG0 X9.7915 Y0.5000\nG1 Z-0.2 F60\nG1 X7.9054 Y0.5000 F180\nG0 Z2\nG0 X7.9854 Y1.1000\nG1 Z-0.2 F60\nG1 X10.3915 Y1.1000 F180\nG0 Z2\nG0 X19.9854 Y1.1000\nG1 Z-0.2 F60\nG1 X38.8899 Y1.1000 F180\nG0 Z2\nG0 X38.5899 Y1.7000\nG1 Z-0.2 F60\nG1 X20.0654 Y1.7000 F180\nG0 Z2\nG0 X10.9915 Y1.7000\nG1 Z-0.2 F60\nG1 X8.0654 Y1.7000 F180\nG0 Z2\nG0 X8.1454 Y2.3000\nG1 Z-0.2 F60\nG1 X11.5915 Y2.3000 F180\nG0 Z2\nG0 X20.1454 Y2.3000\nG1 Z-0.2 F60\nG1 X38.2899 Y2.3000 F180\nG0 Z2\nG0 X37.9899 Y2.9000\nG1 Z-0.2 F60\nG1 X20.2254 Y2.9000 F180\nG0 Z2\nG0 X12.1915 Y2.9000\nG1 Z-0.2 F60\nG1 X8.2254 Y2.9000 F180\nG0 Z2\nG0 X8.3054 Y3.5000\nG1 Z-0.2 F60\nG1 X12.7915 Y3.5000 F180\nG0 Z2\nG0 X20.3054 Y3.5000\nG1 Z-0.2 F60\nG1 X37.6899 Y3.5000 F180\nG0 Z2\nG0 X37.3899 Y4.1000\nG1 Z-0.2 F60\nG1 X20.3854 Y4.1000 F180\nG0 Z2\nG0 X13.3915 Y4.1000\nG1 Z-0.2 F60\nG1 X8.3854 Y4.1000 F180\nG0 Z2\nG0 X8.4654 Y4.7000\nG1 Z-0.2 F60\nG1 X13.9915 Y4.7000 F180\nG0 Z2\nG0 X20.4654 Y4.7000\nG1 Z-0.2 F60\nG1 X37.0899 Y4.7000 F180\nG0 Z2\nG0 X36.7899 Y5.3000\nG1 Z-0.2 F60\nG1 X20.5454 Y5.3000 F180\nG0 Z2\nG0 X14.5915 Y5.3000\nG1 Z-0.2 F60\nG1 X8.5454 Y5.3000 F180\nG0 Z2\nG0 X8.6254 Y5.9000\nG1 Z-0.2 F60\nG1 X15.1915 Y5.9000 F180\nG0 Z2\nG0 X20.6254 Y5.9000\nG1 Z-0.2 F60\nG1 X36.4899 Y5.9000 F180\nG0 Z2\nG0 X36.1899 Y6.5000\nG1 Z-0.2 F60\nG1 X20.7054 Y6.5000 F180\nG0 Z2\nG0 X15.7915 Y6.5000\nG1 Z-0.2 F60\nG1 X8.7054 Y6.5000 F180\nG0 Z2\nG0 X8.7854 Y7.1000\nG1 Z-0.2 F60\nG1 X16.3915 Y7.1000 F180\nG0 Z2\nG0 X20.7854 Y7.1000\nG1 Z-0.2 F60\nG1 X35.8899 Y7.1000 F180\nG0 Z2\nG0 X35.5899 Y7.7000\nG1 Z-0.2 F60\nG1 X20.8654 Y7.7000 F180\nG0 Z2\nG0 X16.9915 Y7.7000\nG1 Z-0.2 F60\nG1 X8.8654 Y7.7000 F180\nG0 Z2\nG0 X9.0085 Y8.3000\nG1 Z-0.2 F60\nG1 X17.5915 Y8.3000 F180\nG0 Z2\nG0 X20.9454 Y8.3000\nG1 Z-0.2 F60\nG1 X35.2899 Y8.3000 F180\nG0 Z2\nG0 X34.9899 Y8.9000\nG1 Z-0.2 F60\nG1 X21.0254 Y8.9000 F180\nG0 Z2\nG0 X18.1915 Y8.9000\nG1 Z-0.2 F60\nG1 X9.6085 Y8.9000 F180\nG0 Z2\nG0 X10.2085 Y9.5000\nG1 Z-0.2 F60\nG1 X18.7915 Y9.5000 F180\nG0 Z2\nG0 X21.1054 Y9.5000\nG1 Z-0.2 F60\nG1 X34.6899 Y9.5000 F180\nG0 Z2\nG0 X34.3899 Y10.1000\nG1 Z-0.2 F60\nG1 X21.1854 Y10.1000 F180\nG0 Z2\nG0 X19.3915 Y10.1000\nG1 Z-0.2 F60\nG1 X10.8085 Y10.1000 F180\nG0 Z2\nG0 X11.4085 Y10.7000\nG1 Z-0.2 F60\nG1 X19.9915 Y10.7000 F180\nG0 Z2\nG0 X21.2654 Y10.7000\nG1 Z-0.2 F60\nG1 X34.0899 Y10.7000 F180\nG0 Z2\nG0 X33.7899 Y11.3000\nG1 Z-0.2 F60\nG1 X12.0085 Y11.3000 F180\nG0 Z2\nG0 X12.6085 Y11.9000\nG1 Z-0.2 F60\nG1 X33.4899 Y11.9000 F180\nG0 Z2\nG0 X33.1899 Y12.5000\nG1 Z-0.2 F60\nG1 X13.2085 Y12.5000 F180\nG0 Z2\nG0 X13.8085 Y13.1000\nG1 Z-0.2 F60\nG1 X32.8899 Y13.1000 F180\nG0 Z2\nG0 X32.5899 Y13.7000\nG1 Z-0.2 F60\nG1 X14.4085 Y13.7000 F180\nG0 Z2\nG0 X15.0085 Y14.3000\nG1 Z-0.2 F60\nG1 X32.2899 Y14.3000 F180\nG0 Z2\nG0 X31.9899 Y14.9000\nG1 Z-0.2 F60\nG1 X15.6085 Y14.9000 F180\nG0 Z2\nG0 X16.2085 Y15.5000\nG1 Z-0.2 F60\nG1 X31.6899 Y15.5000 F180\nG0 Z2\nG0 X31.3899 Y16.1000\nG1 Z-0.2 F60\nG1 X16.8085 Y16.1000 F180\nG0 Z2\nG0 X17.4085 Y16.7000\nG1 Z-0.2 F60\nG1 X31.0899 Y16.7000 F180\nG0 Z2\nG0 X30.7899 Y17.3000\nG1 Z-0.2 F60\nG1 X18.0085 Y17.3000 F180\nG0 Z2\nG0 X18.6085 Y17.9000\nG1 Z-0.2 F60\nG1 X30.4899 Y17.9000 F180\nG0 Z2\nG0 X30.1899 Y18.5000\nG1 Z-0.2 F60\nG1 X19.2085 Y18.5000 F180\nG0 Z2\nG0 X19.8085 Y19.1000\nG1 Z-0.2 F60\nG1 X29.8899 Y19.1000 F180\nG0 Z2\nG0 X29.5899 Y19.7000\nG1 Z-0.2 F60\nG1 X20.4012 Y19.7000 F180\nG0 Z2\nG0 X20.4012 Y20.3000\nG1 Z-0.2 F60\nG1 X29.4990 Y20.3000 F180\nG0 Z2\nG0 X29.4990 Y20.9000\nG1 Z-0.2 F60\nG1 X11.6085 Y20.9000 F180\nG0 Z2\nG0 X12.2085 Y21.5000\nG1 Z-0.2 F60\nG1 X29.4990 Y21.5000 F180\nG0 Z2\nG0 X29.4990 Y22.1000\nG1 Z-0.2 F60\nG1 X12.8085 Y22.1000 F180\nG0 Z2\nG0 X13.4085 Y22.7000\nG1 Z-0.2 F60\nG1 X29.4990 Y22.7000 F180\nG0 Z2\nG0 X29.4990 Y23.3000\nG1 Z-0.2 F60\nG1 X14.0085 Y23.3000 F180\nG0 Z2\nG0 X14.6085 Y23.9000\nG1 Z-0.2 F60\nG1 X29.4990 Y23.9000 F180\nG0 Z2\nG0 X29.4990 Y24.5000\nG1 Z-0.2 F60\nG1 X15.2085 Y24.5000 F180\nG0 Z2\nG0 X15.8085 Y25.1000\nG1 Z-0.2 F60\nG1 X29.4990 Y25.1000 F180\nG0 Z2\nG0 X29.4990 Y25.7000\nG1 Z-0.2 F60\nG1 X16.4085 Y25.7000 F180\nG0 Z2\nG0 X17.0085 Y26.3000\nG1 Z-0.2 F60\nG1 X29.4990 Y26.3000 F180\nG0 Z2\nG0 X29.4990 Y26.9000\nG1 Z-0.2 F60\nG1 X17.6085 Y26.9000 F180\nG0 Z2\nG0 X18.2085 Y27.5000\nG1 Z-0.2 F60\nG1 X29.4990 Y27.5000 F180\nG0 Z2\nG0 X29.4990 Y28.1000\nG1 Z-0.2 F60\nG1 X18.8085 Y28.1000 F180\nG0 Z2\nG0 X19.4085 Y28.7000\nG1 Z-0.2 F60\nG1 X29.4990 Y28.7000 F180\nG0 Z2\nG0 X29.4990 Y29.3000\nG1 Z-0.2 F60\nG1 X20.0085 Y29.3000 F180\nG0 Z2\nG0 X20.6085 Y29.9000\nG1 Z-0.2 F60\nG1 X29.4990 Y29.9000 F180\nG0 Z2\nG0 X29.4990 Y30.5000\nG1 Z-0.2 F60\nG1 X21.2085 Y30.5000 F180\nG0 Z2\nG0 X21.8085 Y31.1000\nG1 Z-0.2 F60\nG1 X29.4990 Y31.1000 F180\nG0 Z2\nG0 X29.4990 Y31.7000\nG1 Z-0.2 F60\nG1 X22.4085 Y31.7000 F180\nG0 Z2\nG0 X23.0085 Y32.3000\nG1 Z-0.2 F60\nG1 X29.4990 Y32.3000 F180\nG0 Z2\nG0 X29.4990 Y32.9000\nG1 Z-0.2 F60\nG1 X23.6085 Y32.9000 F180\nG0 Z2\nG0 X24.2085 Y33.5000\nG1 Z-0.2 F60\nG1 X29.4990 Y33.5000 F180\nG0 Z2\nG0 X29.4990 Y34.1000\nG1 Z-0.2 F60\nG1 X24.8085 Y34.1000 F180\nG0 Z2\nG0 X25.4085 Y34.7000\nG1 Z-0.2 F60\nG1 X29.4990 Y34.7000 F180\nG0 Z2\nG0 X29.4990 Y35.3000\nG1 Z-0.2 F60\nG1 X26.0085 Y35.3000 F180\nG0 Z2\nG0 X26.6085 Y35.9000\nG1 Z-0.2 F60\nG1 X29.4990 Y35.9000 F180\nG0 Z2\nG0 X29.4990 Y36.5000\nG1 Z-0.2 F60\nG1 X27.2085 Y36.5000 F180\nG0 Z2\nG0 X27.8085 Y37.1000\nG1 Z-0.2 F60\nG1 X29.4990 Y37.1000 F180\nG0 Z2\nG0 X29.4990 Y37.7000\nG1 Z-0.2 F60\nG1 X28.4085 Y37.7000 F180\nG0 Z2\nG0 X29.0085 Y38.3000\nG1 Z-0.2 F60\nG1 X29.4990 Y38.3000 F180\nG0 Z2\nG0 X0 Y0\nM2\n";
  // END GENERATED LUPUS DEMO
  const byId=id=>document.getElementById(id);
  const field=(id,label,value,step='any',extra='')=>`<label>${label}<input id="${id}" type="number" inputmode="decimal" step="${step}" value="${value}" ${extra}></label>`;
  const head=text=>`<div class="card-head"><h2>${text}</h2></div>`;
  let request, onNavigate, onStatus, compiled=null, generation=0, compilation=0;
  let cycleBusy=false,cycleOperation=0,sketchFrame=0,documentCentres=null;
  let previewOperation=0;
  let lineStarts=[0],displayRows=[],selectionFrame=0;
  let selectionPaths=new Map(),selectionMoves=new Map(),lineBlocks=new Map(),projectedSegments={xy:[],xz:[],yz:[]};
  const selectedPaths={xy:null,xz:null,yz:null};
  const executionViews={xy:null,xz:null,yz:null};
  const programModel=window.PipNcProgramModel;
  let execution=null,executionOnline=false,executionSupported=false,executionBusy=false,executionFrame=0,executionDisplayFresh=true,executionLimitsReady=true,executionMotionReady=true,executionMotionLocked=false,executionP4=false;
  let executionPermissions=null,executionSessionOwned=false;
  const machineText=value=>window.PipNcStatusText?.text(value,executionP4)??(executionP4?(value==null?'':'Unbekannte Maschinenmeldung'):typeof value==='string'?value:'');
  let controllerProgramReason=null;
  let executionPaintAt=-Infinity,executionPaintKey='',executionPaintPreview=null;
  let executionOwnerRun=null,executionReadPending=false,executionReadNeeded=true,executionRevision=-1;
  let executionSourceLine=0,executionFeedback='',executionOperation=0,executionConnection=0;
  let executionTempoPending=null;
  let programDetailsReady=true,executionRetainDisplay=false,executionPositionInvalid=false;
  let executionDetailIdentity='';
  let executionTimingDisplay=null;
  const codeDetailFields=new Set(['origin','position','target','motion_fraction','instruction_index','native_motion_index','native_motion_source_line','elapsed_plan_seconds','elapsed_active_seconds','total_plan_seconds','total_plan_known','rolling','buffered_seconds','total_blocks','motion_blocks','event_blocks','loaded_blocks','dwell_remaining_seconds']);
  let executionFollow=true,followedLine=0,expectedEditorScroll=null,lastEditorScroll=0,editorTouchY=null;
  let controllerEpoch=null,controllerLabel='Adapter',controllerSwitching=false,programCanStart=false,currentPage='manual',manualBusy=false;
  const programReadOnly=new URLSearchParams(location.search).get('observe')==='1';
  let executionToken=null;
  function sessionValue(key,value) {
    try {if(value===undefined)return sessionStorage.getItem(key);if(value===null)sessionStorage.removeItem(key);else sessionStorage.setItem(key,value);}catch(error){}
    return null;
  }
  function clientToken() {
    if(executionToken)return executionToken;
    const stored=sessionValue('pipnc.program.token');
    if(typeof stored==='string'&&/^[a-zA-Z0-9_-]{32,128}$/.test(stored))return executionToken=stored;
    const bytes=new Uint8Array(32);
    if(window.crypto?.getRandomValues)window.crypto.getRandomValues(bytes);
    else for(let i=0;i<bytes.length;i++)bytes[i]=Math.floor(Math.random()*256);
    executionToken=Array.from(bytes,value=>value.toString(16).padStart(2,'0')).join('');
    sessionValue('pipnc.program.token',executionToken);return executionToken;
  }
  const executionMatches=()=>Boolean(compiled&&programModel.matches(compiled.preview,execution)&&programModel.sameSource(compiled.source,byId('gcode-source')?.value));
  const executionOwns=()=>Boolean((executionP4?executionSessionOwned:programCanStart)&&execution?.run_id&&executionOwnerRun===execution.run_id);
  const executionLocksCode=(matches=executionMatches())=>executionBusy||(programModel.active(execution?.status)&&matches);

  const recipeIds=['length','width','radius','angle','tool','depth','stepdown','stepover','feed','entry','safe','nx','ny','dx','dy'];
  const modes={mode:'clear'};
  let detailDraft=null,detailBusy=false,detailOperation=0,codeBusy=false;
  let demoPending=false,codeOrigin='demo',fileImportOperation=0,codeRevalidationPending=false,codeCompileOperation=0;
  let programToolNumber=null,toolSelectionTouched=false,toolRevision=null;
  let documentToolContext={preview_tool_diameter:1},documentToolContextExact=false;
  function updateCodeIdentity() {
    const source=byId('gcode-source').value;
    const name=!source.trim()?'Neues Programm':codeOrigin==='demo'?
      `Lupus-Demo${source===DEMO_SOURCE?'':' · bearbeitet'}`:codeOrigin;
    byId('gcode-document-label').textContent=name;
  }
  function executionMarkup() {
    return `<section id="program-run" class="program-execution" aria-label="Programmlauf">
      <div class="execution-readout"><span id="program-status">Bereit</span><output id="program-time" aria-label="Programmlaufzeit">Aktiv — · Rest —</output><span id="program-source-match" hidden></span></div>
      <div class="execution-controls"><label id="program-tempo-label">Tempo<select id="program-override" aria-label="Programmlauftempo in Prozent">${[1,10,25,50,100,200,500,1000,5000,10000].map(value=>`<option value="${value}"${value===100?' selected':''}>${value} %</option>`).join('')}</select></label><label class="execution-follow"><input id="program-follow" type="checkbox" checked aria-label="Aktive Zeile verfolgen">Folgen</label><button id="program-load" type="button" hidden>Lauf anzeigen</button></div>
      <p id="program-notice" class="sr-only" hidden></p>
    </section>`;
  }
  function mountProgramControls(){
    if(byId('program-start'))return;
    const controls=document.createElement('div');controls.className='program-shell';controls.setAttribute('role','group');controls.setAttribute('aria-label','Programmbedienung');
    controls.innerHTML='<div class="tile"><button id="program-start" type="button" disabled aria-label="Programm starten" title="Programm auf CODE starten"><svg class="icon" viewBox="0 0 24 24" aria-hidden="true"><path d="m7 3 14 9-14 9Z"/></svg></button><small id="program-start-caption">Start</small></div><div class="tile"><button id="program-pause" type="button" disabled aria-label="Programm pausieren" title="Programm pausieren"><svg class="icon" viewBox="0 0 24 24" aria-hidden="true"><path d="M6 3h4v18H6ZM15 3h4v18h-4Z"/></svg></button><small>Pause</small></div>';
    byId('stop').before(controls);
  }
  function patchText(node,text) {if(node&&node.textContent!==text)node.textContent=text;}
  function pendingProgramTempo() {
    const pending=executionTempoPending;
    if(pending&&(pending.operation!==executionOperation||pending.connection!==executionConnection||pending.run!==(execution?.run_id??null)))executionTempoPending=null;
    return executionTempoPending;
  }
  function executionControls(matches=executionMatches()) {
    const start=byId('program-start');if(!start)return;
    const active=programModel.active(execution?.status),own=executionOwns();
    const lock=executionLocksCode(matches),permission=programModel.permissions({online:executionOnline,supported:executionSupported,canStart:programCanStart,canControl:own,canPause:execution?.can_pause!==false,canResume:execution?.can_resume!==false,limitsReady:executionLimitsReady,readOnly:programReadOnly||!executionDisplayFresh,switching:controllerSwitching,pending:executionBusy,page:currentPage,status:execution?.status,matches,prepared:Boolean(matches||(!active&&compiled?.preview.document_key&&programModel.sameSource(compiled.source,byId('gcode-source').value))),editing:codeBusy||detailBusy,manualBusy});
    const {available,resume}=permission,onCode=currentPage==='gcode';
    const allowed=key=>!executionP4||executionPermissions?.[key]?.allowed===true;
    start.disabled=!permission.start||!programDetailsReady||executionMotionLocked||!allowed(resume?'program_resume':'program_start');
    const reason=machineText(execution?.reason)||machineText(controllerProgramReason);
    start.setAttribute('aria-label',resume?'Programm fortsetzen':'Programm starten');start.title=onCode?(executionSupported?'Programm auf '+controllerLabel+(resume?' fortsetzen':' starten'):(reason||'Adapter unterstützt keinen Programmlauf.')):'Start und Weiter sind auf CODE verfügbar.';
    patchText(byId('program-start-caption'),resume?'Weiter':'Start');
    byId('program-pause').disabled=!permission.pause||!allowed('program_pause');
    byId('program-override').disabled=!available||!programDetailsReady||(active&&(!own||!allowed('program_override')))||((active||!executionP4)&&execution?.can_override===false);
    const tempo=byId('program-override'),minimum=execution?.override_min??100,maximum=execution?.override_max??100;
    tempo.title=maximum<=100?'Angeforderter Vorschub × Prozent, innerhalb der Achsgrenzen. Änderung vor Start oder in bestätigter Bewegungspause; G0 bleibt unverändert.':'Tempo der virtuellen Simulationsuhr.';
    if(!active&&(!Number.isFinite(Number(tempo.value))||Number(tempo.value)<minimum||Number(tempo.value)>maximum)){
      const value=String(Math.min(maximum,Math.max(minimum,100)));
      if(![...tempo.options].some(option=>option.value===value))tempo.add(new Option(value+' %',value));
      tempo.value=value;
    }
    for(const option of tempo.options)option.disabled=Number(option.value)<minimum||Number(option.value)>maximum;
    if(maximum<=minimum)tempo.disabled=true;
    byId('program-tempo-label').hidden=!executionSupported;
    byId('program-load').hidden=!execution?.run_id||matches;
    byId('program-load').disabled=!executionOnline||!programDetailsReady||controllerSwitching||executionBusy;
    const sourceMatch=byId('program-source-match');sourceMatch.hidden=!execution?.run_id;
    patchText(sourceMatch,!execution?.run_id?'':!executionOnline||!executionDisplayFresh?'Zuordnung zum Lauf nicht aktuell':matches?'Editor passt zum Lauf':'Anderer Editorstand · Lauf anzeigen');
    byId('program-follow').checked=executionFollow;
    byId('program-follow').parentElement.hidden=!executionSupported;
    byId('gcode-source').readOnly=lock;
    byId('gcode-import').disabled=lock;
    byId('gcode-compile').disabled=lock||codeBusy||detailBusy||!allowed('program_compile');
    byId('cycle-generate').disabled=cycleBusy||lock;
    byId('gcode-line-fields').disabled=lock||detailBusy;
    if(lock)byId('gcode-line-apply').disabled=true;
    const pendingTempo=pendingProgramTempo(),nativeOverride=execution?.override_preparing===true;
    const preparing=execution?.status==='running'&&[12,28,'loading','preparing'].includes(execution.native_phase);
    const loadingTempo=preparing&&Number.isFinite(execution?.override_requested_percent)&&execution.override_requested_percent!==execution.override_percent;
    const overridePreparing=Boolean(pendingTempo||nativeOverride||loadingTempo),requestedTempo=pendingTempo?.percent??execution?.override_requested_percent;
    const status=execution?.wait_reason==='m0'?'Programmhalt M0':execution?.wait_reason==='dwell'?(execution?.status==='paused'?'Verweilzeit pausiert':'Verweilzeit G4'):programModel.status(execution?.status);
    const blockProgress=Number.isFinite(execution?.loaded_blocks)&&Number.isFinite(execution?.total_blocks)?` · ${execution.loaded_blocks} / ${execution.total_blocks} Blöcke`:'';
    patchText(byId('program-status'),!executionSupported?(reason||'Adapter unterstützt keinen Programmlauf.'):pendingTempo||nativeOverride?`Tempo ${requestedTempo} % wird bestätigt`:preparing?`Vorbereiten${blockProgress}${loadingTempo?` · Tempo ${requestedTempo} % angefordert`:''}`:execution?.run_id?status+(execution.source_line?` · Zeile ${execution.source_line}`:''):'Bereit');
    const time=window.PipNcRuntime.format;
    const timingIdentity=JSON.stringify([executionConnection,execution?.run_id,execution?.document_key]);
    if(executionTimingDisplay?.identity!==timingIdentity)executionTimingDisplay={identity:timingIdentity,active:null,dwell:null};
    if(programDetailsReady){executionTimingDisplay.active=execution?.elapsed_active_seconds;executionTimingDisplay.dwell=execution?.dwell_remaining_seconds;}
    byId('program-time').hidden=!executionSupported;
    patchText(byId('program-time'),execution?.run_id?`Aktiv ${time(executionTimingDisplay.active)} · ${overridePreparing?'Rest wird neu berechnet':`Rest ca. ${time(execution.remaining_seconds)}`}${execution.remaining_manual_tool_changes?' + Wechselpause':''}${execution.wait_reason==='m0'?' + Bedienpause':''}${execution.wait_reason==='dwell'&&Number.isFinite(executionTimingDisplay.dwell)?` · G4 noch ${time(executionTimingDisplay.dwell)}`:''}`:'Aktiv — · Rest —');
    const choice=byId('program-override'),value=String((overridePreparing?requestedTempo:execution?.override_percent)??choice.value);
    if((active||pendingTempo)&&(overridePreparing||document.activeElement!==choice)){if(![...choice.options].some(o=>o.value===value))choice.add(new Option(value+' %',value));choice.value=value;}
    let note=executionFeedback||(executionP4?(machineText(execution?.validation_error)||machineText(execution?.override_validation_error)||machineText(execution?.message)||machineText(execution?.override_error)):'');
    if(!note){
      if(!executionOnline)note='Verbindung getrennt · Laufstatus nicht aktuell.';
      else if(!executionDisplayFresh)note='Anzeige wird synchronisiert · Positionsbild nicht aktuell.';
      else if(!executionLimitsReady)note=executionMotionReady?'Fahrgrenzen sind noch nicht bestätigt · Programmstart gesperrt.':'Steuerung noch nicht fahrbereit · Programmstart gesperrt.';
      else if(!executionSupported)note=reason||'Dieser Adapter unterstützt noch keinen koordinierten Programmlauf.';
      else if(controllerSwitching)note='Adapter wird gewechselt …';
      else if(executionBusy)note='Programmlauf wird vorbereitet …';
      else if(active&&!own)note='Lauf in einem anderen Fenster gestartet · hier nur beobachten.';
      else if(overridePreparing)note='Tempo wird nativ neu geplant · Bestätigung abwarten.';
      else if(execution?.wait_reason==='m0')note='Programmhalt M0 · aktuellen Haltepunkt mit Weiter bestätigen.';
      else if(execution?.status==='waiting_tool')note=`Werkzeugwechsel${execution.pending_tool_number?' auf T'+execution.pending_tool_number:''} · mit Weiter bestätigen.`;
      else if(execution?.run_id&&!matches)note='Lauf verwendet einen anderen eingefrorenen Code-/Werkzeugstand. Mit Lauf anzeigen laden.';
      else note='';
    }
    patchText(byId('program-notice'),note);byId('program-notice').hidden=!note;
    onStatus?.(note?{text:note,warning:Boolean(executionFeedback||executionP4&&(execution?.validation_error||execution?.override_validation_error||execution?.message||execution?.override_error)||active&&!own||execution?.status==='waiting_tool'||execution?.run_id&&!matches)}:null);
  }
  function acceptProgram(snapshot,{details=true}={}) {
    if(!snapshot||typeof snapshot!=='object')return;
    const revision=Number(snapshot.revision);
    if(Number.isFinite(revision)&&revision<executionRevision)return;
    if(Number.isFinite(revision))executionRevision=revision;
    if(snapshot.run_id!==execution?.run_id&&programModel.active(snapshot.status)){executionFollow=true;followedLine=0;}
    execution=details?snapshot:Object.fromEntries(Object.entries(snapshot).filter(([key])=>!codeDetailFields.has(key)));scheduleProgram();
  }
  function scheduleProgram() {
    if(executionFrame)return;
    executionFrame=requestAnimationFrame(()=>{executionFrame=0;renderProgram();});
  }
  function updateState(next,{details=true}={}) {
    programDetailsReady=details;
    if(!next){cancelBrowserPreview();executionOnline=false;executionSessionOwned=false;executionReadNeeded=true;executionReadPending=false;executionOwnerRun=null;executionRevision=-1;executionBusy=false;executionTempoPending=null;executionOperation++;executionConnection++;scheduleProgram();return;}
    const epoch=next.controller?.epoch??null,changed=controllerEpoch!==null&&controllerEpoch!==epoch;
    if(controllerEpoch!==epoch){
      controllerEpoch=epoch;executionConnection++;executionOperation++;executionReadPending=false;executionReadNeeded=true;
      execution=null;executionOwnerRun=null;executionRevision=-1;executionSourceLine=0;executionBusy=false;executionTempoPending=null;executionFeedback='';followedLine=0;
      if(changed){
        generation++;
        if(!documentToolContextExact&&documentToolContext.tool_number)documentToolContext={};programToolNumber=null;toolRevision=null;toolSelectionTouched=false;
        detailOperation++;detailBusy=false;detailDraft=null;codeBusy=false;invalidateCode(!details);codeRevalidationPending=true;
      }
    }
    executionOnline=true;executionP4=next.controller?.runtime==='esp32-p4'&&next.controller.ui_version===12;controllerProgramReason=executionP4?next.controller?.program_reason:null;executionSupported=next.program?.supported===true;
    if(executionP4&&next.can_control===true&&!executionSessionOwned&&programModel.active(next.program?.status))executionReadNeeded=true;
    executionPermissions=executionP4?next.controller.permissions:null;executionSessionOwned=next.can_control===true;
    const rawOutputs=next.ethercat?.do,actuatorsOff=next.controller?.runtime==='esp32-p4'
      ?Number.isInteger(rawOutputs)&&rawOutputs>=0&&rawOutputs<=255&&(rawOutputs&0xfe)===0:rawOutputs===0;
    programCanStart=executionP4?executionPermissions?.program_start?.allowed===true:next.can_control===true&&(next.controller?.id!=='ethercat'||
      (next.hardware_connected===true&&['X','Y','Z'].every(axis=>next.referenced?.[axis]===true)&&actuatorsOff&&next.spindle===false&&next.coolant===false));
    executionMotionReady=executionP4?true:next.controller?.motion_ready!==false;executionLimitsReady=executionP4?true:next.motion_limits_ready!==false&&executionMotionReady;
    executionMotionLocked=!executionP4&&next.controller?.motion_locked===true;
    controllerSwitching=!executionP4&&next.controller?.switching===true;controllerLabel=next.controller?.label??'Adapter';manualBusy=!executionP4&&Boolean(next.busy&&!programModel.active(next.program?.status));
    if(next.program)acceptProgram(next.program,{details});else scheduleProgram();
    const identity=JSON.stringify([executionConnection,execution?.run_id,execution?.document_key]);
    const lostReference=next.controller?.id==='ethercat'&&(next.hardware_connected!==true||['X','Y','Z'].some(axis=>next.referenced?.[axis]!==true)||
      (Object.hasOwn(next,'absolute')&&['X','Y','Z'].some(axis=>!Number.isFinite(next.absolute?.[axis]))));
    executionPositionInvalid=lostReference||(details&&Object.hasOwn(next.program??{},'position')&&next.program.position===null)||
      (!details&&(changed||executionPositionInvalid||(executionDetailIdentity&&executionDetailIdentity!==identity)));
    if(executionPositionInvalid)renderProgramPoint(false);
    revalidateVisibleCode();
    if(details&&!codeBusy&&executionSupported&&executionReadNeeded&&!executionReadPending&&byId('program-start'))readProgram();
  }
  function revalidateVisibleCode() {
    if(!codeRevalidationPending||!programDetailsReady||!executionOnline||currentPage!=='gcode'||document.hidden||codeBusy||detailBusy||executionP4&&executionPermissions?.program_compile?.allowed!==true)return;
    codeRevalidationPending=false;void compile();
  }
  function viewChanged(page) {
    currentPage=page;executionControls();revalidateVisibleCode();
  }
  async function readProgram() {
    executionReadPending=true;executionReadNeeded=false;const connection=executionConnection;
    try {
      const result=await request('program_read',{client_token:clientToken()});
      if(!executionOnline||connection!==executionConnection)return;
      acceptProgram(result.program);
      if(result.program?.run_id===execution?.run_id)executionOwnerRun=result.can_control&&!programReadOnly?result.program?.run_id:null;
      sessionValue('pipnc.program.run',executionOwnerRun);scheduleProgram();
    }catch(error){if(connection===executionConnection)executionReadNeeded=true;}
    finally{if(connection===executionConnection)executionReadPending=false;}
  }
  async function startProgram() {
    if(byId('program-start').disabled)return;
    const current=compilation,source=byId('gcode-source').value,key=compiled.preview.document_key,override=programModel.override(byId('program-override').value,execution?.override_min??100,execution?.override_max??100);
    const operation=++executionOperation,connection=executionConnection,previousRun=execution?.run_id??null;
    executionTempoPending={operation,connection,run:previousRun,percent:override};executionBusy=true;executionFeedback='';executionControls();
    try {
      const result=await request('program_start',{source,...previewToolContext(),document_key:key,client_token:clientToken(),override_percent:override});
      if(operation!==executionOperation||connection!==executionConnection||((execution?.run_id??null)!==previousRun&&execution?.run_id!==result.program?.run_id))return;
      executionOwnerRun=result.can_control?result.program?.run_id:null;
      sessionValue('pipnc.program.run',executionOwnerRun);acceptProgram(result.program);
      if(current===compilation&&byId('gcode-source').value===source&&result.preview_result){compiled=result.preview_result;renderPreview('gcode',compiled);queueBrowserPreview(compiled);}
    }catch(error){if(operation===executionOperation&&connection===executionConnection&&(execution?.run_id??null)===previousRun){executionFeedback=error.message||'Programm konnte nicht gestartet werden.';byId('program-override').value=String(execution?.override_percent??100);}}
    finally{if(executionTempoPending?.operation===operation)executionTempoPending=null;if(operation===executionOperation){executionBusy=false;renderProgram();lineEditorControls();}}
  }
  async function controlProgram(action,extra={}) {
    if(executionP4&&executionPermissions?.[action]?.allowed!==true)return;
    if(action==='program_resume'&&executionMotionLocked)return;
    if(!executionOnline||programReadOnly||executionBusy||!executionOwns()||!programModel.active(execution?.status))return;
    let wait={};
    if(action==='program_resume'&&execution.wait_reason==='m0') {
      if(!Number.isSafeInteger(execution.wait_event_index)||execution.wait_event_index<0||!Number.isSafeInteger(execution.wait_nonce)||execution.wait_nonce<=0){executionFeedback='Programmhalt ist noch nicht eindeutig bestätigt.';executionControls();return;}
      wait={wait_event_index:execution.wait_event_index,wait_nonce:execution.wait_nonce};
    }
    const run=execution.run_id,operation=++executionOperation,connection=executionConnection;
    if(action==='program_override')executionTempoPending={operation,connection,run,percent:extra.override_percent};
    executionBusy=true;executionFeedback='';executionControls();
    try {
      const result=await request(action,{run_id:run,client_token:clientToken(),...extra,...wait});
      if(operation!==executionOperation||connection!==executionConnection||execution?.run_id!==run)return;
      acceptProgram(result.program);
      if(result.can_control===false&&execution?.run_id===run)executionOwnerRun=null;
    }catch(error){if(operation===executionOperation&&connection===executionConnection&&execution?.run_id===run){executionFeedback=error.message||'Programmlauf nicht geändert.';if(action==='program_override')byId('program-override').value=String(execution?.override_percent??100);}}
    finally{if(executionTempoPending?.operation===operation)executionTempoPending=null;if(operation===executionOperation){executionBusy=false;renderProgram();lineEditorControls();}}
  }
  async function park() {
    if(!executionOnline||!executionDisplayFresh||!executionLimitsReady||executionMotionLocked||programReadOnly||controllerSwitching||executionBusy||!(executionP4?executionPermissions?.park?.allowed===true:programCanStart)||manualBusy||programModel.active(execution?.status))return;
    const operation=++executionOperation;executionBusy=true;executionFeedback='';executionControls();
    try {
      const result=await request('program_park',{client_token:clientToken()});
      if(operation!==executionOperation)return;
      if(result.started===false){executionFeedback=machineText(result.message)||'Parkposition bereits erreicht.';return;}
      executionOwnerRun=result.can_control?result.program?.run_id:null;
      sessionValue('pipnc.program.run',executionOwnerRun);acceptProgram(result.program);
    }catch(error){if(operation===executionOperation){executionFeedback=error.message||'Parkfahrt konnte nicht gestartet werden.';throw error;}}
    finally{if(operation===executionOperation){executionBusy=false;renderProgram();lineEditorControls();}}
  }
  async function loadProgram() {
    if(!executionOnline||executionBusy)return;
    const current=compilation,source=byId('gcode-source').value,run=execution?.run_id,operation=++executionOperation,connection=executionConnection;
    executionBusy=true;executionFeedback='';executionControls();
    try {
      const result=await request('program_read',{client_token:clientToken(),include_preview:true});
      if(operation!==executionOperation||connection!==executionConnection)return;
      if(current!==compilation||source!==byId('gcode-source').value||run!==execution?.run_id||run!==result.program?.run_id)throw new Error('Code oder Lauf inzwischen geändert · nicht ersetzt.');
      const preview=result.preview_result;
      if(typeof preview?.source!=='string'||!programModel.matches(preview.preview,result.program))throw new Error('Keine passende gespeicherte Laufvorschau vorhanden.');
      acceptProgram(result.program);executionOwnerRun=result.can_control&&!programReadOnly?run:null;
      demoPending=false;fileImportOperation++;compilation++;codeOrigin='Programmlauf';
      documentToolContextExact=Boolean(preview.compile_context&&typeof preview.compile_context==='object'&&!Array.isArray(preview.compile_context));
      documentToolContext=documentToolContextExact?{...preview.compile_context}:preview.tool?{tool_number:preview.tool.number}:preview.preview.tool_diameter?{preview_tool_diameter:preview.preview.tool_diameter}:{};
      byId('gcode-source').value=preview.source;byId('gcode-source').setSelectionRange(0,0);compiled=preview;
      highlightSource();updateCodeIdentity();renderPreview('gcode',compiled);message('gcode','Eingefrorener Programmstand geladen.');queueBrowserPreview(compiled);
    }catch(error){if(operation===executionOperation)executionFeedback=error.message||'Lauf konnte nicht geladen werden.';}
    finally{if(operation===executionOperation){executionBusy=false;renderProgram();lineEditorControls();}}
  }
  function buildExecutionGeometry(paths,lengths,indices) {
    return window.PipNcPreviewProjection.geometry(paths,lengths,indices);
  }
  function renderProgramPoint(matches) {
    // Native execution.position is measured XYZ minus this job's origin.
    // Never interpolate it or wait for editor scrolling/instruction painting.
    const waitingDetails=!programDetailsReady&&executionOnline&&executionDisplayFresh;
    const retainTransport=executionRetainDisplay&&(!executionOnline||!executionDisplayFresh);
    if(!executionPositionInvalid&&(waitingDetails||retainTransport))return;
    const actual=!executionPositionInvalid&&executionOnline&&executionDisplayFresh&&matches&&execution?.position?.length===3&&execution.position.every(Number.isFinite)?execution.position:null;
    for(const side of ['xy','xz','yz']) {
      const view=executionViews[side];if(!view)continue;
      const projected=actual?view.project(actual):null,point=projected?.every(Number.isFinite)?projected:null;
      view.actualPoint=point;
      if(point){view.dot.setAttribute('cx',point[0]);view.dot.setAttribute('cy',point[1]);}
      view.dot.setAttribute('visibility',point?'visible':'hidden');
    }
  }
  function renderProgram() {
    if(!byId('program-start'))return;
    const matches=executionMatches();
    renderProgramPoint(matches);
    executionControls(matches);
    if(!programDetailsReady||(executionRetainDisplay&&(!executionOnline||!executionDisplayFresh)))return;
    executionDetailIdentity=JSON.stringify([executionConnection,execution?.run_id,execution?.document_key]);
    // Only decorative instruction/editor work is capped at4Hz. A new run,
    // identity, connection or terminal/pause status takes effect immediately.
    const key=JSON.stringify([executionConnection,executionOnline,matches,execution?.run_id,execution?.document_key,execution?.status]);
    const now=performance.now();
    if(key===executionPaintKey&&compiled===executionPaintPreview&&now-executionPaintAt<250)return;
    executionPaintKey=key;executionPaintPreview=compiled;executionPaintAt=now;
    const nextLine=matches?(execution?.source_line??0):0;
    if(nextLine!==executionSourceLine){executionSourceLine=nextLine;if(!followActiveLine(matches))renderGutter(matches);}
    else followActiveLine(matches);
    const p=compiled?.preview,indices=p?.segment_instruction_indices;
    const draw=matches&&p.drawing_available!==false&&(Array.isArray(indices)||ArrayBuffer.isView(indices))&&indices.length===(p.draw_projection?.segmentCount??p.segments.length);
    const ranges=draw?programModel.ranges(indices,execution):null;
    for(const side of ['xy','xz','yz']){
      const view=executionViews[side];if(!view)continue;
      if(!draw){
        if(view.active){view.current.setAttribute('d','');view.svg.classList.remove('execution-active');view.active=false;view.instruction=null;view.terminal=null;}
        continue;
      }
      view.active=true;view.svg.classList.add('execution-active');
      const {start,end,whole,partial}=ranges;
      const geometry=execution?.status==='completed'?null:view.instructions.get(execution.instruction_index);
      if(view.instruction!==execution.instruction_index||view.terminal!==execution.status){
        view.current.setAttribute('d',geometry?.path??'');
        view.instruction=execution.instruction_index;view.terminal=execution.status;
      }
      if(!geometry)continue;
      // The complete feed/rapid paths remain static. Yellow is only the
      // current instruction; it is not a repainted history/coverage claim.
      const point=view.actualPoint;
      let travelled=geometry.cumulative[whole]??0;
      if(start+whole<end){
        const at=start+whole,a=view.starts?[view.starts[at*2],view.starts[at*2+1]]:view.project(p.segments[at].slice(0,3));
        const length=point?Math.hypot(point[0]-a[0],point[1]-a[1]):view.lengths[start+whole]*partial;
        travelled+=Math.min(view.lengths[start+whole],Math.max(0,length));
      }
      const total=geometry.cumulative.at(-1)||0,amount=total?Math.max(0,Math.min(1,travelled/total)):0;
      view.current.setAttribute('stroke-dasharray',`${amount} 1`);
    }
  }

  const numeric=id=>{
    const raw=byId(id).value.trim();
    const value=raw===''?NaN:Number(raw.replace(',','.'));
    if(!Number.isFinite(value))throw new Error('Bitte alle Maße und Vorschübe als Zahlen eingeben.');
    return value;
  };
  const message=(prefix,text,error=false)=>{
    const node=byId(prefix+'-notice');node.textContent=text;node.classList.toggle('program-error',error);
  };
  function clearPreview(prefix) {
    byId(prefix+'-preview').querySelectorAll('.program-preview').forEach(node=>node.replaceChildren());
    byId(prefix+'-summary').textContent='';
    byId(prefix+'-runtime').replaceChildren();
    if(prefix==='gcode'){selectionPaths.clear();selectionMoves.clear();lineBlocks.clear();for(const side of ['xy','xz','yz']){projectedSegments[side].length=0;selectedPaths[side]=null;executionViews[side]=null;}executionControls();}
  }
  function invalidateCycle() {
    generation++;message('cycle','');scheduleSketch();
  }
  function sketchRecipe() {
    return {shape:{length:numeric('cycle-length'),width:numeric('cycle-width'),corner_radius:numeric('cycle-radius'),angle:numeric('cycle-angle')},
      repeat:{count_x:numeric('cycle-nx'),count_y:numeric('cycle-ny'),delta_x:numeric('cycle-dx'),delta_y:numeric('cycle-dy')}};
  }
  function scheduleSketch() {
    if(sketchFrame)return;
    sketchFrame=requestAnimationFrame(()=>{sketchFrame=0;renderSketch();});
  }
  function renderSketch() {
    const output=byId('cycle-sketch');
    try {
      const sketch=window.PipNcGenerator.sketch(sketchRecipe()),{shape,centres,bounds}=sketch;
      const width=320,height=160,pad=18,span=bounds.high.map((n,i)=>n-bounds.low[i]);
      const scale=Math.min((width-pad*2)/Math.max(span[0],1),(height-pad*2)/Math.max(span[1],1));
      const tool=Number(byId('cycle-tool').value.replace(',','.'));
      const rim=modes.mode==='contour'&&Number.isFinite(tool)&&tool>0&&tool<Math.min(shape.length,shape.width)&&tool/2<=shape.corner_radius?tool:0;
      const project=p=>[width/2+(p[0]-(bounds.low[0]+bounds.high[0])/2)*scale,height/2-(p[1]-(bounds.low[1]+bounds.high[1])/2)*scale];
      const svg=document.createElementNS('http://www.w3.org/2000/svg','svg');
      svg.setAttribute('viewBox',`0 0 ${width} ${height}`);svg.setAttribute('role','img');svg.setAttribute('aria-label','Kontur');
      for(const [index,centre] of centres.entries()){
        const [x,y]=project(centre),group=document.createElementNS(svg.namespaceURI,'g'),rect=document.createElementNS(svg.namespaceURI,'rect');
        group.setAttribute('transform',`translate(${x} ${y}) rotate(${-shape.angle}) scale(${scale})`);
        rect.setAttribute('x',String((-shape.length+rim)/2));rect.setAttribute('y',String((-shape.width+rim)/2));
        rect.setAttribute('width',String(shape.length-rim));rect.setAttribute('height',String(shape.width-rim));rect.setAttribute('rx',String(shape.corner_radius-rim/2));
        rect.setAttribute('class',modes.mode==='clear'?'cycle-area':'cycle-rim');if(rim)rect.setAttribute('stroke-width',String(rim*scale));
        group.append(rect);svg.append(group);
        if(centres.length>1){
          const label=document.createElementNS(svg.namespaceURI,'text');label.setAttribute('x',String(x));label.setAttribute('y',String(y));
          label.setAttribute('text-anchor','middle');label.setAttribute('dominant-baseline','central');label.textContent=String(index+1);svg.append(label);
        }
      }
      output.replaceChildren(svg);
    }catch(error){output.replaceChildren();}
  }
  function invalidateCode(retainPreview=false) {
    cancelBrowserPreview();
    demoPending=false;compilation++;compiled=null;if(retainPreview!==true)clearPreview('gcode');updateCodeIdentity();
    highlightSource();updateCodeSelection();
    message('gcode','Text geändert · Vorschau neu prüfen.');
  }
  function canLoadFile() {
    return !executionLocksCode()&&!detailBusy&&!detailDraft?.dirty&&!detailDraft?.stale;
  }
  function adoptFile({name,source}) {
    if(executionLocksCode())throw Error('Laufenden Code nicht ersetzen.');
    if(!canLoadFile())throw Error('Codeänderung zuerst übernehmen oder verwerfen.');
    if(typeof source!=='string'||new TextEncoder().encode(source).byteLength>524288)throw Error('Datei überschreitet 512 KiB.');
    codeOrigin=typeof name==='string'&&name?name:'Geöffnetes Programm';
    const selected=window.PipNcTools?.selection();documentToolContext=selected?{tool_number:selected.number}:{};documentToolContextExact=false;
    byId('gcode-source').value=source;codeRevalidationPending=false;invalidateCode();message('gcode',`${codeOrigin} geöffnet · Bahn prüfen.`);
  }
  function loadFile(file) {
    adoptFile(file);fileImportOperation++;
  }
  function busy(prefix,value) {
    byId(prefix==='cycle'?'cycle-generate':'gcode-compile').disabled=value;
    if(prefix==='cycle'){cycleBusy=value;executionControls();}
    if(prefix==='gcode'){codeBusy=value;lineEditorControls();executionControls();}
  }
  function syncHighlightScroll(matches=executionMatches()) {
    const editor=byId('gcode-source'),highlight=byId('gcode-highlight'),code=byId('gcode-highlight-code');
    // Native scrollbars reduce the textarea's client area. Clip to that same
    // area and translate by its actual offset; a separate PRE scroll range
    // could otherwise clamp early at the right/bottom edge.
    const style=getComputedStyle(editor);
    const horizontalBorders=parseFloat(style.borderLeftWidth)+parseFloat(style.borderRightWidth);
    const verticalBorders=parseFloat(style.borderTopWidth)+parseFloat(style.borderBottomWidth);
    highlight.style.width=`${editor.clientWidth+horizontalBorders}px`;
    highlight.style.height=`${editor.clientHeight+verticalBorders}px`;
    code.style.transform=`translate(${-editor.scrollLeft}px,${-editor.scrollTop}px)`;
    renderGutter(matches);
  }
  function followActiveLine(matches=executionMatches()) {
    const editor=byId('gcode-source');
    if(!executionFollow||!matches||!programModel.active(execution?.status)||!executionSourceLine||document.hidden||!editor?.clientHeight)return false;
    if(followedLine===executionSourceLine)return false;
    const offset=lineStarts[executionSourceLine-1];if(offset===undefined)return false;
    // Use the same displayed rows as the gutter; a parser source line may
    // lie inside a row containing another supported line separator.
    let lo=0,hi=displayRows.length;
    while(lo+1<hi){const mid=(lo+hi)>>1;if(displayRows[mid].start<=offset)lo=mid;else hi=mid;}
    const style=getComputedStyle(editor),height=parseFloat(style.lineHeight),padding=parseFloat(style.paddingTop);
    const target=Math.max(0,Math.min(editor.scrollHeight-editor.clientHeight,padding+(lo+.5)*height-editor.clientHeight/2));
    followedLine=executionSourceLine;
    if(Math.abs(editor.scrollTop-target)<1)return false;
    editor.scrollTop=target;expectedEditorScroll=editor.scrollTop;lastEditorScroll=editor.scrollTop;
    // No focus/selection changes and no page scrolling; both overlays remain
    // aligned immediately, without queued smooth-scroll animations at high speed.
    syncHighlightScroll(matches);return true;
  }
  function pauseFollowing() {
    if(executionFollow&&executionMatches()&&programModel.active(execution?.status)&&!document.hidden&&byId('gcode-source')?.clientHeight){
      executionFollow=false;byId('program-follow').checked=false;
    }
  }
  function editorScrolled() {
    const editor=byId('gcode-source'),top=editor.scrollTop;
    if(expectedEditorScroll!==null&&Math.abs(top-expectedEditorScroll)<1)expectedEditorScroll=null;
    else if(Math.abs(top-lastEditorScroll)>1)pauseFollowing();
    lastEditorScroll=top;syncHighlightScroll();
  }
  const lineBoundary=/\r\n|[\n\r\v\f\x1c-\x1e\x85\u2028\u2029]/g;
  function indexSource(source) {
    lineStarts=[0];displayRows=[];
    if(source.length>524288)return;
    for(const match of source.matchAll(lineBoundary))lineStarts.push(match.index+match[0].length);
    let start=0;
    for(const raw of source.split('\n')){
      displayRows.push({start,text:raw,line:lineAt(start)});start+=raw.length+1;
    }
  }
  function lineAt(position) {
    let low=0,high=lineStarts.length;
    while(low+1<high){const mid=(low+high)>>1;if(lineStarts[mid]<=position)low=mid;else high=mid;}
    return low+1;
  }
  const commandInfo={
    G0:['rapid','Eilgang'],G1:['line','Gerade'],G2:['cw','Kreis im Uhrzeigersinn'],G3:['ccw','Kreis gegen Uhrzeigersinn'],
    G4:['dwell','Verweilzeit'],G17:['mode','Kreisebene X/Y'],G18:['mode','Kreisebene Z/X'],G19:['mode','Kreisebene Y/Z'],G20:['units','Maße in Zoll'],G21:['units','Maße in Millimeter'],
    G40:['offset','Radiuskorrektur aus'],G41:['offset','Radiuskorrektur links der Kontur'],G42:['offset','Radiuskorrektur rechts der Kontur'],G52:['offset','Lokaler XYZ-Versatz'],G61:['mode','Exakter Halt an Satzgrenzen'],G64:['mode','Satzübergänge mit P-Konturtoleranz'],G90:['mode','Absolute Koordinaten'],G91:['mode','Relative Koordinaten'],
    'G91.1':['mode','Kreismitte I/J/K relativ zum Start'],G94:['mode','Vorschub pro Minute'],
    M0:['halt','Programmhalt · mit Weiter bestätigen'],M2:['end','Programmende · Spindel und Kühlung aus'],M30:['end','Programmende · Spindel und Kühlung aus'],
    M6:['tool','Manueller Werkzeugwechsel im Programm'],M3:['spindle','Spindel ein'],M5:['spindle','Spindel aus'],M8:['coolant','Kühlung ein'],M9:['coolant','Kühlung aus'],
    M98:['call','Unterprogramm aufrufen'],M99:['return','Aus Unterprogramm zurückkehren']
  };
  // Decorative explanations only; compiled instructions remain authoritative
  // for inherited motion, repeated calls and highlighted geometry.
  function rowCommands(raw) {
    let clean='',depth=0;
    for(const char of raw){
      if(char==='('){depth++;continue;}if(char===')'){depth=Math.max(0,depth-1);continue;}
      if(!depth&&char===';')break;if(!depth)clean+=char;
    }
    return [...clean.matchAll(/([gGmM])\s*([+-]?(?:\d+(?:\.\d*)?|\.\d+))/g)]
      .map(match=>match[1].toUpperCase()+Number(match[2]));
  }
  function instructionInfo(block) {
    if(block.type==='line')return block.rapid?commandInfo.G0:commandInfo.G1;
    if(block.type==='arc')return block.rapid?commandInfo.G0:block.clockwise?commandInfo.G2:commandInfo.G3;
    if(block.type==='dwell')return commandInfo.G4;
    if(block.type==='program_stop')return commandInfo.M0;
    if(block.type==='spindle')return commandInfo[block.enabled?'M3':'M5'];
    if(block.type==='tool_select')return ['tool',`Werkzeug T${block.tool_number} vorwählen`];
    if(block.type==='tool_change')return ['tool',`Werkzeugwechsel auf T${block.tool_number}`];
    if(block.type==='compensation')return commandInfo['G'+block.mode]??['offset','Radiuskorrektur'];
    if(block.type==='coolant')return commandInfo[block.enabled?'M8':'M9'];
    return ['unknown','Anweisung'];
  }
  const glyphs={
    halt:'<path d="M7 4h3v16H7ZM14 4h3v16h-3Z"/>',
    rapid:'<path d="M3 12h17m-6-6 6 6-6 6M4 6l6 6-6 6"/>',
    line:'<path d="M4 19 20 5M12 5h8v8"/>',
    cw:'<path d="M19 8a8 8 0 1 0 1 8M14 8h6V2"/>',
    ccw:'<path d="M5 8a8 8 0 1 1-1 8M10 8H4V2"/>',
    dwell:'<path d="M8 4v16M16 4v16"/>',
    units:'<path d="M3 7h18v10H3zM7 7v5m5-5v7m5-7v5"/>',
    mode:'<path d="M12 3v18M3 12h18M8 7l4-4 4 4M17 8l4 4-4 4"/>',
    offset:'<path d="M3 12h18M12 3v18"/><circle cx="12" cy="12" r="5"/>',
    call:'<path d="M3 4h10v13m-4-4 4 4 4-4M5 21h16V9h-4"/>',
    return:'<path d="M20 6v8H5m5-5-5 5 5 5"/>',
    spindle:'<path d="M6 3h12v7l-4 5h-4l-4-5zM12 15v6"/>',
    coolant:'<path d="M12 3c-2 4-7 8-7 12a7 7 0 0 0 14 0c0-4-5-8-7-12z"/>',
    end:'<path d="M5 5h14v14H5z"/>',
    tool:'<path d="M7 3h10v8l-5 5-5-5zM12 16v5M4 7H2m20 0h-2"/>',
    unknown:'<path d="M8 7a4 4 0 1 1 6 4c-2 1-2 2-2 4M12 19v1"/>'
  };
  function symbol(kind) {
    const svg=document.createElementNS('http://www.w3.org/2000/svg','svg');
    svg.setAttribute('viewBox','0 0 24 24');svg.setAttribute('aria-hidden','true');
    svg.innerHTML=glyphs[kind]??glyphs.unknown;return svg;
  }
  function lineInfo(row) {
    const blocks=lineBlocks.get(row.line)??[],commands=rowCommands(row.text);
    const kinds=blocks.map(instructionInfo),explicit=commands.map(c=>commandInfo[c]).filter(Boolean);
    const motion=info=>['rapid','line','cw','ccw','dwell'].includes(info[0]);
    const primary=explicit.find(info=>['end','call','return','offset'].includes(info[0]))??kinds.find(motion)??explicit.find(motion)??kinds[0]??explicit[0];
    const inherited=kinds.some(motion)&&!explicit.some(motion);
    const inheritedCodes=[...new Set(kinds.filter(motion).map(i=>({rapid:'G0',line:'G1',cw:'G2',ccw:'G3',dwell:'G4'})[i[0]]))];
    const descriptions=[...new Set([...commands.map(c=>commandInfo[c]?.[1]??`${c} · nicht unterstützt`),...(primary?.[0]==='end'?[]:kinds.map(i=>i[1]))])];
    return {kind:primary?.[0],description:descriptions.join(' · ')+(inherited?` (${inheritedCodes.join('/')} übernommen)`:''),blocks};
  }
  function renderGutter(matches=executionMatches()) {
    const editor=byId('gcode-source'),gutter=byId('gcode-gutter');if(!editor||!gutter)return;
    const style=getComputedStyle(editor),lineHeight=parseFloat(style.lineHeight),padding=parseFloat(style.paddingTop)+1;
    const first=Math.max(0,Math.floor((editor.scrollTop-padding)/lineHeight)-1);
    const count=Math.ceil(editor.clientHeight/lineHeight)+3,fragment=document.createDocumentFragment();
    const start=lineAt(editor.selectionStart),end=lineAt(Math.max(editor.selectionStart,editor.selectionEnd-1));
    for(let i=first;i<Math.min(displayRows.length,first+count);i++){
      const row=displayRows[i],info=lineInfo(row),node=document.createElement('div');node.className='gcode-gutter-row';
      node.style.top=`${padding+i*lineHeight-editor.scrollTop}px`;node.style.height=`${lineHeight}px`;
      const last=lineAt(row.start+row.text.length);node.classList.toggle('current',row.line<=end&&last>=start);node.classList.toggle('program-current',Boolean(matches&&executionSourceLine&&row.line<=executionSourceLine&&last>=executionSourceLine));
      const number=document.createElement('span');number.textContent=row.line;node.append(number);
      if(info.kind){node.append(symbol(info.kind));node.title=info.description;}
      fragment.append(node);
    }
    gutter.replaceChildren(fragment);
  }
  function selectionChanged() {
    if(selectionFrame)return;
    selectionFrame=requestAnimationFrame(()=>{selectionFrame=0;updateCodeSelection();});
  }
  function updateCodeSelection() {
    const editor=byId('gcode-source');if(!editor)return;
    const first=lineAt(editor.selectionStart),last=lineAt(Math.max(editor.selectionStart,editor.selectionEnd-1));
    const selected=new Set(),moves=new Set();
    for(const [line,indices] of selectionPaths)if(line>=first&&line<=last)for(const index of indices)selected.add(index);
    for(const [line,indices] of selectionMoves)if(line>=first&&line<=last)for(const index of indices)moves.add(index);
    for(const side of ['xy','xz','yz'])if(selectedPaths[side]){
      selectedPaths[side].setAttribute('d',[...selected].map(i=>projectedSegments[side][i]).join(''));
      selectedPaths[side].dataset.segmentCount=String(selected.size);
    }
    const raw=editor.value.slice(lineStarts[first-1]??0,Math.min(lineStarts[first]??editor.value.length,(lineStarts[first-1]??0)+4096));
    const info=lineInfo({line:first,text:raw});
    const hint=byId('gcode-line-hint');hint.replaceChildren();
    if(info.kind)hint.append(symbol(info.kind));
    const text=document.createElement('span'),parts=[first===last?`Zeile ${first}`:`Zeilen ${first}–${last}`];
    if(first===last&&info.description)parts.push(info.description);
    if(compiled){
      const feeds=[...new Set(info.blocks.filter(b=>b.feed!=null).map(b=>b.feed))];
      if(first===last&&feeds.length===1)parts.push(`Vorschub ${hintNumber(feeds[0])} mm/min`);
      const waits=[...new Set(info.blocks.filter(b=>b.type==='dwell').map(b=>b.seconds))];
      if(first===last&&waits.length===1)parts.push(`${hintNumber(waits[0])} s`);
      const corrections=info.blocks.filter(b=>b.type==='compensation'&&b.mode!==40);
      if(first===last&&corrections.length===1){
        const correction=corrections[0];parts.push(`R ${hintNumber(correction.radius)} mm${correction.tool_number?' · D'+correction.tool_number:''}`);
      }
      parts.push(compiled.preview.drawing_available===false?'Keine Bahnzeichnung vorhanden':moves.size?`${moves.size} Bewegung${moves.size===1?'':'en'} markiert`:info.kind==='call'&&!compiled.preview.call_source_mapping?'Aufrufzuordnung benötigt einen aktuellen Server':'Keine Bewegung in dieser Auswahl');
    }else parts.push('Bahn noch nicht geprüft');
    text.textContent=parts.join(' · ');hint.append(text);renderGutter();refreshLineEditor();
  }
  function selectedSourceLine() {
    const editor=byId('gcode-source'),source=editor.value;
    const first=lineAt(editor.selectionStart),last=lineAt(Math.max(editor.selectionStart,editor.selectionEnd-1));
    const start=lineStarts[first-1]??0;
    const raw=source.slice(start,lineStarts[first]??source.length).replace(/(?:\r\n|[\n\r\v\f\x1c-\x1e\x85\u2028\u2029])$/,'');
    return {source,line:first,last,start,end:start+raw.length,raw};
  }
  function lineEditorControls() {
    const apply=byId('gcode-line-apply'),discard=byId('gcode-line-discard'),feedback=byId('gcode-line-feedback');
    if(!apply)return;
    const draft=detailDraft;
    if(!draft){apply.disabled=true;discard.disabled=true;return;}
    draft.stale=draft.source!==byId('gcode-source').value;
    let error='';
    try{byId('gcode-line-candidate').textContent=window.PipNcLineEditorModel.patch(draft.raw,draft.values,draft.kind);}
    catch(problem){error=problem.message;byId('gcode-line-candidate').textContent=draft.raw;}
    apply.disabled=executionLocksCode()||codeBusy||detailBusy||!draft.dirty||draft.stale||!draft.model.editable||Boolean(error);
    discard.disabled=!detailBusy&&!draft.dirty&&!draft.stale;
    byId('gcode-line-fields').disabled=detailBusy||executionLocksCode();
    const summary=byId('gcode-line-summary');summary.textContent=`Zeile ${draft.line} bearbeiten${draft.dirty?' · ungespeichert':''}`;
    summary.classList.toggle('dirty',draft.dirty||draft.stale);
    feedback.classList.toggle('program-error',Boolean(error||draft.error||draft.stale));
    feedback.textContent=detailBusy?'Prüfe geänderte Zeile …':draft.stale?'Der Code wurde geändert. Werte verwerfen und die Zeile neu auswählen.':error||draft.error||(codeBusy?'Prüfe Werkzeugbahn …':!draft.model.editable?draft.model.error:draft.dirty?'Werte geändert · noch nicht übernommen.':'Werte wie im Code. Leere Felder sind nicht gesetzt.');
  }
  function refreshLineEditor(force=false) {
    if(!byId('gcode-line-fields'))return;
    const selected=selectedSourceLine(),kind=lineInfo({line:selected.line,text:selected.raw}).kind;
    if(detailDraft&&(detailDraft.dirty||detailBusy)&&!force){lineEditorControls();return;}
    if(detailBusy)return;
    if(!force&&detailDraft&&detailDraft.source===selected.source&&detailDraft.line===selected.line&&detailDraft.last===selected.last&&detailDraft.kind===kind)return;
    const fields=byId('gcode-line-fields');fields.replaceChildren();
    byId('gcode-line-candidate').textContent='';
    if(selected.line!==selected.last){
      detailDraft=null;byId('gcode-line-summary').textContent='Zeile bearbeiten';
      byId('gcode-line-summary').classList.remove('dirty');
      byId('gcode-line-title').textContent='Eine einzelne Codezeile auswählen.';
      byId('gcode-line-feedback').textContent='Die Bahnmarkierung kann weiterhin mehrere Zeilen umfassen.';
      byId('gcode-line-feedback').classList.remove('program-error');lineEditorControls();return;
    }
    const model=window.PipNcLineEditorModel.inspect(selected.raw,kind);
    detailDraft={...selected,kind,model,values:Object.fromEntries(model.fields.map(field=>[field.letter,field.value])),dirty:false,stale:false,error:''};
    const description=lineInfo({line:selected.line,text:selected.raw}).description;
    byId('gcode-line-title').textContent=`Zeile ${selected.line}${description?' · '+description:''}`;
    for(const field of model.fields){
      const label=document.createElement('label');label.textContent=field.label;
      const input=document.createElement('input');input.type='text';input.inputMode='decimal';input.autocomplete='off';input.spellcheck=false;
      input.id='gcode-param-'+field.letter;input.dataset.parameter=field.letter;input.value=field.value;input.placeholder='nicht gesetzt';
      input.setAttribute('aria-label',field.label);label.append(input);fields.append(label);
    }
    lineEditorControls();
  }
  function editLineParameter(event) {
    const letter=event.target.dataset.parameter;if(!letter||!detailDraft||detailBusy)return;
    detailDraft.values[letter]=event.target.value;detailDraft.error='';
    detailDraft.dirty=detailDraft.model.fields.some(field=>detailDraft.values[field.letter]!==field.value);
    for(const input of byId('gcode-line-fields').querySelectorAll('input')){
      const field=detailDraft.model.fields.find(field=>field.letter===input.dataset.parameter);
      input.classList.toggle('dirty',input.value!==field.value);
    }
    lineEditorControls();
  }
  function discardLineEdits() {
    if(detailBusy){detailOperation++;compilation++;detailBusy=false;busy('gcode',false);}
    detailDraft=null;refreshLineEditor(true);
  }
  async function applyLineEdits(event) {
    event.preventDefault();const draft=detailDraft;
    if(!draft||detailBusy||codeBusy||executionLocksCode()||!draft.dirty)return;
    const editor=byId('gcode-source');
    if(editor.value!==draft.source){lineEditorControls();return;}
    let raw,candidate;
    try{
      raw=window.PipNcLineEditorModel.patch(draft.raw,draft.values,draft.kind);
      candidate=draft.source.slice(0,draft.start)+raw+draft.source.slice(draft.end);
    }catch(error){draft.error=error.message;lineEditorControls();return;}
    cancelBrowserPreview();const operation=++detailOperation,current=++compilation;detailBusy=true;busy('gcode',true);lineEditorControls();
    let applied=false;
    try{
      const result=await request('program_compile',{source:candidate,...previewToolContext()});
      if(operation!==detailOperation||current!==compilation||editor.value!==draft.source)return;
      // Preserve the user's current selection even if they moved to another
      // row during validation; only the original draft row is changed.
      const shift=raw.length-draft.raw.length;
      const translate=position=>position<=draft.start?position:position>=draft.end?position+shift:draft.start+Math.min(position-draft.start,raw.length);
      const selection=[translate(editor.selectionStart),translate(editor.selectionEnd)];
      editor.value=candidate;editor.setSelectionRange(...selection);compiled=result;detailDraft=null;updateCodeIdentity();
      highlightSource();renderPreview('gcode',result);applied=true;
      message('gcode','Werte übernommen · Geometrie geprüft · noch kein Maschinenlauf.');queueBrowserPreview(compiled);
    }catch(error){
      if(operation===detailOperation&&current===compilation&&editor.value===draft.source){
        draft.error=`${error.message||'Prüfung fehlgeschlagen.'} Code unverändert.`;
        message('gcode',draft.error,true);
      }
    }finally{
      if(operation===detailOperation){
        detailBusy=false;busy('gcode',false);
        if(applied){refreshLineEditor(true);byId('gcode-line-feedback').textContent='Werte übernommen und Geometrie geprüft.';}
        else lineEditorControls();
      }
    }
  }
  function highlightSource() {
    const editor=byId('gcode-source'),wrapper=byId('gcode-editor'),code=byId('gcode-highlight-code');
    const source=editor.value;
    indexSource(source);
    // Long pasted programs remain native/plain text, rather than creating an
    // unbounded token DOM. Highlighting never changes the editable source.
    if(source.length>131072||new TextEncoder().encode(source).byteLength>131072){wrapper.classList.remove('has-highlighting');code.replaceChildren();syncHighlightScroll();return;}
    const fragment=document.createDocumentFragment(),gword=/[gG][\t ]*[+-]?(?:\d+(?:\.\d*)?|\.\d+)/y;
    const lineBreak=/[\n\r\v\f\x1c-\x1e\x85\u2028\u2029]/;
    let i=0,plain=0,tokens=0;
    const token=(end,kind)=>{
      if(i>plain)fragment.append(document.createTextNode(source.slice(plain,i)));
      const span=document.createElement('span');span.className='gcode-token-'+kind;
      span.textContent=source.slice(i,end);fragment.append(span);i=end;plain=i;tokens++;
    };
    while(i<source.length){
      if(source[i]===';'){
        let end=i+1;while(end<source.length&&!lineBreak.test(source[end]))end++;
        token(end,'comment');
      }else if(source[i]==='('){
        let end=i+1,depth=1;
        while(end<source.length&&depth){if(source[end]==='(')depth++;else if(source[end]===')')depth--;end++;}
        token(end,'comment');
      }else if(source[i]==='G'||source[i]==='g'){
        gword.lastIndex=i;const match=gword.exec(source);
        if(match)token(gword.lastIndex,'g');else i++;
      }else i++;
      if(tokens>2000){wrapper.classList.remove('has-highlighting');code.replaceChildren();syncHighlightScroll();return;}
    }
    if(plain<source.length)fragment.append(document.createTextNode(source.slice(plain)));
    code.replaceChildren(fragment);wrapper.classList.add('has-highlighting');syncHighlightScroll();
  }
  const hintNumber=value=>Number(value).toFixed(3).replace(/\.?0+$/,'');
  function renderRuntime(prefix,estimate,compact=false) {
    const model=compact&&estimate==null?{
      label:'Fahrzeit',value:'offen',breakdown:[],notes:['Gesamtzeit noch nicht vollständig berechnet.'],tooltip:'',incomplete:true
    }:window.PipNcRuntime.describe(estimate),output=byId(prefix+'-runtime');
    output.replaceChildren();output.title=model.tooltip;
    const row=document.createElement('span');row.className='program-runtime-main';
    const label=document.createElement('span');label.textContent=model.label;
    const value=document.createElement('strong');value.textContent=model.value;
    row.append(label,value);output.append(row);
    const detail=document.createElement('small');
    detail.textContent=[...model.breakdown,model.assumptions].filter(Boolean).join(' · ');output.append(detail);
    if(model.notes.length){const note=document.createElement('small');note.className='program-runtime-note';note.textContent=model.notes.join(' · ');output.append(note);}
  }
  function renderPreview(prefix,result) {
    const p=result.preview,q=p.draw_projection??window.PipNcPreviewProjection.prepare(p,byId(prefix+'-show-width')?.checked);
    renderRuntime(prefix,p.duration_estimate,p.drawing_available===false||p.drawing_browser===true);
    byId(prefix+'-show-width').disabled=!q.drawing;
    byId(prefix+'-width-note').textContent=q.drawing?(q.diameters.length?q.diameters.map(d=>'Ø '+hintNumber(d)+' mm').join(' / '):'Werkzeugdurchmesser fehlt')+(q.diameters.length&&q.unknownWidth?' · teils unbekannt':''):'Keine Bahnzeichnung vorhanden';
    byId(prefix+'-preview').style.gridTemplateColumns=`${q.widths.xy}fr ${q.widths.yz}fr`;
    if(prefix==='gcode'){selectionPaths=q.selectionPaths;selectionMoves=q.selectionMoves;lineBlocks=q.lineBlocks;}
    for(const side of ['xy','xz','yz']){
      const v=q.views[side],{a,b,width,height,scale,low,high}=v,pad=24;
      byId(prefix+'-preview-'+side).style.setProperty('--view-ratio',`${width}/${height}`);
      const project=point=>[width/2+(point[a]-(low[a]+high[a])/2)*scale,height/2-(point[b]-(low[b]+high[b])/2)*scale];
      const svg=document.createElementNS('http://www.w3.org/2000/svg','svg');
      svg.setAttribute('viewBox',`0 0 ${width} ${height}`);svg.setAttribute('role','img');
      svg.setAttribute('aria-label',`${q.drawing?'Werkzeugbahn':'Istposition · keine Bahnzeichnung'} ${{xy:'Draufsicht X/Y',xz:'Seitenansicht X/Z',yz:'Seitenansicht Y/Z'}[side]}, Werkstückkoordinaten`);
      // Numeric display paths prepared from the same validated compiler result.
      svg.innerHTML=`<path class="preview-origin" d="M${v.origin[0]-6},${v.origin[1]}h12M${v.origin[0]},${v.origin[1]-6}v12"/><path class="preview-rapid" d="${v.rapid}"/><path class="preview-feed" d="${v.feed}"/><circle class="preview-start" cx="${v.start[0]}" cy="${v.start[1]}" r="3"><title>Vorschau-Start 0 / 0 / 0</title></circle><text x="${width-pad}" y="${height-8}" text-anchor="end">${'XYZ'[a]}</text><text x="8" y="${pad}">${'XYZ'[b]}</text>`;
      for(const cut of v.areas){const area=document.createElementNS('http://www.w3.org/2000/svg','path');area.classList.add('preview-sweep');area.setAttribute('d',cut.path);area.setAttribute('stroke-width',String(cut.width));area.dataset.diameter=String(cut.diameter);svg.prepend(area);}
      byId(prefix+'-preview-'+side).replaceChildren(svg);
      if(prefix==='gcode'){
        projectedSegments[side]=v.paths;
        const makePath=name=>{const node=document.createElementNS('http://www.w3.org/2000/svg','path');node.classList.add(name);svg.append(node);return node;};
        const current=makePath('execution-current');current.setAttribute('pathLength','1');
        const selected=makePath('preview-selection');selectedPaths[side]=selected;
        const dot=document.createElementNS('http://www.w3.org/2000/svg','circle');dot.classList.add('execution-tool');dot.setAttribute('r','3.5');dot.setAttribute('visibility','hidden');svg.append(dot);
        executionViews[side]={svg,project,current,dot,lengths:v.lengths,starts:v.starts,instructions:v.instructions,active:false,instruction:null,terminal:null};
      }
    }
    if(prefix==='gcode'){executionPaintPreview=null;updateCodeSelection();renderProgram();}
    const extent=['X','Y','Z'].map((axis,i)=>`${axis} ${q.low[i].toFixed(2)} … ${q.high[i].toFixed(2)}`).join('  ·  ');
    byId(prefix+'-summary').textContent=`${q.drawing?(prefix==='gcode'?'Gesamtbahn · ':''):'Geometrie geprüft · keine Bahnzeichnung\n'}${p.move_count} Fahrblöcke · ${p.length_mm.toFixed(1)} mm Bahn\n${extent} mm${q.showWidth?' · mit Fräsbreite X/Y':''}${q.simplified?'\n'+(window.PipNcStatusText?.message(q.drawingMessage)||'Vereinfachte Darstellung · G-Code-Bahnen unverändert'):''}`;
  }
  function previewMarkup(prefix) {
    return `<output id="${prefix}-runtime" class="program-runtime" aria-label="Geschätzte Programmlaufzeit"></output><div class="preview-width-controls"><label><input id="${prefix}-show-width" type="checkbox">Fräsbreite X/Y</label><small id="${prefix}-width-note">Werkzeugdurchmesser fehlt</small><small>Werkstückoberfläche Z0</small></div><div id="${prefix}-preview" class="preview-projections"><figure class="preview-projection"><figcaption>X / Y</figcaption><div id="${prefix}-preview-xy" class="program-preview"></div></figure><figure class="preview-projection preview-side"><figcaption>X / Z</figcaption><div id="${prefix}-preview-xz" class="program-preview"></div></figure><figure class="preview-projection preview-side"><figcaption>Y / Z</figcaption><div id="${prefix}-preview-yz" class="program-preview"></div></figure></div><div class="preview-legend" aria-label="Bahnfarben"><span class="legend-feed">Vorschub</span><span class="legend-rapid">Eilgang</span></div><output id="${prefix}-summary" class="program-summary"></output>`;
  }
  function init(options) {
    request=options.request;onNavigate=options.onNavigate;onStatus=options.onStatus;
    if(!byId('programs-view')||!byId('gcode-view')||byId('cycle-generate'))return;
    mountProgramControls();
    byId('programs-view').classList.add('program-page');
    byId('gcode-view').classList.add('program-page');
    byId('programs-view').innerHTML=`<div class="cycle-layout"><form id="cycle-form" class="cycle-fields">
      <section>${head('Form')}<div class="program-presets"><button type="button" data-preset="circle">Kreis</button><button type="button" data-preset="rectangle">Rechteck</button></div><div class="program-fields">${field('cycle-length','Länge · mm',20)}${field('cycle-width','Breite · mm',20)}${field('cycle-radius','Eckenradius · mm',10)}${field('cycle-angle','Winkel · °',0)}</div></section>
      <section>${head('Bearbeitung')}<div class="program-mode" role="group" aria-label="Bearbeitungsart"><button type="button" data-cut-mode="clear" class="selected" aria-pressed="true">Ausräumen</button><button type="button" data-cut-mode="contour" aria-pressed="false">Innenkontur</button></div><div class="program-fields"><label>Werkzeug<select id="cycle-tool-choice" aria-label="Werkzeug für Programm"><option value="">Manuell</option></select></label>${field('cycle-tool','Wirksamer Ø · mm',4)}${field('cycle-depth','Tiefe · mm',5)}${field('cycle-stepdown','Zustellung Z · mm',1)}${field('cycle-stepover','Seitlich · mm',1)}${field('cycle-feed','Vorschub · mm/min',300)}${field('cycle-entry','Eintauchen · mm/min',80)}${field('cycle-safe','Freifahrhöhe Z · mm',5)}</div></section>
      <section>${head('Wiederholung')}<div class="program-fields">${field('cycle-nx','Anzahl X',1,'1','min="1" max="100"')}${field('cycle-ny','Anzahl Y',1,'1','min="1" max="100"')}${field('cycle-dx','Abstand X · mm',30)}${field('cycle-dy','Abstand Y · mm',30)}</div><figure class="cycle-contour"><figcaption>Kontur</figcaption><div id="cycle-sketch"></div></figure></section>
      <div class="cycle-actions"><button id="cycle-generate" type="submit">G-Code erzeugen</button><p id="cycle-notice" class="program-notice" role="status"></p></div></form></div>`;
    byId('gcode-view').innerHTML=`<div class="program-page-heading"><span id="gcode-document-label" class="minor">Lupus-Demo · Vorschau · noch kein Maschinenlauf</span></div>${executionMarkup()}<div class="gcode-layout"><section>${head('Datei')}<div class="gcode-file-tools"><button id="gcode-import">Importieren</button><button id="gcode-download">Exportieren</button><button id="gcode-compile">Bahn prüfen</button><input type="file" id="gcode-file" accept=".nc,.tap,.gcode,.txt" hidden></div><div id="gcode-code-pane"><label class="gcode-editor-label"><span class="sr-only">G-Code bearbeiten</span><div id="gcode-editor" class="gcode-editor"><div id="gcode-gutter" class="gcode-gutter" aria-hidden="true"></div><pre id="gcode-highlight" class="gcode-highlight" aria-hidden="true"><code id="gcode-highlight-code"></code></pre><textarea id="gcode-source" wrap="off" spellcheck="false" autocapitalize="off" autocomplete="off" placeholder="G-Code eingeben oder Datei öffnen."></textarea></div></label></div><details id="gcode-line-details" class="gcode-line-details"><summary><span id="gcode-line-summary">Zeile bearbeiten</span></summary><form id="gcode-line-form" novalidate><h3 id="gcode-line-title"></h3><fieldset id="gcode-line-fields" class="gcode-line-fields"></fieldset><p class="program-help">Einheit und Absolut/Relativ gelten wie im Code. Ein leeres Feld entfernt das Wort.</p><output id="gcode-line-candidate" class="gcode-line-candidate" aria-label="Geänderte Codezeile"></output><div class="gcode-line-actions"><button id="gcode-line-apply" type="submit" disabled>Übernehmen</button><button id="gcode-line-discard" type="button" disabled>Verwerfen</button></div><p id="gcode-line-feedback" class="program-notice" role="status"></p></form></details><p class="program-help">Vorschau-Start: Werkstück 0 / 0 / 0. G0/G1, Kreise/Helices in XY, ZX und YZ mit I/J/K, G61/G64 P, M98/M99 und G52 XYZ.</p></section><section>${head('Werkzeugbahn')}<div id="gcode-line-hint" class="gcode-line-hint" aria-label="Ausgewählte Codezeile"></div>${previewMarkup('gcode')}<p id="gcode-notice" class="program-notice" role="status">G-Code öffnen, eingeben oder aus GEN übernehmen.</p></section></div>`;
    byId('cycle-form').addEventListener('input',invalidateCycle);
    byId('cycle-tool-choice').onchange=()=>{toolSelectionTouched=true;programToolNumber=Number(byId('cycle-tool-choice').value)||null;syncProgramTools();invalidateCycle();};
    byId('cycle-tool').addEventListener('input',()=>{toolSelectionTouched=true;});
    window.addEventListener('pipnc:tools-changed',()=>{syncProgramTools();});
    byId('gcode-show-width').onchange=()=>{if(compiled){if(compiled.preview.drawing_browser)queueBrowserPreview(compiled);else renderPreview('gcode',compiled);}};
    syncProgramTools();scheduleSketch();
    byId('cycle-form').addEventListener('submit',generate);
    byId('gcode-source').addEventListener('input',invalidateCode);
    byId('gcode-source').addEventListener('scroll',editorScrolled,{passive:true});
    byId('gcode-source').addEventListener('wheel',event=>{if(event.deltaY)pauseFollowing();},{passive:true});
    byId('gcode-source').addEventListener('keydown',event=>{if(['ArrowUp','ArrowDown','PageUp','PageDown','Home','End'].includes(event.key))pauseFollowing();});
    byId('gcode-source').addEventListener('pointerdown',event=>{editorTouchY=event.pointerType==='touch'?event.clientY:null;});
    byId('gcode-source').addEventListener('pointermove',event=>{if(editorTouchY!==null&&Math.abs(event.clientY-editorTouchY)>6)pauseFollowing();},{passive:true});
    for(const type of ['pointerup','pointercancel'])byId('gcode-source').addEventListener(type,()=>{editorTouchY=null;});
    byId('program-follow').onchange=event=>{executionFollow=event.target.checked;followedLine=0;followActiveLine();};
    byId('gcode-line-form').addEventListener('submit',applyLineEdits);
    byId('gcode-line-fields').addEventListener('input',editLineParameter);
    byId('gcode-line-discard').onclick=discardLineEdits;
    byId('gcode-line-details').addEventListener('toggle',()=>{if(byId('gcode-line-details').open)refreshLineEditor();});
    for(const event of ['select','click','keyup'])byId('gcode-source').addEventListener(event,selectionChanged);
    document.addEventListener('selectionchange',()=>{if(document.activeElement===byId('gcode-source'))selectionChanged();});
    new ResizeObserver(()=>{followedLine=0;if(!followActiveLine())syncHighlightScroll();}).observe(byId('gcode-source'));
    byId('gcode-source').value=DEMO_SOURCE;byId('gcode-source').setSelectionRange(0,0);demoPending=Boolean(DEMO_SOURCE);
    highlightSource();updateCodeSelection();updateCodeIdentity();
    byId('gcode-compile').onclick=()=>compile();
    byId('program-start').onclick=()=>['paused','waiting_tool'].includes(execution?.status)?controlProgram('program_resume'):startProgram();
    byId('program-pause').onclick=()=>controlProgram('program_pause');
    byId('program-load').onclick=loadProgram;
    byId('program-override').onchange=()=>{
      executionFeedback='';
      try{const value=programModel.override(byId('program-override').value,execution?.override_min??100,execution?.override_max??100);if(programModel.active(execution?.status)&&executionOwns())controlProgram('program_override',{override_percent:value});}
      catch(error){executionFeedback=error.message;executionControls();}
    };
    executionControls();
    document.querySelectorAll('[data-cut-mode]').forEach(button=>button.onclick=()=>{
      modes.mode=button.dataset.cutMode;
      document.querySelectorAll('[data-cut-mode]').forEach(b=>{const selected=b===button;b.classList.toggle('selected',selected);b.setAttribute('aria-pressed',String(selected));});
      byId('cycle-stepover').disabled=modes.mode==='contour';invalidateCycle();
    });
    document.querySelectorAll('[data-preset]').forEach(button=>button.onclick=()=>{
      const circle=button.dataset.preset==='circle';
      byId('cycle-length').value=circle?20:40;byId('cycle-width').value=20;byId('cycle-radius').value=circle?10:3;invalidateCycle();
    });
    byId('gcode-import').onclick=()=>{if(canLoadFile())byId('gcode-file').click();};
    byId('gcode-file').onchange=async()=>{
      const file=byId('gcode-file').files[0];if(!file)return;
      const operation=++fileImportOperation,current=compilation,source=byId('gcode-source').value;
      demoPending=false;
      try {
        if(file.size>524288)throw new Error('Datei überschreitet 512 KiB.');
        const text=new TextDecoder('utf-8',{fatal:true}).decode(await file.arrayBuffer());
        if(operation!==fileImportOperation||executionLocksCode())return;
        if(current!==compilation||byId('gcode-source').value!==source){
          message('gcode','Datei nicht übernommen · Code wurde inzwischen geändert.');return;
        }
        adoptFile({name:file.name,source:text});
      }catch(error){if(operation===fileImportOperation)message('gcode',error.message||'UTF-8-Datei konnte nicht geöffnet werden.',true);}
      finally{if(operation===fileImportOperation)byId('gcode-file').value='';}
    };
    byId('gcode-download').onclick=()=>{
      const source=byId('gcode-source').value;
      if(!source.trim()){message('gcode','Noch kein G-Code zum Speichern.',true);return;}
      const url=URL.createObjectURL(new Blob([source],{type:'text/plain;charset=utf-8'}));
      const a=document.createElement('a');a.href=url;a.download='PipNc-programm.nc';a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);
    };
  }
  async function generate(event) {
    event.preventDefault();if(cycleBusy||executionLocksCode())return;
    if(detailBusy||detailDraft?.dirty||detailDraft?.stale){message('cycle','Codezeilen-Änderung zuerst übernehmen oder verwerfen.',true);return;}
    const current=++generation,connection=executionConnection,epoch=controllerEpoch,codeVersion=compilation,previousSource=byId('gcode-source').value;
    cycleOperation=current;busy('cycle',true);
    try {
      const values=Object.fromEntries(recipeIds.map(key=>[key,numeric('cycle-'+key)]));
      const data={shape:{length:values.length,width:values.width,corner_radius:values.radius,angle:values.angle},cut:{tool_diameter:values.tool,depth:values.depth,stepdown:values.stepdown,stepover:values.stepover,feed:values.feed,entry_feed:values.entry,safe_z:values.safe,mode:modes.mode},repeat:{count_x:values.nx,count_y:values.ny,delta_x:values.dx,delta_y:values.dy}};
      const snapshot=window.PipNcTools?.snapshot(),table=snapshot?JSON.parse(JSON.stringify(snapshot)):null;
      if(programToolNumber){data.tool_number=programToolNumber;data.tool_revision=table?.revision;}
      const context=data.tool_number?{tool_number:data.tool_number,tool_revision:data.tool_revision}:{preview_tool_diameter:values.tool};
      message('cycle','G-Code wird erzeugt …');
      const result=await window.PipNcGenerator.generate(data,table);
      if(current!==generation||connection!==executionConnection||epoch!==controllerEpoch||codeVersion!==compilation||previousSource!==byId('gcode-source').value||executionLocksCode())return;
      if(detailBusy||detailDraft?.dirty||detailDraft?.stale){message('cycle','Codezeilen-Änderung zuerst übernehmen oder verwerfen.',true);return;}
      if(data.tool_number){
        const latest=window.PipNcTools?.snapshot(),row=latest?.tools.find(tool=>tool.number===data.tool_number);
        if(latest?.revision!==data.tool_revision||!row||row.diameter+row.diameter_correction!==result.tool_diameter)
          throw Error('Werkzeugtabelle wurde geändert. Bitte G-Code erneut erzeugen.');
      }
      fileImportOperation++;detailOperation++;detailBusy=false;detailDraft=null;
      codeOrigin='Erzeugtes Programm';documentToolContext=context;documentToolContextExact=true;
      documentCentres={source:result.source,context:JSON.stringify(context),values:result.centres};
      byId('gcode-source').value=result.source;invalidateCode();codeRevalidationPending=true;
      message('cycle','');onNavigate?.('gcode');
    }catch(error){if(current===generation)message('cycle',error.message||'Berechnung fehlgeschlagen.',true);}
    finally{if(cycleOperation===current)busy('cycle',false);}
  }
  function previewToolContext() {
    if(documentToolContextExact)return {...documentToolContext};
    if(documentToolContext.tool_number){
      const table=window.PipNcTools?.snapshot();
      return {tool_number:documentToolContext.tool_number,tool_revision:table?.revision};
    }
    if(!Object.keys(documentToolContext).length){
      const table=window.PipNcTools?.snapshot(),tool=window.PipNcTools?.selection();
      if(tool)return {tool_number:tool.number,tool_revision:table.revision};
    }
    return {...documentToolContext};
  }
  function syncProgramTools() {
    const select=byId('cycle-tool-choice');if(!select)return;
    const table=window.PipNcTools?.snapshot(),previous=programToolNumber;
    const options=[new Option('Manuell','')];
    for(const tool of table?.tools??[])options.push(new Option(`T${tool.number} · ${tool.name} · Ø ${hintNumber(tool.effective_diameter)}`,String(tool.number)));
    if(!toolSelectionTouched&&table)programToolNumber=table.selected_tool;
    const tool=table?.tools.find(t=>t.number===programToolNumber);
    if(!tool)programToolNumber=null;
    select.replaceChildren(...options);select.value=programToolNumber?String(programToolNumber):'';
    const diameter=byId('cycle-tool'),oldValue=diameter.value;diameter.readOnly=Boolean(tool);
    if(tool)diameter.value=String(tool.effective_diameter);
    if(previous!==programToolNumber||oldValue!==diameter.value||(toolRevision!==null&&table?.revision!==toolRevision))invalidateCycle();
    if(toolRevision!==null&&table?.revision!==toolRevision&&(compiled||codeBusy||detailBusy))invalidateCode();
    toolRevision=table?.revision??null;
  }
  function connected() {
    if(!demoPending||currentPage!=='gcode'||document.hidden||!programDetailsReady||!executionOnline||executionReadPending||executionP4&&executionPermissions?.program_compile?.allowed!==true)return;
    demoPending=false;
    // Compile the untouched initial demo only on confirmed, visible CODE,
    // after its initial run read has released the shared file worker.
    // Reconnects never replace source or retry over a user's newer program.
    if(byId('gcode-source').value===DEMO_SOURCE&&!codeBusy&&!detailBusy)compile(true);
  }
  function cancelBrowserPreview() {
    previewOperation++;window.PipNcBrowserPreview?.cancel();
  }
  function queueBrowserPreview(native) {
    cancelBrowserPreview();
    if((native?.preview?.drawing_available!==false&&native?.preview?.drawing_browser!==true)||!native.preview_context||!window.PipNcBrowserPreview)return;
    const operation=previewOperation,current=compilation,connection=executionConnection,epoch=controllerEpoch,showWidth=byId('gcode-show-width').checked===true;
    const source=native.source,key=native.preview.document_key,context=previewToolContext(),contextKey=JSON.stringify(context),editorSource=byId('gcode-source').value;
    if(!programModel.sameSource(source,editorSource))return;
    const matching=()=>operation===previewOperation&&current===compilation&&connection===executionConnection&&epoch===controllerEpoch&&
      compiled===native&&editorSource===byId('gcode-source').value&&showWidth===(byId('gcode-show-width').checked===true)&&contextKey===JSON.stringify(previewToolContext());
    void window.PipNcBrowserPreview.draw({source,document_key:key,compile_context:context,preview_context:native.preview_context,show_width:showWidth}).then(drawing=>{
      if(!drawing||!matching()||drawing.source!==source||drawing.preview?.document_key!==key)return;
      const q=drawing.projection;
      if(!q)return;
      compiled={...native,preview:{...native.preview,draw_projection:q,segment_instruction_indices:q.indices,segment_count:q.segmentCount,
        call_source_mapping:q.callSourceMapping,drawing_available:true,drawing_browser:true,drawing_simplified:q.simplified}};
      try{renderPreview('gcode',compiled);}catch(error){compiled=native;renderPreview('gcode',native);throw error;}
    }).catch(error=>{if(matching()){const note=byId('gcode-notice');note.textContent+=(note.textContent?'\n':'')+'Zeichnung: '+(error.message||'nicht verfügbar.');}});
  }
  async function compile(initialDemo=false) {
    if(executionP4&&executionPermissions?.program_compile?.allowed!==true)return;
    cancelBrowserPreview();
    demoPending=false;codeRevalidationPending=false;
    const current=++compilation;codeCompileOperation=current;compiled=null;clearPreview('gcode');updateCodeSelection();busy('gcode',true);
    try {
      message('gcode','Prüfe Werkzeugbahn …');
      const source=byId('gcode-source').value,context=previewToolContext();
      const result=await request('program_compile',{source,...context});if(current!==compilation)return;
      if(documentCentres?.source===source&&documentCentres.context===JSON.stringify(context)&&result.source===source)
        result.preview.centres=documentCentres.values.map(point=>[...point]);
      compiled=result;renderPreview('gcode',result);message('gcode',initialDemo?'Lupus-Demo · Geometrie geprüft · noch kein Maschinenlauf.':'Geometrie geprüft · noch kein Maschinenlauf.');queueBrowserPreview(compiled);
    }catch(error){if(current===compilation){updateCodeSelection();message('gcode',error.message||'G-Code konnte nicht gelesen werden.',true);}}
    finally{if(codeCompileOperation===current)busy('gcode',false);}
  }
  return {init,connected,updateState,park,canLoadFile,source:()=>byId('gcode-source').value,loadFile,displaySynchronized(value,{retain=false}={}){executionDisplayFresh=value===true;executionRetainDisplay=!executionDisplayFresh&&retain;renderProgramPoint(executionMatches());executionControls();scheduleProgram();},viewChanged};
})();
