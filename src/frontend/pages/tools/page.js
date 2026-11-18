"use strict";
window.PipNcTools=(()=>{
  const el=id=>document.getElementById(id);
  const copy=value=>value==null?null:JSON.parse(JSON.stringify(value));
  const fields=['number','name','diameter','diameter_correction'];
  let rpc,record=null,draft=[],selectedKey=null,editingKey=null,key=0;
  let connection={connected:false,canSave:false},loaded=false,loading=false,saving=false,dirty=false,attempted=false;
  let staleDraft=false,requestGeneration=0,draftGeneration=0,connectionGeneration=0,pendingSave=null;
  const readNumber=value=>value.trim()===''?NaN:Number(value.trim().replace(',','.'));
  const fmt=value=>Number.isFinite(value)?Number(value.toFixed(6)).toString():'—';
  const feedback=(text,error=false)=>{const node=el('tools-feedback');node.textContent=text;node.classList.toggle('tool-error',error);};
  const current=()=>draft.find(row=>row.key===editingKey);
  const canEdit=()=>connection.connected&&(connection.canEdit??connection.canSave);
  function changed(){draftGeneration++;dirty=true;feedback('');renderList();derived();updateButtons();}
  function setRecord(value,notify=true){
    record=copy(value);delete record.commit;draft=record.tools.map(tool=>({key:++key,...Object.fromEntries(fields.map(field=>[field,String(tool[field])]))}));
    selectedKey=draft.find(row=>readNumber(row.number)===record.selected_tool)?.key??null;
    editingKey=selectedKey??draft[0]?.key??null;dirty=false;loaded=true;
    renderList();renderEditor();updateButtons();
    if(notify)window.dispatchEvent(new CustomEvent('pipnc:tools-changed',{detail:copy(record)}));
  }
  function renderList(){
    const list=el('tools-list');list.replaceChildren();
    if(!draft.length){
      const empty=document.createElement('p');empty.className='tool-empty';
      empty.textContent=loaded?'Noch keine Werkzeuge gespeichert.':'Werkzeuge werden geladen …';list.append(empty);
    }
    for(const row of draft){
      const button=document.createElement('button');button.type='button';button.className='tool-list-item';
      button.dataset.toolKey=row.key;button.classList.toggle('selected',row.key===editingKey);
      button.setAttribute('aria-pressed',String(row.key===editingKey));
      const number=document.createElement('b');number.textContent=Number.isInteger(readNumber(row.number))?'T'+row.number:'T?';
      const name=document.createElement('span');name.textContent=row.name.trim()||'Neues Werkzeug';
      const diameter=document.createElement('small');diameter.textContent='Ø '+fmt(readNumber(row.diameter)+readNumber(row.diameter_correction));
      const marker=document.createElement('span');marker.className='tool-selection-marker';marker.textContent=row.key===selectedKey?'●':'';
      marker.setAttribute('aria-label',row.key===selectedKey?'Für Programme ausgewählt':'');
      button.append(number,name,diameter,marker);
      button.onclick=()=>{editingKey=row.key;renderList();renderEditor();updateButtons();};list.append(button);
    }
  }
  function derived(){
    const row=current(),result=el('tool-effective');
    if(row){
      const diameter=readNumber(row.diameter),correction=readNumber(row.diameter_correction),effective=diameter+correction;
      result.textContent=Number.isFinite(effective)&&effective>0?`Ø ${fmt(effective)} mm`:'—';
    }else result.textContent='—';
  }
  function renderEditor(){
    const row=current();el('tool-editor').hidden=!row;el('tool-editor-empty').hidden=Boolean(row);
    for(const name of fields)el('tool-'+name).value=row?.[name]??'';
    derived();
  }
  function updateButtons(){
    if(!el('tools-save'))return;
    const editable=loaded&&!staleDraft&&canEdit()&&!loading&&!saving,row=current();
    const capacity=connection.nativePolicy?100:200;
    el('tools-add').disabled=!editable||draft.length>=capacity;
    el('tools-save').disabled=!editable||!connection.canSave||!dirty;
    el('tools-revert').disabled=!dirty||loading||saving;
    el('tools-reload').disabled=!connection.connected||connection.readReady===false||loading||saving;
    el('tools-form').querySelectorAll('input').forEach(input=>input.disabled=!editable||!row);
    el('tool-remove').disabled=!editable||!row;
    el('tool-use').disabled=!editable||!row||row.key===selectedKey;
    el('tool-free').disabled=!editable||selectedKey===null;
    el('tools-list').querySelectorAll('button').forEach(button=>button.disabled=loading||saving);
    el('tools-save').textContent=saving?'Speichert …':'Speichern';
    el('tools-status').textContent=!connection.connected?'Keine aktuelle Verbindung':staleDraft?'Adapter gewechselt · bisherige Änderungen verwerfen':loading?'Werkzeuge werden geladen …':
      !loaded?'Werkzeugdaten nicht geladen':draft.length>capacity?draft.length+' vorhandene Werkzeuge · neue Einträge möglich unter '+capacity+' Werkzeugen.':'';
    el('tools-readonly').hidden=!loaded||canEdit();
  }
  async function load(){
    if(!rpc||loading||saving||staleDraft||!connection.connected||connection.readReady===false)return;
    loading=true;attempted=true;const generation=++requestGeneration;updateButtons();
    try{const next=await rpc('tools_read');if(generation!==requestGeneration)return;setRecord(next);feedback('');}
    catch(error){if(generation===requestGeneration)feedback(error.message||'Werkzeuge konnten nicht geladen werden.',true);}
    finally{if(generation===requestGeneration){loading=false;updateButtons();}}
  }
  function values(){
    const numbers=new Set();
    const tools=draft.map(row=>{
      const number=readNumber(row.number),name=row.name.trim(),diameter=readNumber(row.diameter),correction=readNumber(row.diameter_correction);
      if(!Number.isInteger(number)||number<1||number>9999)throw new Error('Werkzeugnummer: ganze Zahl von1 bis9999 eingeben.');
      if(numbers.has(number))throw new Error(`Werkzeugnummer T${number} ist doppelt.`);numbers.add(number);
      if(!name||name.length>80||/[\x00-\x1f\x7f]/.test(name))throw new Error(`T${number}: Namen mit1 bis80 Zeichen eingeben.`);
      if(!Number.isFinite(diameter)||diameter<.001||diameter>1000)throw new Error(`T${number}: Durchmesser von0.001 bis1000mm eingeben.`);
      if(!Number.isFinite(correction)||correction< -10||correction>10)throw new Error(`T${number}: Durchmesserkorrektur von−10 bis+10mm eingeben.`);
      if(diameter+correction<.001||diameter+correction>1000)throw new Error(`T${number}: wirksamer Durchmesser muss0.001 bis1000mm betragen.`);
      return {number,name,diameter,diameter_correction:correction};
    });
    return {tools,selected_tool:selectedKey===null?null:readNumber(draft.find(row=>row.key===selectedKey).number),revision:record.revision};
  }
  async function save(event){
    event.preventDefault();if(!loaded||staleDraft||!dirty||!connection.canSave||loading||saving)return;
    let data;try{data=values();}catch(error){feedback(error.message,true);return;}
    const operation={draft:draftGeneration,connection:connectionGeneration,invalidated:false};pendingSave=operation;saving=true;requestGeneration++;updateButtons();
    try{
      const next=await rpc('tools_save',data);if(pendingSave!==operation)return;
      if(operation.connection!==connectionGeneration)throw Error('Speicherausgang nach Verbindungswechsel nicht bestätigt.');
      if(next?.commit&&next.commit.committed!==true)throw Error('Speicherung nicht bestätigt.');
      const canonical=rows=>rows?.map(row=>Object.fromEntries(fields.map(field=>[field,row[field]]))).sort((a,b)=>a.number-b.number);
      if(typeof next?.revision!=='string'||next.selected_tool!==data.selected_tool||JSON.stringify(canonical(next.tools))!==JSON.stringify(canonical(data.tools)))throw Error('Speicherbeleg passt nicht zu den gesendeten Werkzeugdaten.');
      const unchanged=operation.draft===draftGeneration;
      if(operation.invalidated){
        loaded=false;attempted=false;dirty=!unchanged;staleDraft=dirty;
        feedback(dirty?'Neuere Werkzeugänderungen sind noch ungespeichert.':'Werkzeugstand neu laden.');
      }else if(unchanged){setRecord(next);feedback(connection.nativePolicy?'':'Werkzeuge und Programmauswahl gespeichert.');}
      else{record=copy(next);delete record.commit;dirty=true;feedback('Neuere Werkzeugänderungen sind noch ungespeichert.');}
    }catch(error){if(pendingSave===operation)feedback(error.message||'Werkzeuge konnten nicht gespeichert werden.',true);}
    finally{if(pendingSave===operation){pendingSave=null;saving=false;updateButtons();}}
  }
  return {
    init({request}){
      if(rpc)return;rpc=request;
      el('tools-view').innerHTML=`<form id="tools-form" novalidate><div class="tools-layout"><section><div class="card-head"><h2>Werkzeuge</h2></div><div id="tools-list" class="tool-list"></div><button id="tools-add" type="button">+ Werkzeug</button></section>
        <section><div class="card-head"><h2>Werkzeugdaten</h2></div><p id="tool-editor-empty" class="tool-empty">Werkzeug auswählen oder hinzufügen.</p><div id="tool-editor" hidden><div class="tool-fields">
        <label>Nummer · T<input id="tool-number" inputmode="numeric" autocomplete="off" aria-label="Werkzeugnummer"></label><label class="tool-name">Name<input id="tool-name" maxlength="80" autocomplete="off" aria-label="Werkzeugname"></label>
        <label>Durchmesser · mm<input id="tool-diameter" inputmode="decimal" autocomplete="off" aria-label="Werkzeugdurchmesser in Millimetern"></label><label>Ø-Korrektur ± · mm<input id="tool-diameter_correction" inputmode="decimal" autocomplete="off" aria-label="Durchmesserkorrektur in Millimetern"></label>
        <div class="tool-effective"><span>Wirksamer Durchmesser</span><output id="tool-effective">—</output></div></div><div class="button-row tool-actions"><button id="tool-use" type="button">Für Programme wählen</button><button id="tool-remove" type="button">Entfernen</button></div></div>
        <p class="tool-help">Die Korrektur verändert nur den Durchmesser. Den Z-Bezug nach einem Werkzeugwechsel separat festlegen.</p><button id="tool-free" type="button">Freie Durchmessereingabe</button><p class="tool-help">Auswahl für die Programmerzeugung · kein ausgeführter Werkzeugwechsel.</p></section></div>
        <div class="page-toolbar tool-footer"><div><p id="tools-status" role="status"></p><p id="tools-feedback" role="status" aria-live="polite"></p><small id="tools-readonly" hidden>Nur Anzeige · Speichern erfordert Bedienhoheit und Stillstand bei ausgeschalteten Ausgängen.</small></div><div class="button-row"><button id="tools-reload" type="button">Neu laden</button><button id="tools-revert" type="button" disabled>Verwerfen</button><button id="tools-save" type="submit" disabled>Speichern</button></div></div></form>`;
      for(const name of fields){
        el('tool-'+name).addEventListener('input',event=>{const row=current();if(!row)return;row[name]=event.target.value;changed();});
        el('tool-'+name).addEventListener('focus',event=>event.target.select());
      }
      el('tools-add').onclick=()=>{
        const used=new Set(draft.map(row=>readNumber(row.number)));let number=1;while(used.has(number))number++;
        const row={key:++key,number:String(number),name:'',diameter:'',diameter_correction:'0'};
        draft.push(row);editingKey=row.key;changed();renderEditor();el('tool-name').focus();
      };
      el('tool-remove').onclick=()=>{draft=draft.filter(row=>row.key!==editingKey);if(selectedKey===editingKey)selectedKey=null;editingKey=draft[0]?.key??null;changed();renderEditor();};
      el('tool-use').onclick=()=>{selectedKey=editingKey;changed();};
      el('tool-free').onclick=()=>{selectedKey=null;changed();};
      el('tools-reload').onclick=()=>{if(dirty){feedback('Zuerst Änderungen speichern oder verwerfen.');return;}load();};
      el('tools-revert').onclick=()=>{if(staleDraft){dirty=false;staleDraft=false;record=null;draft=[];editingKey=selectedKey=null;renderList();renderEditor();load();}else{setRecord(record,false);feedback('Änderungen verworfen.');}};
      el('tools-form').onsubmit=save;
      renderList();renderEditor();updateButtons();
    },
    open(){if(connection.connected&&!loaded&&!loading&&!attempted&&!staleDraft)load();},
    update(next){const reconnect=!connection.connected&&next.connected;if(connection.connected&&!next.connected)connectionGeneration++;connection=next;if(rpc&&next.connected&&next.readReady!==false&&!loading&&!saving&&!staleDraft&&(!attempted||(reconnect&&!dirty)))load();updateButtons();},
    selection(){return loaded&&!staleDraft?copy(record?.tools.find(tool=>tool.number===record.selected_tool)??null):null;},
    snapshot(){return loaded&&!staleDraft?copy(record):null;},
    hasChanges(){return dirty||saving;},
    invalidateController(){
      if(pendingSave)pendingSave.invalidated=true;
      requestGeneration++;loaded=false;loading=false;saving=!!pendingSave;attempted=false;staleDraft=dirty;
      if(!dirty){record=null;draft=[];editingKey=selectedKey=null;}
      if(rpc){renderList();renderEditor();feedback(dirty?'Änderungen gehören zum vorherigen Adapter. Verwerfen, um aktuelle Werkzeuge zu laden.':'Adapter gewechselt · Werkzeuge werden neu geladen.',dirty);updateButtons();}
      window.dispatchEvent(new CustomEvent('pipnc:tools-changed',{detail:null}));
    }
  };
})();
