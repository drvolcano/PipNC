// Actual standalone SD file module, mocked DOM/RPC only; no real files/network.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext} from 'node:vm';
import {test} from 'node:test';
const source=readFileSync(new URL('../../src/frontend/pages/programs/files.js',import.meta.url),'utf8');
const plain=value=>JSON.parse(JSON.stringify(value));
const flush=()=>new Promise(resolve=>setImmediate(resolve));
function harness({writable=true,loadable=true}={}){
  let text='(Unveränderter Entwurf)\r\nG1 X1 F300\n',canLoad=loadable,canSave=writable,writes=0;
  const calls=[],loaded=[];
  class Element{
    constructor(tag){this.tagName=tag.toUpperCase();this.children=[];this.parent=null;this.dataset={};this.attributes={};this.handlers=new Map();this.value='';this.textContent='';this.className='';this.disabled=false;this.hidden=false;
      this.classList={toggle:(name,enabled)=>{writes++;const values=new Set(this.className.split(' ').filter(Boolean));if(enabled)values.add(name);else values.delete(name);this.className=[...values].join(' ');}};}
    append(...nodes){for(const node of nodes){node.parent=this;this.children.push(node);}}
    prepend(...nodes){for(const node of nodes)node.parent=this;this.children.unshift(...nodes);}
    after(node){const index=this.parent.children.indexOf(this);node.parent=this.parent;this.parent.children.splice(index+1,0,node);}
    replaceChildren(...nodes){this.children=[];this.append(...nodes);}
    setAttribute(key,value){writes++;this.attributes[key]=String(value);}
    addEventListener(type,handler){if(!this.handlers.has(type))this.handlers.set(type,[]);this.handlers.get(type).push(handler);}
    fire(type,values={}){const event={isTrusted:true,detail:0,pointerId:1,preventDefault(){},...values};for(const handler of this.handlers.get(type)??[])handler(event);}
    find(predicate){if(predicate(this))return this;for(const child of this.children){const found=child.find(predicate);if(found)return found;}return null;}
    querySelector(selector){return this.find(node=>selector.startsWith('.')?node.className.split(' ').includes(selector.slice(1)):node.id===selector.slice(1));}
    focus(){document.activeElement=this;}
  }
  const host=new Element('div');host.id='gcode-view';const toolbar=new Element('div');toolbar.className='gcode-file-tools';host.append(toolbar);
  const document={getElementById:id=>host.find(node=>node.id===id),createElement:tag=>new Element(tag),activeElement:null};
  const context=createContext({window:{},document,TextEncoder});runInContext(source,context);const api=context.window.PipNcProgramFiles;
  const options={request:(action,data)=>new Promise((resolve,reject)=>calls.push({action,data:plain(data),resolve,reject})),getSource:()=>text,
    canLoad:()=>canLoad,canSave:()=>canSave,onLoad:value=>{loaded.push(plain(value));}};
  api.init(options);const connection={socket:1};let view={connected:true,canSave:writable,controllerEpoch:'epoch-one',connection};api.update(view);
  const node=id=>document.getElementById(id);
  return {api,calls,loaded,host,toolbar,node,options,connection,get writes(){return writes;},
    get text(){return text;},set text(value){text=value;},set canLoad(value){canLoad=value;},set canSave(value){canSave=value;},
    update(overrides={}){view={...view,...overrides};api.update(view);},
    click(id,overrides={}){node(id).fire('click',overrides);},
    type(value){node('gcode-sd-name').value=value;node('gcode-sd-name').fire('input');},
    async listed(rows=[]){calls.at(-1).resolve({programs:rows});await flush();},
  };
}
const row=(name='Exact source.nc',extra={})=>({name,size_bytes:123,recovery_required:false,...extra});
test('mounts once without requests; observer may explicitly read but cannot save',async()=>{
  const h=harness({writable:false});assert.equal(h.calls.length,0);assert.equal(h.node('gcode-sd-open').disabled,false);assert.equal(h.node('gcode-sd-save').disabled,true);
  h.api.init(h.options);assert.equal(h.toolbar.children.filter(node=>node.id==='gcode-sd-open').length,1);
  h.click('gcode-sd-open',{isTrusted:false});assert.equal(h.calls.length,0);
  h.click('gcode-sd-open');assert.deepEqual(h.calls.map(call=>[call.action,call.data]),[['program_list',{}]]);
  await h.listed([row()]);h.type('Exact source.nc');h.click('gcode-sd-submit');assert.equal(h.calls[1].action,'program_load');
  h.calls[1].resolve({name:'Exact source.nc',source:'G1 X2 F300\r\n'});await flush();
  assert.deepEqual(h.loaded,[{name:'Exact source.nc',source:'G1 X2 F300\r\n'}]);assert.equal(h.node('gcode-sd-picker').hidden,true);
  h.api.save();assert.equal(h.calls.length,2,'No owner claim, mutation, auto compile or automatic start');
});
test('loading never overwrites a changed editor or a throwing caller draft guard',async()=>{
  const h=harness();h.api.open();await h.listed([row()]);h.type('Exact source.nc');h.click('gcode-sd-submit');h.text='new draft';
  h.calls[1].resolve({name:'Exact source.nc',source:'stale file'});await flush();assert.deepEqual(h.loaded,[]);assert.equal(h.text,'new draft');
  assert.match(h.node('gcode-sd-feedback').textContent,/inzwischen geändert/);assert.equal(h.node('gcode-sd-picker').hidden,false);
  const dirty=harness();dirty.options.onLoad=()=>{throw Error('Codezeilen-Änderung zuerst verwerfen.');};dirty.api.open();await dirty.listed([row()]);dirty.type('Exact source.nc');dirty.click('gcode-sd-submit');
  dirty.calls[1].resolve({name:'Exact source.nc',source:'new source'});await flush();assert.match(dirty.node('gcode-sd-feedback').textContent,/Codezeilen-Änderung/);assert.equal(dirty.node('gcode-sd-name').value,'Exact source.nc');
});
test('socket/epoch/disconnect/close invalidate delayed list, load and save replies',async()=>{
  for(const phase of ['list','load','save'])for(const change of ['socket','epoch','disconnect','close']){
    const h=harness();if(phase==='save')h.api.save();else h.api.open();
    if(phase!=='list'){await h.listed([row()]);h.type(phase==='save'?'new file.ngc':'Exact source.nc');h.click('gcode-sd-submit');}
    if(change==='socket')h.update({connection:{socket:2}});
    if(change==='epoch')h.update({controllerEpoch:'epoch-two'});
    if(change==='disconnect')h.update({connected:false});
    if(change==='close')h.api.close();
    h.calls.at(-1).resolve(phase==='list'?{programs:[row()]}:phase==='load'?{name:'Exact source.nc',source:'stale'}:{name:'new file.ngc',saved:true});await flush();
    assert.equal(h.node('gcode-sd-picker').hidden,true,`${phase}/${change}`);assert.deepEqual(h.loaded,[],`${phase}/${change}`);assert.match(h.text,/Unveränderter/);
  }
});
test('a newer open owns its list; old failures/results cannot overwrite it',async()=>{
  const h=harness();h.api.open();const old=h.calls[0];h.api.close();h.api.open();assert.equal(h.calls.length,2);
  h.calls[1].resolve({programs:[row('new.nc')]});await flush();old.reject(Error('old error'));await flush();
  assert.equal(h.node('gcode-sd-feedback').textContent,'');h.type('new.nc');assert.equal(h.node('gcode-sd-submit').disabled,false);
  h.type('Exact source.nc');assert.equal(h.node('gcode-sd-submit').disabled,true);
});
test('save sends exact source/name only after explicit overwrite confirmation; no guessed extension',async()=>{
  const h=harness();const original=h.text;h.api.save();await h.listed([row()]);h.type('Exact source.nc');h.click('gcode-sd-submit');
  assert.equal(h.calls.length,1);assert.match(h.node('gcode-sd-feedback').textContent,/ausdrücklich ersetzen/);assert.equal(h.node('gcode-sd-submit').textContent,'Jetzt überschreiben');
  h.click('gcode-sd-submit');assert.deepEqual(h.calls[1].data,{name:'Exact source.nc',source:original});assert.equal(h.calls[1].action,'program_save');
  h.calls[1].resolve({name:'Exact source.nc',saved:true});await flush();assert.match(h.node('gcode-sd-feedback').textContent,/auf SD gespeichert/);assert.equal(h.text,original);assert.deepEqual(h.loaded,[]);
  h.type('no extension');assert.equal(h.node('gcode-sd-submit').disabled,true);h.click('gcode-sd-submit');assert.equal(h.calls.length,2);
  h.type('new.gcode');h.click('gcode-sd-submit');assert.deepEqual(h.calls[2].data,{name:'new.gcode',source:original});
});
test('save rejection preserves dialog, filename, source and concrete backend reason',async()=>{
  const h=harness();h.api.save();await h.listed();h.type('Own name.nc');const text=h.text;h.click('gcode-sd-submit');
  h.calls[1].reject(Error('Dateien nur bei geschlossenem Master.'));await flush();h.update();
  assert.equal(h.node('gcode-sd-picker').hidden,false);assert.equal(h.node('gcode-sd-name').value,'Own name.nc');assert.equal(h.text,text);
  assert.equal(h.node('gcode-sd-feedback').textContent,'Dateien nur bei geschlossenem Master.');assert.equal(h.calls.length,2);assert.deepEqual(h.loaded,[]);
  h.update({canSave:false});assert.equal(h.node('gcode-sd-feedback').textContent,'Dateien nur bei geschlossenem Master.');
  assert.equal(h.node('gcode-sd-submit').disabled,true);
});
test('a submitted save survives its own UPDATING busy frame and idle frame before the receipt',async()=>{
  const h=harness();h.api.save();await h.listed();h.type('own-update.nc');const text=h.text;h.click('gcode-sd-submit');
  assert.equal(h.calls[1].action,'program_save');
  h.canSave=false;h.update({canSave:false});
  assert.equal(h.node('gcode-sd-feedback').textContent,'Speichere SD-Datei …');
  assert.equal(h.node('gcode-sd-name').disabled,true);assert.equal(h.node('gcode-sd-submit').disabled,true);
  h.canSave=true;h.update({canSave:true});
  assert.equal(h.node('gcode-sd-feedback').textContent,'Speichere SD-Datei …');
  h.calls[1].resolve({name:'own-update.nc',saved:true});await flush();
  assert.equal(h.node('gcode-sd-feedback').textContent,'own-update.nc auf SD gespeichert.');
  assert.equal(h.node('gcode-sd-name').disabled,false);assert.equal(h.text,text);assert.equal(h.calls.length,2);
});
test('same-context ownership loss cannot hide an accepted commit or permit another write',async()=>{
  const h=harness();h.api.save();await h.listed();h.type('accepted.nc');h.click('gcode-sd-submit');
  h.canSave=false;h.update({canSave:false});h.text='newer draft';
  h.calls[1].resolve({name:'accepted.nc',saved:true});await flush();
  assert.equal(h.node('gcode-sd-feedback').textContent,'accepted.nc auf SD gespeichert. Der Code wurde danach geändert.');
  assert.equal(h.text,'newer draft');assert.equal(h.node('gcode-sd-submit').disabled,true);
  h.click('gcode-sd-submit');h.api.save();assert.equal(h.calls.length,2);assert.deepEqual(h.loaded,[]);
  h.update({canSave:false});assert.match(h.node('gcode-sd-feedback').textContent,/auf SD gespeichert/);
});
test('permission loss after a confirmed receipt retains the factual commit and still blocks writes',async()=>{
  const h=harness();h.api.save();await h.listed();h.type('committed.nc');h.click('gcode-sd-submit');
  h.calls[1].resolve({name:'committed.nc',saved:true});await flush();
  h.canSave=false;h.update({canSave:false});
  assert.equal(h.node('gcode-sd-feedback').textContent,'committed.nc auf SD gespeichert.');
  assert.equal(h.node('gcode-sd-submit').disabled,true);h.click('gcode-sd-submit');assert.equal(h.calls.length,2);
});
test('submitted-save failures stay concrete during busy; list/overwrite admission still requires permission',async()=>{
  const h=harness();h.api.save();await h.listed();h.type('failed.nc');h.click('gcode-sd-submit');
  h.canSave=false;h.update({canSave:false});h.calls[1].reject(Error('SD-Schreibfehler nach Übermittlung.'));await flush();
  assert.equal(h.node('gcode-sd-feedback').textContent,'SD-Schreibfehler nach Übermittlung.');assert.equal(h.calls.length,2);
  const listing=harness();listing.api.save();listing.canSave=false;listing.update({canSave:false});listing.canSave=true;listing.update({canSave:true});
  listing.calls[0].resolve({programs:[row()]});await flush();listing.type('Exact source.nc');assert.equal(listing.node('gcode-sd-submit').disabled,true);assert.equal(listing.calls.length,1);
  const overwrite=harness();overwrite.api.save();await overwrite.listed([row()]);overwrite.type('Exact source.nc');overwrite.click('gcode-sd-submit');
  overwrite.canSave=false;overwrite.update({canSave:false});overwrite.click('gcode-sd-submit');assert.equal(overwrite.calls.length,1);
});
test('filename/source changes invalidate an overwrite confirmation; post-save edits remain untouched',async()=>{
  const h=harness();h.api.save();await h.listed([row()]);h.type('Exact source.nc');h.click('gcode-sd-submit');h.text='edited source';h.click('gcode-sd-submit');
  assert.equal(h.calls.length,1,'Changed source requires a new explicit confirmation');h.click('gcode-sd-submit');assert.equal(h.calls[1].data.source,'edited source');
  h.text='newer draft';h.calls[1].resolve({name:'Exact source.nc',saved:true});await flush();assert.equal(h.text,'newer draft');assert.match(h.node('gcode-sd-feedback').textContent,/danach geändert/);
});
test('recovery rows stay visible but blocked, unknown filenames and traversal are never sent',async()=>{
  const h=harness();h.api.open();await h.listed([row('broken.nc',{recovery_required:true})]);h.type('broken.nc');h.click('gcode-sd-submit');
  assert.equal(h.calls.length,1);const broken=h.node('gcode-sd-picker').find(node=>node.dataset.name==='broken.nc');assert.equal(broken.disabled,true);assert.match(broken.children[1].textContent,/gesperrt/);
  h.api.save();await h.listed([row('broken.nc',{recovery_required:true})]);
  for(const name of ['broken.nc','../Network.ini','a/real.nc','trailing.nc ','tool..nc','nonascii-ä.nc','without-extension']){h.type(name);h.click('gcode-sd-submit');assert.equal(h.calls.length,2,name);}
});
test('malformed or wrong-file replies fail closed without adopting or claiming success',async()=>{
  for(const reply of [{programs:null},{programs:[row(),row()]},{programs:[row('../bad.nc')]},{programs:[row('bad.nc',{recovery_required:undefined})]}]){
    const h=harness();h.api.open();h.calls[0].resolve(reply);await flush();assert.equal(h.node('gcode-sd-submit').disabled,true);assert.match(h.node('gcode-sd-feedback').textContent,/Ungültig/);
  }
  for(const reply of [{name:'wrong.nc',source:'wrong'},{name:'Exact source.nc',source:123},{name:'Exact source.nc',source:'a\0b'}]){
    const h=harness();h.api.open();await h.listed([row()]);h.type('Exact source.nc');h.click('gcode-sd-submit');h.calls[1].resolve(reply);await flush();assert.deepEqual(h.loaded,[]);assert.notEqual(h.node('gcode-sd-feedback').textContent,'');
  }
});
test('loss of local guards blocks current operations; gate changes cannot fall through a held gesture',async()=>{
  const h=harness();h.api.open();await h.listed([row()]);h.type('Exact source.nc');h.click('gcode-sd-submit');h.canLoad=false;h.update();h.canLoad=true;h.update();
  h.calls[1].resolve({name:'Exact source.nc',source:'stale'});await flush();assert.deepEqual(h.loaded,[]);
  const button=h.node('gcode-sd-save');button.fire('pointerdown',{detail:1,pointerId:4});h.update({canSave:false});h.update({canSave:true});button.fire('click',{detail:1,pointerId:4});assert.equal(h.calls.length,2);
  button.fire('pointerdown',{detail:1,pointerId:4});h.update();button.fire('click',{detail:1,pointerId:4});assert.equal(h.calls.length,3,'Unchanged live updates do not cancel a normal gesture');
  h.api.close();button.fire('pointerdown',{detail:1,pointerId:4});button.fire('pointercancel');button.fire('click',{detail:1,pointerId:4});assert.equal(h.calls.length,3);
});
test('size/error/close paths never truncate source or use a system popup',async()=>{
  const h=harness();h.text='ä'.repeat(262145);h.api.save();await h.listed();h.type('too-large.nc');h.click('gcode-sd-submit');assert.equal(h.calls.length,1);assert.match(h.node('gcode-sd-feedback').textContent,/512 KiB/);
  h.node('gcode-sd-picker').fire('keydown',{key:'Escape'});assert.equal(h.node('gcode-sd-picker').hidden,true);assert.equal(h.text.length,262145);
  assert.doesNotMatch(source,/\b(?:prompt|confirm|alert)\s*\(/);assert.doesNotMatch(source,/program_delete|program_start|program_compile|controller_start|fetch\s*\(/);
});
test('unchanged live gates do no cyclic list/DOM work or new requests',async()=>{
  const h=harness();h.api.open();await h.listed(Array.from({length:256},(_,index)=>row(`part-${index}.nc`)));
  const before=h.writes;for(let i=0;i<100;i++)h.update();
  assert.equal(h.writes,before);assert.equal(h.calls.length,1);
  h.canLoad=false;h.update();assert(h.writes>before);assert.equal(h.node('gcode-sd-submit').disabled,true);
});
test('the local bulk channel blocks only commits and cannot discard the picker own in-flight list or replay a press',async()=>{
 const h=harness();h.api.save();h.update({commitBlocked:true});assert.equal(h.node('gcode-sd-save').disabled,true);await h.listed();h.type('new.nc');assert.equal(h.node('gcode-sd-submit').disabled,true);assert.equal(h.node('gcode-sd-picker').hidden,false);
 h.node('gcode-sd-submit').fire('pointerdown',{pointerId:9});h.update({commitBlocked:false});h.node('gcode-sd-submit').fire('click',{pointerId:9,detail:1});assert.equal(h.calls.length,1,'an earlier disabled press cannot become a write after channel recovery');
 h.click('gcode-sd-submit');assert.equal(h.calls.length,2);assert.equal(h.calls[1].action,'program_save');
});
test('a committed cleanup receipt is success even without a legacy saved flag and never duplicates the shared receipt notice',async()=>{
 const h=harness();h.api.save();await h.listed();h.type('new.nc');h.click('gcode-sd-submit');
 h.calls[1].resolve({name:'new.nc',commit:{committed:true,cleanup_required:true,message:{id:9010,params:{}}}});await flush();
 assert.equal(h.node('gcode-sd-feedback').textContent,'');assert.equal(h.calls.length,2);assert.deepEqual(h.loaded,[]);assert.match(h.text,/Unveränderter/);
 h.api.close();h.api.save();await h.listed();h.type('not-saved.nc');h.click('gcode-sd-submit');h.calls.at(-1).resolve({name:'not-saved.nc',saved:true,commit:{committed:false,cleanup_required:false,message:null}});await flush();assert.match(h.node('gcode-sd-feedback').textContent,/nicht bestätigt/);
});
