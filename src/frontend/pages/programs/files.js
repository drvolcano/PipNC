"use strict";
// SD file UI only. The existing request/runtime guards remain authoritative.
window.PipNcProgramFiles=(()=>{
  let options=null,view={connected:false,canSave:false,controllerEpoch:null,connection:null};
  let picker=null,toolbar=null,openButton=null,saveButton=null,list=null,nameInput=null,feedback=null,primary=null,refreshButton=null;
  let mode=null,rows=[],listed=false,busy=false,saveInFlight=false,operation=0,presentation=0,lastName='',overwrite=null,gateKey='',feedbackPersistent=false;
  const source=()=>{try{const value=options?.getSource?.();return typeof value==='string'?value:null;}catch{return null;}};
  const permitted=kind=>{
    try{return view.connected===true&&typeof options?.request==='function'&&
      (kind==='save'?view.canSave===true&&options.canSave?.()===true:options.canLoad?.()===true);}
    catch{return false;}
  };
  const validName=name=>typeof name==='string'&&name.length<=96&&!name.includes('..')&&
    /^[a-z0-9][a-z0-9 ._-]*\.(nc|ngc|gcode)$/i.test(name);
  const entry=()=>rows.find(row=>row.name===nameInput.value);
  const changed=()=>{presentation++;};
  function note(text,persistent=false){feedback.textContent=text;feedbackPersistent=persistent;}
  function element(tag,className,text){
    const node=document.createElement(tag);if(className)node.className=className;
    if(text!==undefined)node.textContent=text;return node;
  }
  function action(button,guard,run){
    let press=null;
    button.addEventListener('pointerdown',event=>{
      press=event.isTrusted&&!button.disabled&&guard()?{id:event.pointerId,presentation}:null;
    });
    for(const type of ['pointercancel','lostpointercapture'])button.addEventListener(type,()=>{press=null;});
    button.addEventListener('click',event=>{
      const accepted=event.isTrusted&&!button.disabled&&guard()&&
        (event.detail===0||(press&&press.presentation===presentation&&(event.pointerId==null||press.id===event.pointerId)));
      press=null;if(accepted)run();
    });
  }
  function render(){
    if(!picker)return;
    openButton.disabled=!permitted('open');saveButton.disabled=!permitted('save')||view.commitBlocked===true;
    picker.hidden=mode===null;
    if(!mode)return;
    picker.dataset.mode=mode;
    nameInput.disabled=busy;refreshButton.disabled=busy||!permitted(mode);
    const selected=entry(),canWrite=mode==='save'&&validName(nameInput.value)&&!selected?.recovery_required;
    primary.disabled=busy||!listed||!permitted(mode)||(mode==='save'&&view.commitBlocked===true)||(mode==='open'?!selected||selected.recovery_required:!canWrite);
    primary.textContent=mode==='open'?'Laden':overwrite?'Jetzt überschreiben':'Speichern';
    nameInput.setAttribute('aria-label',mode==='open'?'Dateiname auf SD laden':'Dateiname auf SD speichern');
    for(const button of list.children){
      const row=rows.find(value=>value.name===button.dataset.name);
      button.disabled=busy||!permitted(mode)||row?.recovery_required===true;
      const selectedRow=button.dataset.name===nameInput.value;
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
      action(button,()=>Boolean(mode)&&!busy&&permitted(mode)&&!row.recovery_required,()=>{
        nameInput.value=row.name;overwrite=null;changed();note('');render();
      });
      list.append(button);
    }
    if(!rows.length)list.append(element('p','minor','Keine Programme auf SD.'));
  }
  function current(token,kind){
    // A dispatched write's receipt is a fact, not a fresh write admission.
    // Its own UPDATING state may temporarily withdraw editing permission.
    return token===operation&&mode===kind&&(kind==='save'&&saveInFlight?view.connected===true:permitted(kind));
  }
  async function refresh(){
    if(!mode||busy||!permitted(mode))return;
    const kind=mode,token=++operation;busy=true;listed=false;overwrite=null;changed();note('Lese SD-Dateiliste …');render();
    try{
      const result=await options.request('program_list',{});
      if(!current(token,kind))return;
      if(!Array.isArray(result?.programs)||result.programs.length>256)throw Error('Ungültige SD-Dateiliste.');
      const seen=new Set();
      const incoming=result.programs.map(row=>{
        if(!row||!validName(row.name)||seen.has(row.name)||!Number.isSafeInteger(row.size_bytes)||row.size_bytes<0||
          typeof row.recovery_required!=='boolean')throw Error('Ungültiger Eintrag in der SD-Dateiliste.');
        seen.add(row.name);return {name:row.name,size_bytes:row.size_bytes,recovery_required:row.recovery_required};
      });
      rows=incoming;listed=true;showRows();note('');
    }catch(error){if(current(token,kind))note(error.message||'SD-Dateiliste konnte nicht gelesen werden.',true);}
    finally{if(token===operation){busy=false;changed();render();}}
  }
  async function submit(){
    if(!mode||busy||primary.disabled||!permitted(mode)||(mode==='save'&&view.commitBlocked===true))return;
    const kind=mode,name=nameInput.value,selected=entry(),text=source();
    if(text===null){note('Aktueller Code ist nicht verfügbar.',true);return;}
    if(!validName(name)||selected?.recovery_required){note('Dateiname oder SD-Dateizustand ist ungültig.',true);return;}
    if(kind==='open'&&!selected)return;
    if(kind==='save'&&new TextEncoder().encode(text).length>524288){note('G-Code überschreitet 512 KiB.',true);return;}
    if(kind==='save'&&selected&&(!overwrite||overwrite.name!==name||overwrite.source!==text)){
      overwrite={name,source:text};changed();note(`${name} ist vorhanden. Mit „Jetzt überschreiben“ ausdrücklich ersetzen.`);render();return;
    }
    const token=++operation;busy=true;saveInFlight=kind==='save';changed();note(kind==='open'?'Lade SD-Datei …':'Speichere SD-Datei …');render();
    try{
      const result=await options.request(kind==='open'?'program_load':'program_save',kind==='open'?{name}:{name,source:text});
      if(!current(token,kind))return;
      if(result?.name!==name)throw Error('SD-Antwort gehört zu einer anderen Datei.');
      if(kind==='open'){
        if(typeof result.source!=='string'||result.source.includes('\0')||new TextEncoder().encode(result.source).length>524288)
          throw Error('Ungültiger G-Code in der SD-Antwort.');
        if(source()!==text){note('Nicht übernommen · Code wurde inzwischen geändert.',true);return;}
        if(options.onLoad({name,source:result.source})===false){note('SD-Datei wurde nicht übernommen.',true);return;}
        lastName=name;close();
      }else{
        if(result.commit?result.commit.committed!==true:result.saved!==true)throw Error('SD-Speicherung wurde nicht bestätigt.');
        lastName=name;overwrite=null;
        const saved={name,size_bytes:new TextEncoder().encode(text).length,recovery_required:false};
        rows=rows.filter(row=>row.name!==name);rows.push(saved);showRows();
        note(result.commit?(source()!==text?'Code wurde nach dem Speichern geändert.':''):`${name} auf SD gespeichert.${source()!==text?' Der Code wurde danach geändert.':''}`,true);
      }
    }catch(error){if(current(token,kind))note(error.message||'SD-Datei konnte nicht verarbeitet werden.',true);}
    finally{if(token===operation){busy=false;saveInFlight=false;changed();render();}}
  }
  function close(){
    operation++;mode=null;busy=false;saveInFlight=false;overwrite=null;changed();render();
  }
  function show(kind){
    if(!picker||!permitted(kind))return;
    close();mode=kind;listed=false;rows=[];overwrite=null;nameInput.value=lastName;showRows();render();void refresh();nameInput.focus();
  }
  function init(configuration){
    if(options)return;
    const host=document.getElementById('gcode-view');toolbar=host?.querySelector('.gcode-file-tools');
    if(!host||!toolbar||typeof configuration?.onLoad!=='function')return;
    options=configuration;
    openButton=element('button',null,'Laden');openButton.id='gcode-sd-open';openButton.type='button';
    saveButton=element('button',null,'Speichern');saveButton.id='gcode-sd-save';saveButton.type='button';
    toolbar.prepend(openButton,saveButton);
    picker=element('section','gcode-sd-picker');picker.id='gcode-sd-picker';picker.hidden=true;
    picker.setAttribute('aria-labelledby','gcode-sd-title');
    const heading=element('div','gcode-sd-heading'),title=element('h3',null,'Dateien · SD');title.id='gcode-sd-title';
    const dismiss=element('button',null,'Schließen');dismiss.type='button';heading.append(title,dismiss);
    const label=element('label',null,'Dateiname');nameInput=element('input');nameInput.id='gcode-sd-name';nameInput.type='text';
    nameInput.autocomplete='off';nameInput.spellcheck=false;nameInput.maxLength=96;nameInput.placeholder='Name mit .nc, .ngc oder .gcode';label.append(nameInput);
    list=element('div','gcode-sd-list');list.setAttribute('aria-label','Programme auf SD');
    const actions=element('div','gcode-sd-actions');primary=element('button',null,'Laden');primary.type='button';primary.id='gcode-sd-submit';
    refreshButton=element('button',null,'Neu laden');refreshButton.type='button';refreshButton.id='gcode-sd-refresh';actions.append(primary,refreshButton);
    feedback=element('p','program-notice gcode-sd-feedback');feedback.id='gcode-sd-feedback';feedback.setAttribute('role','status');
    picker.append(heading,label,list,actions,feedback);toolbar.after(picker);
    action(openButton,()=>permitted('open'),()=>show('open'));action(saveButton,()=>permitted('save'),()=>show('save'));
    action(dismiss,()=>Boolean(mode),close);action(refreshButton,()=>Boolean(mode)&&!busy&&permitted(mode),()=>void refresh());
    action(primary,()=>Boolean(mode)&&!busy&&permitted(mode),()=>void submit());
    nameInput.addEventListener('input',()=>{overwrite=null;changed();note('');render();});
    picker.addEventListener('keydown',event=>{if(event.key==='Escape'){event.preventDefault();close();}});
    render();
  }
  function update(next){
    const previous=view;
    view={connected:next?.connected===true,canSave:next?.canSave===true,commitBlocked:next?.commitBlocked===true,controllerEpoch:next?.controllerEpoch??null,connection:next?.connection??null};
    const nextGate=JSON.stringify([permitted('open'),permitted('save'),view.commitBlocked]);
    if(!view.connected||previous.connection!==view.connection||previous.controllerEpoch!==view.controllerEpoch){gateKey=nextGate;close();return;}
    if(nextGate===gateKey)return;
    gateKey=nextGate;changed();
    if(mode&&!permitted(mode)&&!saveInFlight){operation++;busy=false;overwrite=null;if(!feedbackPersistent)note('Dateizugriff nicht freigegeben.');}
    render();
  }
  return {init,open:()=>show('open'),save:()=>show('save'),update,close};
})();
