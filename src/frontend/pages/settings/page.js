"use strict";
window.PipNcSettings=(()=>{
  let rpc, groupChanged, loaded=false, loading=false, attempted=false, opened=false, saving=false, dirty=false;
  let record=null, connection={connected:false,canSave:false}, activeGroup='axes', network=null;
  let staleDraft=false,requestGeneration=0,changeToken=null,refreshPending=false,readError=null,feedbackError=false;
  let draftGeneration=0,connectionGeneration=0,saveSequence=0,pendingSave=null,saveReceipt=null;
  const root=()=>document.getElementById('settings-fields');
  const el=id=>document.getElementById(id);
  const copy=value=>JSON.parse(JSON.stringify(value));
  const get=(obj,path)=>path.split('.').reduce((value,key)=>value?.[key],obj);
  const set=(obj,path,value)=>{const parts=path.split('.');const key=parts.pop();parts.reduce((o,p)=>o[p],obj)[key]=value;};
  const feedback=(text,error=false)=>{feedbackError=error;const node=el('settings-feedback');node.textContent=text;node.classList.toggle('unsaved-warning',text.startsWith('Ungespeicherte Änderungen'));};
  const explicitSchema=()=>Array.isArray(record?.supported_paths);
  const canRead=()=>connection.connected&&connection.readReady!==false;
  const canEdit=()=>connection.connected&&(connection.canEdit??connection.canSave);
  const savedText=()=>connection.nativePolicy?'':record?.pending?'Gespeichert · Konfiguration wird übernommen.':record?.restart_required?'Gespeichert · Aktiv nach Serverneustart.':'Parameter gespeichert.';
  function sameValues(a,b){
    if(a===b)return true;
    if(!a||!b||typeof a!=='object'||typeof b!=='object'||Array.isArray(a)!==Array.isArray(b))return false;
    const keys=Object.keys(a);return keys.length===Object.keys(b).length&&keys.every(key=>Object.hasOwn(b,key)&&sameValues(a[key],b[key]));
  }
  const supported=path=>!explicitSchema()||record.supported_paths.includes(path);
  const networkSelected=()=>activeGroup==='network';
  const machineSelected=()=>!networkSelected()&&activeGroup!=='appearance';
  function updateNetwork(){
    const tab=el('settings-network-tab');
    if(tab&&connection.nativePolicy)tab.hidden=false;
    const visible=networkSelected()&&opened&&(connection.page===undefined||connection.page==='settings')&&
      el('settings-navigation-layout').dataset.detailOpen==='true';
    network?.update(connection,visible);
  }
  function selectGroup(button,open=true){
    activeGroup=button.dataset.settingsTab;
    document.querySelectorAll('[data-settings-tab]').forEach(b=>{
      const selected=b===button;b.classList.toggle('selected',selected);
      if(selected)b.setAttribute('aria-current','true');else b.removeAttribute('aria-current');
    });
    root().querySelectorAll('[data-group]').forEach(g=>g.hidden=g.dataset.group!==activeGroup);
    el('settings-detail-title').textContent=button.querySelector('strong').textContent;
    if(open)el('settings-navigation-layout').dataset.detailOpen='true';
    el('settings-form').hidden=!machineSelected();
    el('settings-machine-toolbar').hidden=!machineSelected();
    el('settings-group-network').hidden=!networkSelected();
    el('settings-group-appearance').hidden=activeGroup!=='appearance';
    updateNetwork();
    groupChanged?.(activeGroup);
    if(!attempted||refreshPending)load();
  }
  function fixedNativeParameter(path){
    if(explicitSchema())return !supported(path)||record.readonly_paths?.includes(path);
    return connection.controllerId==='ethercat'&&/^(homing\.|limits\.|home_position\.|pulses_per_revolution\.|mm_per_revolution\.)/.test(path);
  }
  function field(path,label,options){
    const wrap=document.createElement('label');wrap.textContent=label;
    const input=document.createElement(options?'select':'input');input.dataset.path=path;
    input.setAttribute('aria-label',label+' '+(path.match(/\.(X|Y|Z)(\.|$)/)?.[1]??''));
    if(options){for(const [value,text] of options){const option=new Option(text,value);input.add(option);}}
    else {input.inputMode='decimal';input.autocomplete='off';input.spellcheck=false;}
    input.value=path==='homing.order'?get(record.values,path).join(''):String(get(record.values,path));
    input.addEventListener('input',()=>{draftGeneration++;saveReceipt=null;dirty=true;input.classList.add('dirty');feedback('Ungespeicherte Änderungen');derived();updateButtons();});
    wrap.append(input);return wrap;
  }
  function block(title,fields){
    const node=document.createElement('div');node.className='settings-block';
    const h=document.createElement('h3');h.textContent=title;node.append(h);
    for(const args of fields)node.append(field(...args));return node;
  }
  function group(name){const n=document.createElement('section');n.className='settings-group';n.id='settings-group-'+name;n.dataset.group=name;n.hidden=name!==activeGroup;root().append(n);return n;}
  function unavailable(node,label){const note=document.createElement('p');note.className='signal-note';note.textContent=label+' sind in der ESP-Konfiguration noch nicht vorhanden und werden hier nicht gespeichert.';node.append(note);}
  function render(){
    root().replaceChildren();
    let g=group('axes'), general=document.createElement('div');general.className='settings-general';
    if(!explicitSchema()){general.append(block('Fahren', [['max_speed','Max. Tempo · mm/s']]),block('Rampe',[['acceleration','Beschleunigung · mm/s²']]));g.append(general);}
    let columns=document.createElement('div');columns.className='settings-axes';
    for(const a of ['X','Y','Z']){
      const fields=[[`pulses_per_revolution.${a}`,'Impulse / U'],[`mm_per_revolution.${a}`,'Weg / U · mm'],[`limits.${a}.0`,'Minimum · mm'],[`limits.${a}.1`,'Maximum · mm'],[`home_position.${a}`,'Referenzposition · mm']];
      if(explicitSchema())fields.push([`axis_max_speed.${a}`,'Max. Tempo · mm/s'],[`axis_acceleration.${a}`,'Beschleunigung · mm/s²'],[`axis_deceleration.${a}`,'Bremsverzögerung · mm/s²']);
      const n=block(a,fields.filter(([path])=>supported(path)));
      const note=document.createElement('small');note.className='signal-note';note.textContent=explicitSchema()?'Werte aus Machine.ini.':connection.controllerId==='ethercat'?'Die Skalierung ist für EtherCAT fest eingestellt.':'Impulse/U müssen zur DIP-Stellung am Treiber passen.';n.append(note);
      const output=document.createElement('div');output.className='settings-derived';output.dataset.derived=a;n.append(output);columns.append(n);
    }g.append(columns);
    g=group('homing');g.append(block('Reihenfolge',[['homing.order','Referenzreihenfolge',[['ZYX','Z → Y → X'],['ZXY','Z → X → Y']]]]));
    columns=document.createElement('div');columns.className='settings-axes';
    for(const a of ['X','Y','Z'])columns.append(block(a,[[`homing.seek_speed.${a}`,'Suchen · mm/s'],[`homing.release_speed.${a}`,'Freifahren · mm/s']]));g.append(columns);
    if(connection.controllerId==='ethercat'){
      const note=document.createElement('p');note.className='signal-note';note.textContent=explicitSchema()?'Referenzreihenfolge Z → Y → X · Werte aus Machine.ini.':'Antriebs-, Maschinenweg- und Referenzwerte sind für EtherCAT fest vorgegeben.';g.append(note);
    }
    g=group('probing');if(explicitSchema()&&!record.values.probing)unavailable(g,'Tasterparameter');else{columns=document.createElement('div');columns.className='settings-axes';
    columns.append(block('Geschwindigkeit',[['probing.rapid_speed','Anfahren · mm/s'],['probing.contact_speed','Kontakt · mm/s'],['probing.release_speed','Freifahren · mm/s']]),block('Tasterposition',[['positions.probe.X','X · mm'],['positions.probe.Y','Y · mm'],['positions.probe.rapid_approach_z','Anfahrhöhe Z · mm']]));g.append(columns);
    const note=document.createElement('p');note.className='signal-note';note.textContent=connection.controllerId==='ethercat'?'Vorbereitete Tasterparameter · Antasten erfordert einen eingerichteten Tastereingang und eine kalibrierte Tasterhöhe.':'Tasterhöhe über Tisch: noch nicht kalibriert.';g.append(note);}
    g=group('positions');if(explicitSchema()&&!record.values.positions)unavailable(g,'Park- und Werkzeugwechselparameter');else{columns=document.createElement('div');columns.className='settings-axes';
    for(const [key,label] of [['park','Parken'],['tool_change','Werkzeugwechsel']])columns.append(block(label,['X','Y','Z'].map(a=>[`positions.${key}.${a}`,a+' · mm'])));g.append(columns);
    const parkNote=document.createElement('p');parkNote.className='signal-note';parkNote.textContent=connection.controllerId==='ethercat'?'Parken fährt zuerst Z auf die sichere Rückzugshöhe, dann XY und zuletzt Ziel-Z. POS-Grenzen gelten auch dabei. Werkzeugwechsel mit Messtaster folgt später.':'Zielpositionen für Parken und Werkzeugwechsel.';g.append(parkNote);}
    g=group('touch');if(explicitSchema()&&!record.values.touch)unavailable(g,'Touchparameter');else{columns=document.createElement('div');columns.className='settings-axes';
    columns.append(block('Nachlauf',[['touch.coast_seconds','Auslauf · s']]),
      block('Bewegung',[['touch.filter_ms','Filter · ms'],['touch.acceleration','Beschleunigung · mm/s²'],['touch.deceleration','Bremsverzögerung · mm/s²']]));
    g.append(columns);}
    derived();updateButtons();
  }
  function number(input){return Number(input.value.trim().replace(',','.'));}
  function derived(){
    for(const a of ['X','Y','Z']){
      const p=root().querySelector(`[data-path="pulses_per_revolution.${a}"]`),m=root().querySelector(`[data-path="mm_per_revolution.${a}"]`),o=root().querySelector(`[data-derived="${a}"]`);
      if(p&&m&&o){const value=number(p)/number(m);o.textContent=Number.isFinite(value)&&value>0?`${Number(value.toFixed(6))} Impulse / mm`:'Skalierung prüfen';}
    }
  }
  function updateButtons(){
    el('settings-save').disabled=!loaded||!!staleDraft||!dirty||!connection.canSave||saving;
    el('settings-revert').disabled=!dirty||saving;el('settings-reload').disabled=loading||saving||!canRead();
    root().querySelectorAll('input,select').forEach(input=>input.disabled=!loaded||!!staleDraft||!canEdit()||saving||fixedNativeParameter(input.dataset.path));
    if(!connection.connected)el('settings-status').textContent='Keine aktuelle Verbindung';
    else if(saving)el('settings-status').textContent='Parameter werden gespeichert …';
    else if(staleDraft)el('settings-status').textContent=staleDraft==='revision'?'Parameter inzwischen geändert · lokale Eingaben vor dem Neuladen verwerfen':'Steuerung neu verbunden · bisherige Änderungen verwerfen';
    else if(loading)el('settings-status').textContent='Parameter werden geladen …';
    else if(dirty)el('settings-status').textContent='Ungespeicherte Änderungen · bleiben beim Bereichswechsel erhalten'+(readError?' · geladener Stand nicht bestätigt':'');
    else if(readError)el('settings-status').textContent=record?'Neuladen fehlgeschlagen · angezeigter Stand nicht bestätigt':'Parameter konnten nicht geladen werden';
    else if(record)el('settings-status').textContent=record.pending?'Gespeichert · Konfiguration noch nicht übernommen':record.restart_required?'Gespeichert · Serverneustart ausstehend':'Parameter entsprechen dem laufenden Stand';
    el('settings-status').classList.toggle('unsaved-warning',el('settings-status').textContent.startsWith('Ungespeicherte Änderungen'));
    if(loaded&&!dirty&&!saving&&!loading&&!feedbackError)feedback(saveReceipt?.revision===record?.revision?savedText():canEdit()?'': 'Nur Anzeige · Speichern erfordert Bedienhoheit, Stillstand und ausgeschaltete Ausgänge.');
  }
  async function load(){
    if(!machineSelected()||!canRead()||loading||saving||dirty||staleDraft)return;refreshPending=false;loading=true;attempted=true;const generation=++requestGeneration,draft=draftGeneration;updateButtons();
    try{const next=await rpc('settings_read');if(generation!==requestGeneration||draft!==draftGeneration||dirty)return;record=next;loaded=true;dirty=false;readError=null;if(saveReceipt?.revision!==record.revision)saveReceipt=null;render();feedback(saveReceipt?savedText():'');}
    catch(error){if(generation===requestGeneration){readError=error.message||'Parameter konnten nicht geladen werden.';feedback(readError,true);}}
    finally{if(generation===requestGeneration){loading=false;updateButtons();if(refreshPending&&!dirty&&(connection.page===undefined||connection.page==='settings'))load();}}
  }
  async function save(event){
    event.preventDefault();if(!loaded||staleDraft||!dirty||!connection.canSave||saving)return;
    const values=copy(record.values);
    for(const input of root().querySelectorAll('[data-path]')){
      if(input.dataset.path==='homing.order'){set(values,input.dataset.path,input.value.split(''));continue;}
      const value=number(input);
      if(!input.value.trim()||!Number.isFinite(value)){feedback('Bitte eine gültige Zahl eingeben.');input.focus();return;}
      set(values,input.dataset.path,value);
    }
    const operation={id:++saveSequence,draft:draftGeneration,connection:connectionGeneration,invalidated:false,
      raw:Array.from(root().querySelectorAll('[data-path]'),input=>[input.dataset.path,input.value])};
    pendingSave=operation;saving=true;saveReceipt=null;requestGeneration++;updateButtons();
    try{
      const next=await rpc('settings_save',{values,revision:record.revision});
      if(pendingSave!==operation)return;
      if(operation.connection!==connectionGeneration)throw Error('Speicherbestätigung nach Verbindungswechsel verworfen. Gespeicherten Stand neu laden.');
      if(next?.commit&&next.commit.committed!==true)throw Error('Speicherung nicht bestätigt.');
      if(!next||typeof next.revision!=='string'||!sameValues(values,next.values))throw Error('Speicherantwort gehört nicht zu den gesendeten Eingaben.');
      const raw=Array.from(root().querySelectorAll('[data-path]'),input=>[input.dataset.path,input.value]);
      const unchanged=operation.draft===draftGeneration&&sameValues(operation.raw,raw);
      record=operation.invalidated?{...next,active_values:null,pending:true}:next;saveReceipt={revision:next.revision};readError=null;
      dirty=!unchanged;staleDraft=dirty&&operation.invalidated?'controller':false;
      if(unchanged)render();
      feedback(unchanged?savedText():'Gespeichert · neuere lokale Änderungen sind noch ungespeichert.');
      if(operation.invalidated&&!dirty){loaded=false;attempted=false;refreshPending=true;}
    }catch(error){if(pendingSave===operation){
      if(operation.connection!==connectionGeneration){loaded=false;attempted=true;staleDraft=dirty?'controller':false;readError='Speicherausgang nach Verbindungswechsel nicht bestätigt.';}
      feedback(error.message||'Parameter konnten nicht gespeichert werden.',true);
    }}
    finally{if(pendingSave===operation){pendingSave=null;saving=false;updateButtons();}}
  }
  return {
    init({request,onGroupChange}){
      rpc=request;groupChanged=onGroupChange;
      network=mountNetworkSettings(request);
      el('settings-reload').onclick=()=>{if(dirty){feedback('Zuerst Änderungen speichern oder verwerfen.');return;}load();};
      el('settings-revert').onclick=()=>{draftGeneration++;saveReceipt=null;dirty=false;if(staleDraft){staleDraft=false;record=null;root().replaceChildren();load();}else{render();feedback('Änderungen verworfen.');}};
      el('settings-form').onsubmit=save;
      document.querySelectorAll('[data-settings-tab]').forEach(button=>button.onclick=()=>selectGroup(button));
      el('settings-back').onclick=()=>{
        el('settings-navigation-layout').dataset.detailOpen='false';
        updateNetwork();
        document.querySelectorAll('[data-settings-tab]').forEach(button=>{if(button.dataset.settingsTab===activeGroup)button.focus();});
      };
    },
    open(group){
      opened=true;
      if(group==='appearance'){selectGroup(el('settings-appearance-tab'));return;}
      groupChanged?.(activeGroup);
      updateNetwork();load();
    },
    update(next){
      const reconnect=!connection.connected&&next.connected;if(connection.connected&&!next.connected)connectionGeneration++;connection=next;
      if(typeof next.changeToken==='string'&&next.changeToken!==changeToken){
        const changed=changeToken!==null;changeToken=next.changeToken;
        if(changed&&record){
          if(dirty||saving){staleDraft='revision';feedback('Parameter wurden anderweitig geändert. Lokale Eingaben bleiben erhalten; Verwerfen lädt den aktuellen Stand.');}
          else refreshPending=true;
        }
      }
      updateNetwork();
      if(opened&&canRead()&&(next.page===undefined||next.page==='settings')&&!loading&&!staleDraft&&(!attempted||refreshPending||(reconnect&&!dirty)))load();updateButtons();
    },
    hasChanges(){return dirty||saving||!!network?.hasChanges();},
    invalidateController(){
      network?.invalidate();
      if(pendingSave)pendingSave.invalidated=true;
      requestGeneration++;loading=false;saving=!!pendingSave;loaded=false;attempted=false;changeToken=null;refreshPending=false;readError=null;staleDraft=dirty?'controller':false;
      if(!dirty){record=null;root().replaceChildren();feedback('Steuerung neu verbunden · Parameter werden neu geladen.');}
      else feedback(pendingSave?'Speichern läuft · Steuerung neu verbunden.':'Änderungen gehören zum vorherigen Steuerungsstand. Verwerfen, um aktuelle Parameter zu laden.');
      updateButtons();
    }
  };
})();


