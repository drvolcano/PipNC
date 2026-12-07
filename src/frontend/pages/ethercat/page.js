"use strict";
// This endpoint has one EtherCAT diagnostic destination.
window.PipNcAdapterDiagnostics=(()=>{
  const ethernet='M5 3h14v10h-4v4H9v-4H5ZM8 3v5m3-5v5m3-5v5m3-5v5M12 17v4M5 21h14';
  function meta(){return {label:'CAT',name:'EtherCAT-Diagnose',icon:ethernet};}
  let current='';
  return {meta,update(){
    const item=meta(),button=document.getElementById('view-switch');
    if(!button||item.label===current)return;current=item.label;
    button.querySelector('.nav-label span').textContent=button.dataset.ipadName??item.label;
    button.querySelector('svg path').setAttribute('d',item.icon);
    button.title=item.name;button.setAttribute('aria-label',item.name);
    document.getElementById('diagnostic-view').setAttribute('aria-label',item.name);
  }};
})();

window.PipNcEthercat=(()=>{
  let section,summary,columns,boards=[],receive=[],recoveryButton,recoveryActions,recoveryAction=null;
  const receivePhases=[[1,'lrw_send_us','lrw_send_max_us','LRW senden'],[2,'lrw_wait_us','lrw_wait_max_us','LRW empfangen'],
    [4,'al_send_us','al_send_max_us','AL-Abfrage senden'],[8,'al_wait_us','al_wait_max_us','AL-Abfrage empfangen']];
  let recoveryGuarded=false,recoveryGeneration=0,recoveryKey='',destinationActive=false,destinationKnown=false;
  let layoutKey='',runner='Pi';
  const legacyParticipants=[{role:'coupler',model:'EK1100'},{role:'digital-output',model:'EL2008'},...['X','Y','Z'].map(axis=>({role:'stepper',model:'EL7041',axis}))];
  const p4Participants=[{role:'coupler',model:'EK1100',product:0x044c2c52},{role:'digital-input',model:'EL1018',product:0x03fa3052},
    {role:'digital-output',model:'EL2008',product:0x07d83052},...['X','Y','Z'].map(axis=>({role:'stepper',model:'EL7041',axis,product:0x1b813052}))];
  const beckhoffModels=new Map(p4Participants.map(item=>[item.product,item.model]));
  function participants(state){
    if(state?.controller?.runtime==='esp32-p4')return p4Participants;
    const supplied=state?.ethercat?.participants;
    const roles=['coupler','digital-input','digital-output','stepper'];
    if(Array.isArray(supplied)&&supplied.length>0&&supplied.length<=32&&supplied.every(item=>
      item&&roles.includes(item.role)&&typeof item.model==='string'&&item.model.length>0&&item.model.length<=32&&
      (item.role!=='stepper'||['X','Y','Z'].includes(item.axis))))return supplied;
    return legacyParticipants;
  }
  const hex=(value,width=4)=>Number(value??0).toString(16).toUpperCase().padStart(width,'0');
  const states={1:'INIT',2:'PREOP',4:'SAFEOP',8:'OP'};
  const startupFields=new Set(['steps_per_rev','run_current_ma','hold_current_ma','nominal_supply_mV','speed_range','feedback']);
  const node=(parent,tag,cls,text='')=>{const e=document.createElement(tag);e.className=cls;e.textContent=text;parent.append(e);return e;};
  function row(parent,label,{index=null,bit=null,unit='',hexadecimal=false}={}){
    const item=node(parent,'div','cat-row');node(item,'span','cat-label',label);
    const value=node(item,'strong','cat-value','—');
    if(index)node(item,'small','cat-address',index);
    return {item,value,bit,unit,hexadecimal};
  }
  function show(field,value,fresh){
    const known=value!==null&&value!==undefined&&fresh&&(typeof value!=='number'||Number.isFinite(value));
    const text=!known?'—':field.bit!==null?(value&(1<<field.bit)?'1':'0'):field.hexadecimal?'0x'+hex(value):String(value)+(field.unit?' '+field.unit:'');
    if(field.value.textContent!==text)field.value.textContent=text;
    field.item.classList.toggle('cat-on',known&&field.bit!==null&&!!(value&(1<<field.bit)));
    field.item.classList.toggle('cat-unknown',!known);
  }
  function bits(parent,labels,index){return labels.map(([name,bit,sub])=>row(parent,name,{bit,index:index+':'+sub}));}
  const encBits=[['Latch C gültig',0,'01'],['Latch extern gültig',1,'02'],['Zähler gesetzt',2,'03'],['Unterlauf',3,'04'],['Überlauf',4,'05'],['Extrapolation',7,'08'],['Eingang A',8,'09'],['Eingang B',9,'0A'],['Eingang C',10,'0B'],['Latch extern',12,'0D'],['Sync-Fehler',13,'20'],['PDO Toggle',15,'09']];
  const stmBits=[['Bereit zur Freigabe',0,'01'],['Freigegeben',1,'02'],['Warnung',2,'03'],['Fehler',3,'04'],['Fährt positiv',4,'05'],['Fährt negativ',5,'06'],['Moment reduziert',6,'07'],['Eingang 1',11,'0C'],['Eingang 2',12,'0D'],['Sync-Fehler',13,'20'],['PDO Toggle',15,'09']];
  function mount(){
    if(section)return;
    section=document.createElement('section');section.id='ethercat-diagnostics';section.className='cat-diagnostics';section.hidden=true;
    node(node(section,'div','card-head'),'h2','', 'EtherCAT · Diagnose');summary=node(section,'p','cat-summary','Verbinde …');
    const phases=node(section,'section','cat-direction cat-phase-timing');node(node(phases,'div','card-head'),'h2','','EtherCAT-Phasen · Master');
    receive.push({...row(phases,'Erfasster OP-Zyklus'),key:'cycle',stage:null}, {...row(phases,'Phasenmaske'),key:'stage_mask',stage:null});
    for(const [stage,last,maximum,label] of receivePhases){
      receive.push({...row(phases,label+' · letzter OP-Zyklus',{unit:'µs'}),key:last,stage},
        {...row(phases,label+' · Maximum seit Businitialisierung',{unit:'µs'}),key:maximum,stage:null});
    }
    receive.push({...row(phases,'Zeit vor Fehlerbereinigung · ohne SAFEOP-Cleanup',{unit:'µs'}),key:'pre_fault_us',stage:32},
      {...row(phases,'AL-WKC · roh'),key:'al_wkc',stage:16});
    const category=node(section,'div','cat-categories');category.setAttribute('aria-label','Diagnosebereich');
    const cyclicButton=node(category,'button','','Zyklische Daten'),startupButton=node(category,'button','','Startup-Parameter');
    cyclicButton.type=startupButton.type='button';
    function selectCategory(value){
      section.dataset.category=value;
      for(const [button,id] of [[cyclicButton,'cyclic'],[startupButton,'startup']])button.setAttribute('aria-pressed',String(value===id));
    }
    cyclicButton.onclick=()=>selectCategory('cyclic');startupButton.onclick=()=>selectCategory('startup');selectCategory('cyclic');
    recoveryActions=node(section,'div','cat-actions');
    recoveryButton=node(recoveryActions,'button','cat-recover','Antriebe quittieren');recoveryButton.type='button';recoveryButton.disabled=true;
    recoveryButton.title='Reset bei ausgeschalteten Motorfreigaben · danach REF erforderlich';
    recoveryButton.onclick=()=>{if(!recoveryButton.disabled)recoveryAction?.();};
    node(recoveryActions,'span','cat-note','REF wird verworfen.');
    const scroll=node(section,'div','cat-scroll');columns=node(scroll,'div','cat-columns');
    configureCards(null);
    document.getElementById('diagnostic-view').append(section);
  }
  function configureCards(state){
    const layout=participants(state),nextRunner=state?.controller?.runtime==='esp32-p4'?'ESP32-P4':'Pi';
    const nextKey=JSON.stringify([nextRunner,layout]);if(nextKey===layoutKey)return;
    layoutKey=nextKey;runner=nextRunner;
    for(const board of boards)board.card.remove();boards=[];
    columns.style.setProperty('--cat-participants',String(Math.max(1,layout.length)));
    for(const [p,item] of layout.entries()){
      const card=node(columns,'article','cat-card');
      const head=node(card,'header','card-head cat-card-head');node(head,'span','cat-position',String(p));const title=node(head,'h3','',item.model);
      if(nextRunner==='ESP32-P4')title.title='Erwarteter Typ · erkannte Identität steht darunter';
      const role=item.role==='stepper'?item.axis+' · Antrieb':{'coupler':'Koppler','digital-input':'8 Digitaleingänge','digital-output':'8 Digitalausgänge'}[item.role];
      node(card,'p','cat-role',role);const state=row(card,'Buszustand');const revision=row(card,'Revision',{hexadecimal:true});
      const board={card,state,revision,product:item.product,fields:{},groups:[]};boards.push(board);
      if(nextRunner==='ESP32-P4')board.identity=row(card,'Erkannter Typ');
      if(item.role==='coupler')continue;
      const rx=node(card,'section','cat-direction cat-cyclic');node(rx,'h4','', 'PDO-Eingang · Klemme → '+runner);
      if(item.role==='digital-input'){board.fields.di=Array.from({length:8},(_,i)=>row(rx,i===0?'Eingang 1 · Abschaltzweig OK':i===1?'Eingang 2 · Maschine eingeschaltet':'Eingang '+(i+1),{bit:i,index:(0x6000+i*16).toString(16)+':01'}));continue;}
      if(item.role==='digital-output'){rx.remove();const tx=node(card,'section','cat-direction cat-cyclic');node(tx,'h4','', 'PDO-Ausgang · '+runner+' → Klemme');const labels=nextRunner==='ESP32-P4'?['Alive','Spindel','Kühlung']:['Spindel','Kühlung'];board.fields.do=Array.from({length:8},(_,i)=>row(tx,'Ausgang '+(i+1)+(labels[i]?' · '+labels[i]:''),{bit:i,index:(0x7000+i*16).toString(16)+':01'}));continue;}
      board.fields.status=bits(rx,stmBits.map(entry=>entry[1]===11?['Ref'+item.axis+' · Input 1',entry[1],entry[2]]:entry),'6010');
      board.fields.counter=row(rx,'Zähler · roh 16 Bit',{index:'6000:11'});
      board.fields.latch=row(rx,'Latch-Wert',{index:'6000:12'});
      const details=node(rx,'details','cat-details');node(details,'summary','', 'Encoderstatus · alle Bits');board.fields.encoder_status=bits(details,encBits,'6000');
      board.fields.encoder_status.find(f=>f.bit===13).item.querySelector('.cat-address').textContent='1C32:20';
      board.fields.encoder_status.find(f=>f.bit===15).item.querySelector('.cat-address').textContent='1800:09';
      board.fields.status.find(f=>f.bit===13).item.querySelector('.cat-address').textContent='1C32:20';
      board.fields.status.find(f=>f.bit===15).item.querySelector('.cat-address').textContent='1803:09';
      const tx=node(card,'section','cat-direction cat-cyclic');node(tx,'h4','', 'PDO-Ausgang · '+runner+' → Klemme');
      board.fields.control=bits(tx,[['Enable',0,'01'],['Reset',1,'02'],['Moment reduzieren',2,'03']],'7010');
      board.fields.velocity=row(tx,'Sollgeschwindigkeit',{index:'7010:21'});
      const enc=node(tx,'details','cat-details');node(enc,'summary','', 'Encodersteuerung');
      board.fields.encoder_control=bits(enc,[['Latch C',0,'01'],['Latch +',1,'02'],['Zähler setzen',2,'03'],['Latch −',3,'04']],'7000');
      board.fields.set_counter=row(enc,'Zähler-Sollwert',{index:'7000:11'});
      const raw=node(card,'details','cat-details cat-cyclic');node(raw,'summary','', 'Rohes PDO-Abbild');
      board.rawIn=node(raw,'code','cat-raw');board.rawOut=node(raw,'code','cat-raw');
      const startup=node(card,'section','cat-direction cat-startup');node(startup,'h4','', 'Startup-Parameter');
      for(const [key,label,unit,index] of [['steps_per_rev','Vollschritte/U','','8010:06'],['run_current_ma','Maximaler Fahrstrom','mA','8010:01'],['hold_current_ma','Reduzierter Haltestrom','mA','8010:02'],['speed_range','Geschwindigkeitsbereich','','8012:08'],['feedback','Feedback: 1 = intern','','8012:05']])board.fields[key]=row(startup,label,{unit,index});
      board.fields.nominal_supply_mV=row(startup,'Nenn-Versorgungsspannung',{unit:'mV',index:'8010:03'});
      const microstep=row(startup,'Klemmeneigenschaft · Mikroschritte');microstep.item.classList.add('cat-step-mode');microstep.value.textContent='bis 64× · automatisch';

    }
  }
  function bytes(...words){return words.flatMap(([v,n])=>Array.from({length:n},(_,i)=>hex((v>>>(8*i))&255,2))).join(' ');}
  return {mount,update(state,{fresh=true,details=true,canRecover=false,onRecover=null,protect=null}={}){
    mount();if(typeof state?.controller?.id==='string'){destinationKnown=true;destinationActive=state.controller.id==='ethercat';}
    const active=destinationActive;fresh=!!(fresh&&state);section.hidden=!active;section.classList.toggle('cat-stale',!fresh||!details);
    section.setAttribute('aria-busy',String(!fresh||!details));
    const nextKey=JSON.stringify([active,fresh,canRecover,state?.controller?.epoch,state?.busy,state?.capabilities?.recover_available]);
    if(nextKey!==recoveryKey){recoveryKey=nextKey;recoveryGeneration++;}
    if(protect&&!recoveryGuarded){protect(recoveryActions,()=>recoveryGeneration);recoveryGuarded=true;}
    recoveryAction=onRecover;
    const native=window.PipNcPermissions?.native(state);
    recoveryButton.disabled=!active||!fresh||!canRecover||!recoveryAction||(!native&&(!state?.capabilities?.recover_available||!!state?.busy));
    recoveryButton.textContent=native?(state?.operation==='recover'?'Reset läuft …':'Antriebe zurücksetzen'):
      state?.operation==='recover'?'Quittieren …':'Antriebe quittieren';
    recoveryButton.title=native?'Reset bei ausgeschalteten Motorfreigaben. REF und Bedienfreigabe gehen verloren.':
      'Reset bei ausgeschalteten Motorfreigaben · danach REF erforderlich';
    const diag=document.getElementById('diagnostic-view');
    for(const selector of ['.signals-head','#signal-groups','.signal-note']){const el=diag.querySelector(selector);if(el)el.hidden=!destinationKnown||active;}
    if(!active)return;
    if(state)configureCards(state); // Static topology is known before this view's live payload arrives.
    if(!state||!fresh||!details)return; // Retain decoration only; current action guards above stay withdrawn.
    const bus=state?.ethercat,live=!!(fresh&&bus?.fresh),processLive=live&&bus?.process_data_valid!==false;
    section.classList.toggle('cat-stale',!live);
    const trace=bus?.receive_timing;
    for(const field of receive)show(field,trace?.[field.key],fresh&&trace?.valid===true&&(field.stage===null||(trace.stage_mask&field.stage)!==0));
    const esp=state?.controller?.runtime==='esp32-p4';
    const numericMessages=esp&&state.controller.ui_version===12;
    const error=window.PipNcStatusText?.text(bus?.error,numericMessages)??(numericMessages?'':bus?.error);
    if(numericMessages){
      const master=['EtherCAT aus','Startversuch','PREOP','SAFEOP','OP','Störung'][bus?.state]??'Buszustand unbekannt';
      const running=live&&bus?.operational===true&&bus?.process_data_valid===true;
      summary.textContent=(running?'EtherCAT läuft':master)+(live&&Number.isInteger(bus?.responding)?' · '+bus.responding+' Teilnehmer':'')+
        (live&&Number.isInteger(bus?.working_counter)?' · WKC '+bus.working_counter+(Number.isInteger(bus?.expected_working_counter)?' / '+bus.expected_working_counter:''):'')+
        (live&&bus?.cycles!=null?' · '+bus.cycles+' Buszyklen':'')+
        (!running&&bus?.state===4?' · Keine aktuellen Prozessdaten':'');
    }else summary.textContent=!live?(error||'Keine aktuellen Prozessdaten. Letzte Werte sind ungültig.'):
      `${bus.responding} Teilnehmer · WKC ${bus.working_counter}`+(bus.expected_working_counter!=null?' / '+bus.expected_working_counter:'')+
      (bus.operational===true?' · OP bestätigt':'')+(bus.cycles!=null?' · '+bus.cycles+' Buszyklen':'')+
      (bus.wc_incomplete_cycles!=null?' · '+bus.wc_incomplete_cycles+' unvollständige WKC':'');
    if(!numericMessages&&live&&bus.process_data_valid===false)summary.textContent+=' · Prozessdaten nicht bereit · WKC/OP prüfen.';
    if(!numericMessages&&live&&bus.bus_trip&&error)summary.textContent+=' · '+error;
    for(const [p,board] of boards.entries()){
      const s=bus?.slaves?.[p],present=esp?Number.isInteger(bus?.responding)&&p<bus.responding:!!s;
      const matches=!esp||(present&&s?.vendor_id===2&&s?.product_code===board.product);
      if(board.identity){
        const detected=present&&Number.isInteger(s?.vendor_id)&&Number.isInteger(s?.product_code)&&(s.vendor_id||s.product_code);
        const model=detected?(s.vendor_id===2&&beckhoffModels.get(s.product_code)||'Hersteller 0x'+hex(s.vendor_id,8)+' · Produkt 0x'+hex(s.product_code,8)):null;
        show(board.identity,model,live);
      }
      show(board.state,present?(states[s?.al_state]??s?.al_state):null,live);show(board.revision,present?s?.revision:null,live);
      for(const [key,field] of Object.entries(board.fields)){
        const raw=key==='do'||key==='di'?bus?.[key]:s?.[key];
        const value=key==='nominal_supply_mV'&&raw===0?null:raw;
        for(const f of Array.isArray(field)?field:[field])show(f,value,matches&&(startupFields.has(key)?live:processLive&&(key!=='di'||bus?.di_valid!==false)));
      }
      if(board.rawIn){board.rawIn.textContent='IN  '+(processLive&&matches?bytes([s.encoder_status,2],[s.counter,2],[s.latch,2],[s.status,2]):'—');board.rawOut.textContent='OUT '+(processLive&&matches?bytes([s.encoder_control,2],[s.set_counter,2],[s.control,2],[s.velocity,2]):'—');}
    }
  }};
})();
