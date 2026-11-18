"use strict";
// Controller diagnostics; acknowledgements use the current exact native event ID.
window.PipNcCore=(()=>{
  let section,connections,connectionStatus,connectionList,conditions=[],controlMode,timing=[],planner=[],boards=[];
  const connectionRows=new Map();
  const modes=['STOP','VELOCITY','ABSOLUTE','HOME','HOLD','RECOVER','AUX','PROGRAM','EVENT_ACK'];
  const motionFields=[['count','Schrittzähler · fortlaufend','inc'],['position_mm','Maschinenposition · aus Schrittzähler','mm'],
    ['referenced','Referenziert',''],['target_mm','Sollposition','mm'],['planned_velocity_mm_s','Bahn-Geschwindigkeit','mm/s'],
    ['control_velocity_mm_s','Reglerausgang','mm/s'],['following_error_mm','Schleppabstand · Schrittzähler','mm']];
  const parameterFields=[['mm_per_rev','Weg je Motorumdrehung','mm'],['max_speed_mm_s','Maximalgeschwindigkeit','mm/s'],
    ['kv','MAN/HOME · Positionsverstärkung Kv','1/s'],['max_following_error_mm','Maximaler Schleppabstand','mm'],
    ['position_tolerance_mm','MAN/HOME · Positionstoleranz','mm'],['path_kv_per_s','Bahn · Positionsverstärkung Kv','1/s'],
    ['path_tracking_deadband_mm','Bahn · Totband während Fahrt','mm'],['path_settle_tolerance_mm','Bahn · Endtoleranz je Achse','mm'],
    ['counts_per_mm','Schritte je Millimeter','inc/mm'],['configured_acceleration_mm_s2','Geladene MAN-Beschleunigung','mm/s²'],
    ['configured_deceleration_mm_s2','Geladene MAN-Bremsverzögerung','mm/s²'],['acceleration_cap_mm_s2','Native Beschleunigungskappe','mm/s²'],
    ['deceleration_cap_mm_s2','Native Bremskappe','mm/s²']];
  const node=(parent,tag,cls,text='')=>{const e=document.createElement(tag);e.className=cls;e.textContent=text;parent.append(e);return e;};
  const heading=(parent,text)=>node(node(parent,'div','card-head'),'h2','',text);
  function row(parent,key,label,unit=''){
    const item=node(parent,'div','cat-row');node(item,'span','cat-label',label);const value=node(item,'strong','cat-value','—');
    return {key,item,value,unit};
  }
  function show(field,value,fresh){
    const known=fresh&&value!==null&&value!==undefined&&(typeof value!=='number'||Number.isFinite(value));
    field.value.textContent=!known?'—':typeof value==='boolean'?(value?'Ja':'Nein'):String(value)+(field.unit?' '+field.unit:'');
    field.item.classList.toggle('cat-unknown',!known);
  }
  function showConditions(state,live){
    const bits=state?.controller?.core_status_bits;
    const known=live&&Number.isInteger(bits)&&bits>=0&&bits<=0xffffffff;
    for(const {field,bit,input} of conditions){
      const ok=known&&(!input||state.core.process_data_valid===true)?Number((bits&bit)===0):null;
      field.textContent=ok===null?'—':String(ok);
      field.classList.toggle('core-condition-one',ok===1);
      field.classList.toggle('core-condition-zero',ok===0);
    }
  }
  function showConnections(values,live){
    connections.classList.toggle('cat-stale',!live);
    if(!live){connectionStatus.textContent=connectionRows.size?'Letzter Stand · Verbindungsdaten nicht aktuell.':'Keine aktuellen Verbindungsdaten.';return;}
    const known=Array.isArray(values),entries=known?values:[],present=new Set();
    const yes=value=>value===true?'Ja':value===false?'Nein':'—';
    const age=value=>typeof value==='number'&&Number.isFinite(value)&&value>=0?value+' ms':'—';
    const sequence=value=>Number.isSafeInteger(value)&&value>0?'#'+value:'—';
    const views={none:'Basis',pos:'POS',code:'CODE',tools:'TOOL',par:'PAR',cat:'CAT',core:'CORE'};
    for(const [index,value] of entries.entries()){
      const item=value??{},id=Number.isSafeInteger(item.id)&&item.id>0?item.id:null;
      const generation=Number.isSafeInteger(item.generation)&&item.generation>=0?item.generation:null;
      const key=id!==null&&generation!==null?id+':'+generation:'unknown:'+index;present.add(key);
      let entry=connectionRows.get(key);
      if(!entry){
        const body=node(connectionList,'div','cat-row core-connection');
        entry={body,identity:node(body,'span','cat-label'),state:node(body,'strong','cat-value'),
          flow:node(body,'small','cat-address'),browser:node(body,'small','cat-address')};
        entry.state.style.setProperty('grid-column','1/-1');entry.state.style.setProperty('text-align','left');
        entry.browser.style.setProperty('overflow-wrap','anywhere');connectionRows.set(key,entry);
      }
      entry.identity.textContent='Verbindung '+(id??'—')+' · Generation '+(generation??'—')+' · IP '+(typeof item.ip==='string'&&item.ip?item.ip:'—');
      const role=item.role==='observer'?'Nur Anzeige':item.role==='operator'?'Bedienfenster':'—';
      const gui=item.ui_version_mismatch===true?'Version passt nicht · Seite neu laden':item.ready===true?'bereit':item.ready===false?'nicht bereit':'—';
      const version=Number.isSafeInteger(item.requested_ui_version)&&item.requested_ui_version>0?item.requested_ui_version:'—';
      entry.state.textContent='Rolle: '+role+' · Bedienhoheit: '+yes(item.owns_control)+' · GUI: '+gui+' · angeforderte UI: '+version+' · Datensicht: '+(Object.hasOwn(views,item.view)?views[item.view]:'—');
      const pending=item.pending_state_seq===null?'kein State offen':sequence(item.pending_state_seq)+' · '+age(item.pending_state_age_ms);
      const acknowledged=item.last_ack_seq===null?'noch kein ACK':sequence(item.last_ack_seq)+' · '+age(item.last_ack_age_ms);
      entry.flow.textContent='Heartbeat-Alter: '+age(item.last_heartbeat_age_ms)+' · State / Alter: '+pending+' · ACK / Alter: '+acknowledged;
      entry.browser.textContent='Browser: '+(typeof item.user_agent==='string'&&item.user_agent?item.user_agent:'—');
    }
    for(const [key,entry] of connectionRows)if(!present.has(key)){entry.body.remove();connectionRows.delete(key);}
    connectionStatus.textContent=known?entries.length+' PipNC-GUI-Verbindung'+(entries.length===1?'':'en'):'Keine Verbindungsdaten verfügbar.';
  }
  function mount(){
    if(section)return;
    section=document.createElement('section');section.className='cat-diagnostics core-diagnostics';
    const messages=node(section,'section','core-block core-messages');heading(messages,'Meldungen');
    const table=node(messages,'table','core-conditions');
    const header=node(node(table,'thead',''),'tr','');
    node(header,'th','','Bedingung').scope='col';node(header,'th','','OK').scope='col';
    const body=node(table,'tbody','');
    conditions=[['Start (BOOT)',1,false],['EtherCAT (BUS)',2,false],['Abschaltzweig (DI1)',16,true],['Maschine (DI2)',32,true]].map(([label,bit,input])=>{
      const item=node(body,'tr','');
      node(item,'th','',label).scope='row';
      return {field:node(item,'td','cat-value','—'),bit,input};
    });
    const overview=node(section,'div','core-overview');
    const clockBlock=node(overview,'section','core-block');heading(clockBlock,'Zyklus');
    const clock=node(clockBlock,'div','core-readouts');
    controlMode=row(clock,'mode','Reglermodus');
    timing=[row(clock,'period_us','Zyklusvorgabe','µs'),row(clock,'max_late_us','Maximale Verspätung','µs'),
      row(clock,'overruns','Zyklusüberschreitungen'),row(clock,'core','CPU-Kern'),row(clock,'task_priority','Task-Priorität'),row(clock,'skipped_alarms','Verpasste Timeralarme')];
    for(const [key,label] of [['bus','Busverarbeitung'],['control','Motionregler'],['publication','Snapshotpublikation'],['total','Gesamtzyklus']]){
      timing.push(row(clock,key+'_last_us',label+' · zuletzt','µs'),row(clock,key+'_max_us',label+' · Maximum','µs'));
    }
    const planBlock=node(overview,'section','core-block');heading(planBlock,'Planer');
    const plan=node(planBlock,'div','core-readouts');
    planner=[['id','Native Lauf-ID'],['phase','Phase'],['motion_index','Bewegungsindex'],['piece_index','Stückindex'],['source_line','Quellzeile'],
      ['progress_mm','Programmfortschritt','mm'],['piece_progress_mm','Fortschritt im Stück','mm'],['buffered_seconds','Geplanter Vorlauf','s'],
      ['window_generation','Aktives Fenster'],['published_generation','Veröffentlichtes Fenster'],['acknowledged_generation','Bestätigtes Fenster'],['total_known','Gesamtdauer bekannt']].map(args=>row(plan,...args));
    connections=node(section,'section','core-block core-connections');heading(connections,'GUI-Verbindungen');
    connectionStatus=node(connections,'p','cat-note','Noch keine aktuellen Verbindungsdaten.');connectionList=node(connections,'div','core-connection-list');
    const scroll=node(section,'div','cat-scroll'),columns=node(scroll,'div','cat-columns core-columns');
    for(const axis of ['X','Y','Z']){
      const card=node(columns,'article','core-block');heading(card,axis);
      const motion=node(card,'section','core-values');node(motion,'h3','','Regler');
      const parameters=node(card,'section','core-values');node(parameters,'h3','','Parameter');
      boards.push({motion:motionFields.map(args=>row(motion,...args)),parameters:parameterFields.map(args=>row(parameters,...args))});
    }
    document.getElementById('core-view').append(section);
  }
  return {mount,update(state,{fresh=true,details=true}={}){
    mount();
    section.setAttribute('aria-busy',String(!state||!fresh||!details));
    if(!state||!fresh||!details){section.classList.toggle('cat-stale',true);showConnections(null,false);showConditions(null,false);return;}
    const core=state?.core,live=!!(fresh&&core?.fresh),clock=core?.timing;
    showConnections(core?.connections,live);
    showConditions(state,live);
    section.classList.toggle('cat-stale',!live);
    const p4=state?.controller?.runtime==='esp32-p4'&&state.controller.ui_version===12;
    const mode=p4?window.PipNcStatusText?.mode(core?.mode)??'—':Number.isInteger(core?.mode)?modes[core.mode]??core.mode:core?.mode;
    show(controlMode,mode,live);
    for(const field of timing)show(field,clock?.sampled===false&&field.key.endsWith('_us')&&field.key!=='period_us'?null:clock?.[field.key],live);
    for(const field of planner)show(field,field.key==='phase'&&p4?(core?.program?window.PipNcStatusText?.phase(core.program.phase)??'—':null):core?.program?.[field.key],live);
    for(const [a,board] of boards.entries()){
      const values=core?.axes?.[['X','Y','Z'][a]];
      for(const field of board.motion)show(field,values?.[field.key],live);
      for(const field of board.parameters)show(field,values?.[field.key],live);
    }
  }};
})();