// Network persistence belongs to the current GUI session, outside motion control.
function mountNetworkSettings(request){
  const el=id=>document.getElementById(id);
  const form=el('settings-group-network');
  if(!form)return null;
  const load=el('network-load'),save=el('network-save');
  const fields=el('network-fields'),hostname=el('network-hostname'),mode=el('network-mode'),ssid=el('network-ssid');
  const replace=el('network-replace-password'),password=el('network-password'),passwordRow=el('network-password-row');
  const status=el('network-status');
  let view=null,connection={},visible=false,pending=false,dirty=false,attempted=false,generation=0;
  const ready=()=>visible&&connection.connected&&connection.readReady!==false;
  function updateFields(){
    load.disabled=pending||!ready();
    fields.hidden=!view;
    fields.disabled=pending||!ready()||!view?.editable||!connection.canSaveNetwork;
    save.disabled=fields.disabled||!dirty;
    passwordRow.hidden=!replace.checked;
  }
  function apply(next){
    view=next;
    hostname.value=next.hostname;
    ssid.value=next.ssid;
    mode.value=next.mode;
    replace.checked=false;
    password.value='';
    dirty=false;
  }
  function report(cleanup=false,committed=false){
    if(cleanup){status.textContent='Gespeichert · eine Sicherungskopie blieb auf der SD-Karte.';return;}
    if(view.restart_required)status.textContent='Aktiv nach Neustart · '+view.hostname+'.local';
    else if(committed)status.textContent='Netzwerkparameter gespeichert.';
    else status.textContent=view.editable?'':'Die Netzwerkeinstellungen sind nur lesbar.';
  }
  async function read(){
    if(pending||!ready())return;
    const current=generation;
    pending=true;attempted=true;status.textContent='Netzwerkparameter werden geladen …';updateFields();
    try{
      const next=await request('network_read');
      if(current===generation){apply(next);report();}
    }catch(error){
      if(current===generation){
        status.textContent=error.message;
        if(error.name==='AbortError')attempted=false;
      }
    }finally{pending=false;updateFields();}
  }
  load.onclick=()=>{void read();};
  form.onsubmit=async event=>{
    event.preventDefault();
    if(save.disabled)return;
    const data={hostname:hostname.value,ssid:ssid.value,mode:mode.value,revision:view.revision};
    if(replace.checked)data.password=password.value;
    const current=generation;
    let confirmed=false;
    pending=true;status.textContent='Netzwerkparameter werden gespeichert …';updateFields();
    try{
      const receipt=await request('network_save',data);
      confirmed=receipt.commit?.committed===true;
      if(!confirmed)throw Error('Speichern wurde nicht bestätigt. Bitte neu laden.');
      if(current===generation){
        view=null;dirty=false;replace.checked=false;password.value='';
        if(ready()){
          const next=await request('network_read');
          if(current===generation){apply(next);report(receipt.commit.cleanup_required,true);}
        }else {attempted=false;status.textContent='Netzwerkparameter gespeichert.';}
      }
    }catch(error){
      if(current===generation){
        status.textContent=confirmed?'Gespeichert · aktuellen Stand bitte neu laden.':error.message;
        if(confirmed)view=null;
      }
    }finally{pending=false;updateFields();}
  };
  function markEdited(){dirty=true;status.textContent='Ungespeicherte Änderungen';updateFields();}
  for(const input of [hostname,mode,ssid,password])input.oninput=markEdited;
  replace.onchange=()=>{if(!replace.checked)password.value='';markEdited();};
  return {
    update(next,shown){
      const entered=!visible&&shown;
      connection=next;visible=shown;updateFields();
      if(ready()&&(!attempted||(entered&&!dirty)))void read();
    },
    invalidate(){
      generation++;view=null;attempted=dirty=false;replace.checked=false;password.value='';updateFields();
    },
    hasChanges(){return dirty||pending;}
  };
}
