// Actual standalone SD file module, mocked DOM/RPC only; no real files/network.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext} from 'node:vm';
import {test} from 'node:test';
const source=readFileSync(new URL('../../src/frontend/pages/programs/files.js',import.meta.url),'utf8');
const plain=value=>JSON.parse(JSON.stringify(value));
const flush=()=>new Promise(resolve=>setImmediate(resolve));
const load='gcode-sd-open',save='gcode-sd-save',reload='gcode-sd-refresh',feedback='gcode-sd-feedback';
const remove='gcode-sd-delete',confirmDelete='gcode-sd-confirm-delete',cancelDelete='gcode-sd-cancel-delete',deleteActions='gcode-sd-delete-confirmation';
function harness({writable=true,loadable=true,connected=true}={}){
  let text='(Unveränderter Entwurf)\r\nG1 X1 F300\n',canLoad=loadable,canSave=writable,writes=0;
  const calls=[],loaded=[];
  class Element{
    constructor(tag){this.tagName=tag.toUpperCase();this.children=[];this.dataset={};this.attributes={};this.handlers=new Map();this.value='';this.textContent='';this.className='';this.disabled=false;this.hidden=false;
      this.classList={toggle:(name,enabled)=>{writes++;const values=new Set(this.className.split(' ').filter(Boolean));if(enabled)values.add(name);else values.delete(name);this.className=[...values].join(' ');}};}
    append(...nodes){this.children.push(...nodes);}
    replaceChildren(...nodes){this.children=[...nodes];}
    setAttribute(key,value){writes++;this.attributes[key]=String(value);}
    addEventListener(type,handler){if(!this.handlers.has(type))this.handlers.set(type,[]);this.handlers.get(type).push(handler);}
    fire(type,values={}){const event={isTrusted:true,detail:0,pointerId:1,preventDefault(){},...values};for(const handler of this.handlers.get(type)??[])handler(event);}
    find(predicate){if(predicate(this))return this;for(const child of this.children){const found=child.find(predicate);if(found)return found;}return null;}
    focus(){document.activeElement=this;}
  }
  const host=new Element('section');host.id='files-view';
  const document={getElementById:id=>host.find(node=>node.id===id),createElement:tag=>new Element(tag),activeElement:null};
  const context=createContext({window:{},document,TextEncoder});runInContext(source,context);const api=context.window.PipNcProgramFiles;
  const connection={socket:1};let view={visible:false,connected,canSave:writable,controllerEpoch:'epoch-one',connection};
  function update(overrides={}){view={...view,...overrides};host.hidden=!view.visible;api.update(view);}
  const options={request:(action,data)=>new Promise((resolve,reject)=>calls.push({action,data:plain(data),resolve,reject})),getSource:()=>text,
    canLoad:()=>canLoad,canSave:()=>canSave,onLoad:value=>{loaded.push(plain(value));update({visible:false});}};
  api.init(options);update();
  const node=id=>document.getElementById(id);
  return {api,calls,loaded,host,node,options,connection,get writes(){return writes;},get focus(){return document.activeElement;},
    get text(){return text;},set text(value){text=value;},set canLoad(value){canLoad=value;},set canSave(value){canSave=value;},update,
    open(){update({visible:true});},close(){update({visible:false});},click(id,overrides={}){node(id).fire('click',overrides);},
    type(value){node('gcode-sd-name').value=value;node('gcode-sd-name').fire('input');},
    async listed(rows=[]){calls.at(-1).resolve({programs:rows});await flush();},
  };
}
const row=(name='Exact source.nc',extra={})=>({name,size_bytes:123,recovery_required:false,...extra});
test('mounts once without requests; opens just one list on entry and observer may load but not save',async()=>{
  const h=harness({writable:false});assert.equal(h.calls.length,0);assert.equal(h.node(load).disabled,true);
  const children=h.host.children.length;h.api.init(h.options);assert.equal(h.host.children.length,children);
  h.click(reload,{isTrusted:false});assert.equal(h.calls.length,0);
  h.open();h.open();assert.deepEqual(h.calls.map(call=>[call.action,call.data]),[['program_list',{}]]);
  await h.listed([row()]);h.type('Exact source.nc');assert.equal(h.node(save).disabled,true);h.click(load);assert.equal(h.calls[1].action,'program_load');
  h.calls[1].resolve({name:'Exact source.nc',source:'G1 X2 F300\r\n'});await flush();
  assert.deepEqual(h.loaded,[{name:'Exact source.nc',source:'G1 X2 F300\r\n'}]);assert.equal(h.host.hidden,true);
  assert.equal(h.calls.length,2,'No owner claim, mutation, auto compile or automatic start');
});
test('checks readiness on entry and asks the SD only on connection or deliberate refresh',async()=>{
  const h=harness({connected:false,loadable:false});h.open();assert.equal(h.calls.length,0);assert.equal(h.node(feedback).textContent,'Verbindung fehlt.');
  h.update({connected:true});assert.equal(h.calls.length,1);await h.listed([row()]);h.type('Exact source.nc');assert.equal(h.node(load).disabled,true);
  h.click(reload);assert.equal(h.calls.length,2);await h.listed([row()]);h.close();h.update({connection:{socket:2}});assert.equal(h.calls.length,2);
  h.open();assert.equal(h.calls.length,3);assert.equal(h.calls[2].action,'program_list');
});
test('loading never overwrites a changed editor or a throwing caller draft guard',async()=>{
  const h=harness();h.open();await h.listed([row()]);h.type('Exact source.nc');h.click(load);h.text='new draft';
  h.calls[1].resolve({name:'Exact source.nc',source:'stale file'});await flush();assert.deepEqual(h.loaded,[]);assert.equal(h.text,'new draft');
  assert.match(h.node(feedback).textContent,/inzwischen geändert/);assert.equal(h.host.hidden,false);
  const dirty=harness();dirty.options.onLoad=()=>{throw Error('Codezeilen-Änderung zuerst verwerfen.');};dirty.open();await dirty.listed([row()]);dirty.type('Exact source.nc');dirty.click(load);
  dirty.calls[1].resolve({name:'Exact source.nc',source:'new source'});await flush();assert.match(dirty.node(feedback).textContent,/Codezeilen-Änderung/);assert.equal(dirty.node('gcode-sd-name').value,'Exact source.nc');
});
test('socket/epoch/disconnect/navigation invalidate delayed list, load and save replies',async()=>{
  for(const phase of ['list','load','save'])for(const change of ['socket','epoch','disconnect','leave']){
    const h=harness();h.open();
    if(phase!=='list'){await h.listed([row()]);h.type(phase==='save'?'new file.ngc':'Exact source.nc');h.click(phase==='save'?save:load);}
    const old=h.calls.at(-1);
    if(change==='socket')h.update({connection:{socket:2}});
    if(change==='epoch')h.update({controllerEpoch:'epoch-two'});
    if(change==='disconnect')h.update({connected:false});
    if(change==='leave')h.close();
    old.resolve(phase==='list'?{programs:[row()]}:phase==='load'?{name:'Exact source.nc',source:'stale'}:{name:'new file.ngc',saved:true});await flush();
    assert.equal(h.host.hidden,change==='leave',`${phase}/${change}`);assert.deepEqual(h.loaded,[],`${phase}/${change}`);assert.match(h.text,/Unveränderter/);
    assert.doesNotMatch(h.node(feedback).textContent,/gespeichert/);
    assert.equal(h.host.find(node=>node.dataset.name==='Exact source.nc'),null);
  }
});
test('a newer page entry owns its list; old failures/results cannot overwrite it',async()=>{
  const h=harness();h.open();const old=h.calls[0];h.close();h.open();assert.equal(h.calls.length,2);
  h.calls[1].resolve({programs:[row('new.nc')]});await flush();old.reject(Error('old error'));await flush();
  assert.equal(h.node(feedback).textContent,'');h.type('new.nc');assert.equal(h.node(load).disabled,false);
  h.type('Exact source.nc');assert.equal(h.node(load).disabled,true);
});
test('save sends exact source/name only after explicit overwrite confirmation; no guessed extension',async()=>{
  const h=harness();const original=h.text;h.open();await h.listed([row()]);h.type('Exact source.nc');h.click(save);
  assert.equal(h.calls.length,1);assert.match(h.node(feedback).textContent,/ausdrücklich ersetzen/);assert.equal(h.node(save).textContent,'Jetzt überschreiben');
  h.click(save);assert.deepEqual(h.calls[1].data,{name:'Exact source.nc',source:original});assert.equal(h.calls[1].action,'program_save');
  h.calls[1].resolve({name:'Exact source.nc',saved:true});await flush();assert.match(h.node(feedback).textContent,/auf SD gespeichert/);assert.equal(h.text,original);assert.deepEqual(h.loaded,[]);
  h.type('no extension');assert.equal(h.node(save).disabled,true);h.click(save);assert.equal(h.calls.length,2);
  h.type('new.gcode');h.click(save);assert.deepEqual(h.calls[2].data,{name:'new.gcode',source:original});
});
test('save rejection preserves page, filename, source and concrete backend reason',async()=>{
  const h=harness();h.open();await h.listed();h.type('Own name.nc');const text=h.text;h.click(save);
  h.calls[1].reject(Error('Dateien nur bei geschlossenem Master.'));await flush();h.update();
  assert.equal(h.host.hidden,false);assert.equal(h.node('gcode-sd-name').value,'Own name.nc');assert.equal(h.text,text);
  assert.equal(h.node(feedback).textContent,'Dateien nur bei geschlossenem Master.');assert.equal(h.calls.length,2);assert.deepEqual(h.loaded,[]);
  h.update({canSave:false});assert.equal(h.node(feedback).textContent,'Dateien nur bei geschlossenem Master.');assert.equal(h.node(save).disabled,true);
});
test('delete needs its own confirmation and removes only the named row after the commit',async()=>{
  const h=harness();const text=h.text;h.open();await h.listed([row(),row('Keep.nc')]);h.type('Exact source.nc');
  h.click(remove);h.click(remove);
  assert.equal(h.calls.length,1);assert.equal(h.node(deleteActions).hidden,false);
  assert.match(h.node(feedback).textContent,/„Exact source\.nc“ von SD löschen/);
  h.click(cancelDelete);h.click(confirmDelete);assert.equal(h.calls.length,1);
  h.click(remove);h.click(confirmDelete);
  assert.deepEqual(h.calls.map(call=>[call.action,call.data]),[['program_list',{}],['program_delete',{name:'Exact source.nc'}]]);
  h.update({canSave:false,commitBlocked:true});
  h.calls[1].resolve({name:'Exact source.nc',commit:{committed:true}});await flush();
  assert.equal(h.host.find(node=>node.dataset.name==='Exact source.nc'),null);
  assert.ok(h.host.find(node=>node.dataset.name==='Keep.nc'));
  assert.equal(h.node('gcode-sd-name').value,'');assert.equal(h.node(deleteActions).hidden,true);
  assert.equal(h.text,text);assert.deepEqual(h.loaded,[]);
});
test('selection, access and list changes cancel a pending deletion',async()=>{
  for(const revoke of [h=>h.type('Keep.nc'),h=>{h.update({canSave:false});h.update({canSave:true});},
    h=>{h.update({commitBlocked:true});h.update({commitBlocked:false});},h=>h.click(reload),h=>h.close()]){
    const h=harness();h.open();await h.listed([row(),row('Keep.nc')]);h.type('Exact source.nc');h.click(remove);
    const pointer={pointerId:5,detail:1},confirm=h.node(confirmDelete);
    confirm.fire('pointerdown',pointer);revoke(h);confirm.fire('pointerup',pointer);confirm.fire('click',pointer);
    assert.ok(h.calls.every(call=>call.action==='program_list'));assert.equal(h.node(deleteActions).hidden,true);
  }
});
test('protected rows and unconfirmed delete replies stay in the list',async()=>{
  const h=harness({writable:false});h.open();await h.listed([row(),row('Protected.nc',{recovery_required:true})]);
  h.type('Exact source.nc');h.click(remove);assert.equal(h.calls.length,1);
  h.canSave=true;h.update({canSave:true});h.type('Protected.nc');
  assert.equal(h.node(remove).disabled,true);
  h.type('Exact source.nc');h.click(remove);h.click(confirmDelete);
  h.calls.at(-1).resolve({name:'Exact source.nc',deleted:true,commit:{committed:false}});await flush();
  assert.ok(h.host.find(node=>node.dataset.name==='Exact source.nc'));
  assert.match(h.node(feedback).textContent,/Löschung wurde nicht bestätigt/);
});
test('a submitted save survives its own UPDATING busy frame and idle frame before the receipt',async()=>{
  const h=harness();h.open();await h.listed();h.type('own-update.nc');const text=h.text;h.click(save);
  assert.equal(h.calls[1].action,'program_save');h.canSave=false;h.update({canSave:false});
  assert.equal(h.node(feedback).textContent,'Speichere SD-Datei …');assert.equal(h.node('gcode-sd-name').disabled,true);assert.equal(h.node(save).disabled,true);
  h.canSave=true;h.update({canSave:true});assert.equal(h.node(feedback).textContent,'Speichere SD-Datei …');
  h.calls[1].resolve({name:'own-update.nc',saved:true});await flush();
  assert.equal(h.node(feedback).textContent,'own-update.nc auf SD gespeichert.');assert.equal(h.node('gcode-sd-name').disabled,false);assert.equal(h.text,text);assert.equal(h.calls.length,2);
});
test('same-context ownership loss retains the accepted commit and still blocks later writes',async()=>{
  const h=harness();h.open();await h.listed();h.type('accepted.nc');h.click(save);
  h.canSave=false;h.update({canSave:false});h.text='newer draft';h.calls[1].resolve({name:'accepted.nc',saved:true});await flush();
  assert.equal(h.node(feedback).textContent,'accepted.nc auf SD gespeichert. Der Code wurde danach geändert.');
  assert.equal(h.text,'newer draft');assert.equal(h.node(save).disabled,true);
  h.click(save);h.open();assert.equal(h.calls.length,2);assert.deepEqual(h.loaded,[]);
  h.update({canSave:false});assert.match(h.node(feedback).textContent,/auf SD gespeichert/);
});
test('permission loss after a confirmed receipt retains the factual commit and still blocks writes',async()=>{
  const h=harness();h.open();await h.listed();h.type('committed.nc');h.click(save);
  h.calls[1].resolve({name:'committed.nc',saved:true});await flush();h.canSave=false;h.update({canSave:false});
  assert.equal(h.node(feedback).textContent,'committed.nc auf SD gespeichert.');assert.equal(h.node(save).disabled,true);h.click(save);assert.equal(h.calls.length,2);
});
test('submitted-save failures stay concrete during busy and a permission loss revokes overwrite confirmation',async()=>{
  const h=harness();h.open();await h.listed();h.type('failed.nc');h.click(save);
  h.canSave=false;h.update({canSave:false});h.calls[1].reject(Error('SD-Schreibfehler nach Übermittlung.'));await flush();
  assert.equal(h.node(feedback).textContent,'SD-Schreibfehler nach Übermittlung.');assert.equal(h.calls.length,2);
  const overwrite=harness();overwrite.open();await overwrite.listed([row()]);overwrite.type('Exact source.nc');overwrite.click(save);
  overwrite.canSave=false;overwrite.update({canSave:false});overwrite.canSave=true;overwrite.update({canSave:true});overwrite.click(save);
  assert.equal(overwrite.calls.length,1);assert.equal(overwrite.node(save).textContent,'Jetzt überschreiben');
});
test('filename/source changes invalidate an overwrite confirmation; post-save edits remain untouched',async()=>{
  const h=harness();h.open();await h.listed([row()]);h.type('Exact source.nc');h.click(save);h.text='edited source';h.click(save);
  assert.equal(h.calls.length,1,'Changed source requires a new explicit confirmation');h.click(save);assert.equal(h.calls[1].data.source,'edited source');
  h.text='newer draft';h.calls[1].resolve({name:'Exact source.nc',saved:true});await flush();assert.equal(h.text,'newer draft');assert.match(h.node(feedback).textContent,/danach geändert/);
});
test('recovery rows stay visible but blocked, unknown filenames and traversal are never sent',async()=>{
  const h=harness();h.open();await h.listed([row('broken.nc',{recovery_required:true})]);h.type('broken.nc');h.click(load);
  assert.equal(h.calls.length,1);const broken=h.host.find(node=>node.dataset.name==='broken.nc');assert.equal(broken.disabled,true);assert.match(broken.children[1].textContent,/gesperrt/);
  for(const name of ['broken.nc','../Network.ini','a/real.nc','trailing.nc ','tool..nc','nonascii-ä.nc','without-extension']){h.type(name);h.click(save);assert.equal(h.calls.length,1,name);}
});
test('malformed or wrong-file replies fail closed without adopting or claiming success',async()=>{
  for(const reply of [{programs:null},{programs:[row(),row()]},{programs:[row('../bad.nc')]},{programs:[row('bad.nc',{recovery_required:undefined})]}]){
    const h=harness();h.open();h.calls[0].resolve(reply);await flush();assert.equal(h.node(load).disabled,true);assert.match(h.node(feedback).textContent,/Ungültig/);
  }
  for(const reply of [{name:'wrong.nc',source:'wrong'},{name:'Exact source.nc',source:123},{name:'Exact source.nc',source:'a\0b'}]){
    const h=harness();h.open();await h.listed([row()]);h.type('Exact source.nc');h.click(load);h.calls[1].resolve(reply);await flush();assert.deepEqual(h.loaded,[]);assert.notEqual(h.node(feedback).textContent,'');
  }
});
test('loss of local guards blocks current operations; gate changes cannot fall through a held gesture',async()=>{
  const h=harness();h.open();await h.listed([row()]);h.type('Exact source.nc');h.click(load);h.canLoad=false;h.update();h.canLoad=true;h.update();
  h.calls[1].resolve({name:'Exact source.nc',source:'stale'});await flush();assert.deepEqual(h.loaded,[]);
  h.type('new.nc');const button=h.node(save),pointer={detail:1,pointerId:4};
  button.fire('pointerdown',pointer);h.update({canSave:false});h.update({canSave:true});button.fire('pointerup',pointer);button.fire('click',pointer);assert.equal(h.calls.length,2);
  button.fire('pointerdown',pointer);h.update();button.fire('pointerup',pointer);button.fire('click',pointer);assert.equal(h.calls.length,3,'Unchanged live updates do not cancel a normal gesture');
});
test('touch release selects and loads a file from CARD without focusing the filename',async()=>{
  const h=harness(),touch={detail:1,pointerId:7,pointerType:'touch'};
  const tap=button=>['pointerdown','pointerup','lostpointercapture','click'].forEach(type=>button.fire(type,touch));
  h.open();assert.equal(h.focus,null);assert.deepEqual(h.calls.map(call=>call.action),['program_list']);await h.listed([row()]);
  tap(h.host.find(element=>element.dataset.name==='Exact source.nc'));
  assert.equal(h.node('gcode-sd-name').value,'Exact source.nc');tap(h.node(load));
  assert.deepEqual(h.calls[1].data,{name:'Exact source.nc'});assert.equal(h.calls[1].action,'program_load');
});
test('early capture loss, cancellation and navigation after release cannot activate a button',async()=>{
  const h=harness(),touch={detail:1,pointerId:7,pointerType:'touch'};h.open();await h.listed([row()]);h.type('Exact source.nc');const button=h.node(load);
  for(const canceled of ['pointercancel','lostpointercapture']){
    button.fire('pointerdown',touch);button.fire(canceled,touch);button.fire('pointerup',touch);button.fire('click',touch);assert.equal(h.calls.length,1);
  }
  button.fire('pointerdown',touch);button.fire('pointerup',touch);button.fire('lostpointercapture',touch);h.close();h.open();await h.listed([row()]);button.fire('click',touch);
  assert.equal(h.calls.length,2);assert.equal(h.calls[1].action,'program_list');
});
test('size guard never truncates source and the page does not use a system popup',async()=>{
  const h=harness();h.text='ä'.repeat(262145);h.open();await h.listed();h.type('too-large.nc');h.click(save);
  assert.equal(h.calls.length,1);assert.match(h.node(feedback).textContent,/512 KiB/);assert.equal(h.text.length,262145);
  assert.doesNotMatch(source,/\b(?:prompt|confirm|alert)\s*\(/);assert.doesNotMatch(source,/program_start|program_compile|controller_start|fetch\s*\(/);
});
test('unchanged live gates do no cyclic list/DOM work or new requests',async()=>{
  const h=harness();h.open();await h.listed(Array.from({length:256},(_,index)=>row(`part-${index}.nc`)));h.type('part-0.nc');
  const before=h.writes;for(let i=0;i<100;i++)h.update();assert.equal(h.writes,before);assert.equal(h.calls.length,1);
  h.canLoad=false;h.update();assert(h.writes>before);assert.equal(h.node(load).disabled,true);
});
test('the local bulk channel blocks only commits and cannot discard the list or replay a press',async()=>{
  const h=harness();h.open();h.update({commitBlocked:true});assert.equal(h.node(save).disabled,true);await h.listed([row()]);h.type('Exact source.nc');assert.equal(h.node(load).disabled,false);h.type('new.nc');
  h.node(save).fire('pointerdown',{pointerId:9});h.update({commitBlocked:false});h.node(save).fire('pointerup',{pointerId:9});h.node(save).fire('click',{pointerId:9,detail:1});
  assert.equal(h.calls.length,1,'an earlier disabled press cannot become a write after channel recovery');h.click(save);assert.equal(h.calls.length,2);assert.equal(h.calls[1].action,'program_save');
});
test('a committed cleanup receipt is success even without a legacy saved flag and never duplicates the shared receipt notice',async()=>{
  const h=harness();h.open();await h.listed();h.type('new.nc');h.click(save);
  h.calls[1].resolve({name:'new.nc',commit:{committed:true,cleanup_required:true,message:{id:9010,params:{}}}});await flush();
  assert.equal(h.node(feedback).textContent,'');assert.equal(h.calls.length,2);assert.match(h.text,/Unveränderter/);assert.deepEqual(h.loaded,[]);
  h.close();h.open();await h.listed();h.type('not-saved.nc');h.click(save);
  h.calls.at(-1).resolve({name:'not-saved.nc',saved:true,commit:{committed:false,cleanup_required:false,message:null}});await flush();assert.match(h.node(feedback).textContent,/nicht bestätigt/);
});
