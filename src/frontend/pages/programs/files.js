"use strict";
// SD file UI only. The existing request/runtime guards remain authoritative.
window.PipNcProgramFiles=(()=>{
  let options=null,view={visible:false,connected:false,canSave:false,controllerEpoch:null,connection:null};
  let list,nameInput,feedback,loadButton,saveButton,deleteButton,refreshButton,deleteActions,confirmDelete;
  let rows=[],listed=false,busy=null,operation=0,presentation=0,confirmation=null,gateKey='';
  const source=()=>{try{const value=options?.getSource?.();return typeof value==='string'?value:null;}catch{return null;}};
  const permitted=kind=>{
    try{return view.visible&&view.connected&&typeof options?.request==='function'&&
      (kind==='list'||(kind==='load'?options.canLoad?.()===true:view.canSave&&options.canSave?.()===true));}
    catch{return false;}
  };
  const validName=name=>typeof name==='string'&&name.length<=96&&!name.includes('..')&&
    /^[a-z0-9][a-z0-9 ._-]*\.(nc|ngc|gcode)$/i.test(name);
  const entry=()=>rows.find(row=>row.name===nameInput.value);
  const changed=()=>{presentation++;};
  function note(text){feedback.textContent=text;feedback.hidden=!text;}
  function element(tag,className,text){
    const node=document.createElement(tag);if(className)node.className=className;
    if(text!==undefined)node.textContent=text;return node;
  }
  function action(button,guard,run){
    let press=null;
    button.addEventListener('pointerdown',event=>{
      press=event.isTrusted&&!button.disabled&&guard()?{id:event.pointerId,presentation}:null;
    });
    button.addEventListener('pointerup',event=>{
      if(event.isTrusted&&press&&press.id===event.pointerId)press.released=true;
    });
    button.addEventListener('pointercancel',event=>{if(press?.id===event.pointerId)press=null;});
    // Implicit touch capture is normally released after pointerup, before click.
    button.addEventListener('lostpointercapture',event=>{
      if(press&&press.id===event.pointerId&&!press.released)press=null;
    });
    button.addEventListener('click',event=>{
      const accepted=event.isTrusted&&!button.disabled&&guard()&&
        (event.detail===0||(press?.released&&press.presentation===presentation&&(event.pointerId==null||press.id===event.pointerId)));
      press=null;if(accepted)run();
    });
  }
  function render(){
    const ready=!busy&&permitted('list'),selected=entry();
    const writeReady=ready&&listed&&permitted('save')&&!view.commitBlocked;
    const canDelete=writeReady&&selected&&!selected.recovery_required;
    const deleting=confirmation?.kind==='delete';
    nameInput.disabled=!ready;
    refreshButton.disabled=!ready;
    loadButton.disabled=!ready||!listed||!permitted('load')||!selected||selected.recovery_required;
    saveButton.disabled=!writeReady||!validName(nameInput.value)||selected?.recovery_required===true;
    saveButton.textContent=confirmation?.kind==='save'?'Jetzt überschreiben':'Speichern';
    deleteButton.disabled=!canDelete||deleting;
    deleteActions.hidden=!deleting;
    confirmDelete.disabled=!canDelete||!deleting||confirmation.name!==selected.name;
    for(let i=0;i<rows.length;i++){
      const row=rows[i],button=list.children[i];
      button.disabled=!ready||!listed||row.recovery_required;
      const selectedRow=row.name===nameInput.value;
      button.classList.toggle('selected',selectedRow);button.setAttribute('aria-pressed',String(selectedRow));
    }
  }
  function showRows(){
    list.replaceChildren();
    for(const row of rows){
      const button=element('button','gcode-sd-row');button.type='button';button.dataset.name=row.name;
      const title=element('strong',null,row.name);
      const detail=element('small',null,row.recovery_required?'Prüfung erforderlich · gesperrt':`${row.size_bytes} Byte`);
      button.append(title,detail);
      action(button,()=>listed&&!busy&&permitted('list')&&!row.recovery_required,()=>{
        nameInput.value=row.name;confirmation=null;changed();note('');render();
      });
      list.append(button);
    }
    if(listed&&!rows.length)list.append(element('p','minor','Keine Programme auf SD.'));
  }
  function current(token,kind){
    // A write can temporarily withdraw its own permission while in flight.
    return token===operation&&busy===kind&&permitted(kind==='load'?'load':'list');
  }
  async function refresh(){
    if(busy||!permitted('list'))return;
    const token=++operation;busy='list';listed=false;confirmation=null;changed();note('Lese SD-Dateiliste …');render();
    try{
      const result=await options.request('program_list',{});
      if(!current(token,'list'))return;
      if(!Array.isArray(result?.programs)||result.programs.length>256)throw Error('Ungültige SD-Dateiliste.');
      const seen=new Set();
      rows=result.programs.map(row=>{
        if(!row||!validName(row.name)||seen.has(row.name)||!Number.isSafeInteger(row.size_bytes)||row.size_bytes<0||
          typeof row.recovery_required!=='boolean')throw Error('Ungültiger Eintrag in der SD-Dateiliste.');
        seen.add(row.name);return {name:row.name,size_bytes:row.size_bytes,recovery_required:row.recovery_required};
      });
      listed=true;showRows();note('');
    }catch(error){if(current(token,'list'))note(error.message||'SD-Dateiliste konnte nicht gelesen werden.');}
    finally{if(token===operation){busy=null;changed();render();}}
  }
  async function submit(kind){
    const button={load:loadButton,save:saveButton,delete:confirmDelete}[kind];
    if(busy||button.disabled||!permitted(kind)||(kind!=='load'&&view.commitBlocked))return;
    const name=nameInput.value,selected=entry(),text=kind==='delete'?null:source();
    if(kind!=='delete'&&text===null){note('Aktueller Code ist nicht verfügbar.');return;}
    if(!validName(name)||selected?.recovery_required){note('Dateiname oder SD-Dateizustand ist ungültig.');return;}
    if(kind!=='save'&&!selected)return;
    if(kind==='delete'&&(confirmation?.kind!=='delete'||confirmation.name!==name))return;
    if(kind==='save'&&new TextEncoder().encode(text).length>524288){note('G-Code überschreitet 512 KiB.');return;}
    if(kind==='save'&&selected&&(confirmation?.kind!=='save'||confirmation.name!==name||confirmation.source!==text)){
      confirmation={kind,name,source:text};changed();note(`${name} ist vorhanden. Mit „Jetzt überschreiben“ ausdrücklich ersetzen.`);render();return;
    }
    const token=++operation;busy=kind;confirmation=null;changed();
    note({load:'Lade SD-Datei …',save:'Speichere SD-Datei …',delete:'Lösche SD-Datei …'}[kind]);render();
    try{
      const result=await options.request('program_'+kind,kind==='save'?{name,source:text}:{name});
      if(!current(token,kind))return;
      if(result?.name!==name)throw Error('SD-Antwort gehört zu einer anderen Datei.');
      if(kind==='load'){
        if(typeof result.source!=='string'||result.source.includes('\0')||new TextEncoder().encode(result.source).length>524288)
          throw Error('Ungültiger G-Code in der SD-Antwort.');
        if(source()!==text){note('Nicht übernommen · Code wurde inzwischen geändert.');return;}
        if(options.onLoad({name,source:result.source})===false){note('SD-Datei wurde nicht übernommen.');return;}
        if(current(token,kind))note('');
      }else if(kind==='delete'){
        if(result.commit?result.commit.committed!==true:result.deleted!==true)throw Error('SD-Löschung wurde nicht bestätigt.');
        rows=rows.filter(row=>row.name!==name);nameInput.value='';showRows();
        note(result.commit?'':`${name} von SD gelöscht.`);
      }else{
        if(result.commit?result.commit.committed!==true:result.saved!==true)throw Error('SD-Speicherung wurde nicht bestätigt.');
        const saved={name,size_bytes:new TextEncoder().encode(text).length,recovery_required:false};
        rows=rows.filter(row=>row.name!==name);rows.push(saved);showRows();
        note(result.commit?(source()!==text?'Code wurde nach dem Speichern geändert.':''):`${name} auf SD gespeichert.${source()!==text?' Der Code wurde danach geändert.':''}`);
      }
    }catch(error){if(current(token,kind))note(error.message||'SD-Datei konnte nicht verarbeitet werden.');}
    finally{if(token===operation){busy=null;changed();render();}}
  }
  function init(configuration){
    if(options||typeof configuration?.onLoad!=='function')return;
    const host=document.getElementById('files-view');if(!host)return;
    options=configuration;
    const heading=element('div','card-head'),title=element('h2',null,'SD-Dateien');title.id='gcode-sd-title';heading.append(title);
    host.setAttribute('aria-labelledby',title.id);
    const content=element('div','gcode-sd-content'),controls=element('div','gcode-sd-controls');
    const label=element('label',null,'Dateiname');nameInput=element('input');nameInput.id='gcode-sd-name';nameInput.type='text';
    nameInput.autocomplete='off';nameInput.spellcheck=false;nameInput.maxLength=96;nameInput.placeholder='Name mit .nc, .ngc oder .gcode';label.append(nameInput);
    const actions=element('div','gcode-sd-actions');
    loadButton=element('button',null,'Laden');loadButton.id='gcode-sd-open';loadButton.type='button';
    saveButton=element('button',null,'Speichern');saveButton.id='gcode-sd-save';saveButton.type='button';
    deleteButton=element('button',null,'Löschen');deleteButton.id='gcode-sd-delete';deleteButton.type='button';
    refreshButton=element('button',null,'Neu laden');refreshButton.id='gcode-sd-refresh';refreshButton.type='button';
    actions.append(loadButton,saveButton,deleteButton,refreshButton);controls.append(label,actions);
    list=element('div','gcode-sd-list');list.setAttribute('aria-label','Programme auf SD');
    feedback=element('p','gcode-sd-feedback');feedback.id='gcode-sd-feedback';feedback.setAttribute('role','status');note('');
    deleteActions=element('div','gcode-sd-actions');deleteActions.id='gcode-sd-delete-confirmation';
    confirmDelete=element('button',null,'Jetzt löschen');confirmDelete.id='gcode-sd-confirm-delete';confirmDelete.type='button';
    confirmDelete.setAttribute('aria-describedby',feedback.id);
    const cancelDelete=element('button',null,'Abbrechen');cancelDelete.id='gcode-sd-cancel-delete';cancelDelete.type='button';
    deleteActions.append(cancelDelete,confirmDelete);
    content.append(controls,feedback,deleteActions,list);host.append(heading,content);
    action(loadButton,()=>permitted('load'),()=>void submit('load'));
    action(saveButton,()=>permitted('save'),()=>void submit('save'));
    action(deleteButton,()=>permitted('delete'),()=>{
      const name=nameInput.value;confirmation={kind:'delete',name};
      changed();note(`„${name}“ von SD löschen?`);render();
    });
    action(confirmDelete,()=>confirmation?.kind==='delete'&&permitted('delete'),()=>void submit('delete'));
    action(cancelDelete,()=>confirmation?.kind==='delete',()=>{confirmation=null;changed();note('');render();});
    action(refreshButton,()=>!busy&&permitted('list'),()=>void refresh());
    nameInput.addEventListener('input',()=>{confirmation=null;changed();note('');render();});
    render();
  }
  function update(next){
    if(!options)return;
    const previous=view;
    view={visible:next?.visible===true,connected:next?.connected===true,canSave:next?.canSave===true,commitBlocked:next?.commitBlocked===true,
      controllerEpoch:next?.controllerEpoch??null,connection:next?.connection??null};
    const nextGate=JSON.stringify([permitted('list'),permitted('load'),permitted('save'),view.commitBlocked]);
    const reset=previous.visible!==view.visible||previous.connected!==view.connected||previous.connection!==view.connection||previous.controllerEpoch!==view.controllerEpoch;
    if(!reset&&nextGate===gateKey)return;
    gateKey=nextGate;changed();
    if(reset){
      operation++;busy=null;rows=[];listed=false;confirmation=null;showRows();
      note(view.visible&&!view.connected?'Verbindung fehlt.':'');
      if(permitted('list')){void refresh();return;}
    }else{
      if((!permitted('save')||view.commitBlocked)&&confirmation){confirmation=null;note('');}
      if(busy==='load'&&!permitted('load')){operation++;busy=null;note('Dateizugriff nicht freigegeben.');}
    }
    render();
  }
  return {init,update};
})();
