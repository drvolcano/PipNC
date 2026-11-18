import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {createContext,runInContext} from 'node:vm';
import {installStatusText} from './helpers/status-text.mjs';
const managerSource=readFileSync(new URL('../../src/frontend/pages/programs/preview.js',import.meta.url),'utf8');
const workerSource=readFileSync(new URL('../../src/frontend/pages/programs/preview-worker.js',import.meta.url),'utf8');
const pageSource=readFileSync(new URL('../../src/frontend/pages/programs/page.js',import.meta.url),'utf8');
const key='a'.repeat(64),otherKey='b'.repeat(64),text='G18 G3 X1 Z2 K1 F100\n';
const input=()=>({source:text,document_key:key,compile_context:{preview_tool_diameter:2},preview_context:{tools:null,profile:{max_speed:100,acceleration:20}}});
const flush=()=>new Promise(resolve=>setImmediate(resolve));
function manager(){
  const workers=[],timers=new Map();let nextTimer=0;
  class Worker{
    constructor(url){this.url=url;this.messages=[];this.terminated=false;workers.push(this);}
    postMessage(message){this.messages.push(structuredClone(message));}
    terminate(){this.terminated=true;}
    reply(packet){this.onmessage({data:packet});}
  }
  const c=createContext({window:{},Worker,setTimeout:(fn)=>{const id=++nextTimer;timers.set(id,fn);return id;},clearTimeout:id=>timers.delete(id)});
  installStatusText(c);runInContext(managerSource,c);return {api:c.window.PipNcBrowserPreview,workers,timers};
}
test('manager has one latest-only job, never adopts replaced workers/IDs and reuses an idle worker',async()=>{
  const h=manager(),first=h.api.draw(input()),old=h.workers[0],oldId=old.messages[0].id;
  const second=h.api.draw(input()),active=h.workers[1],id=active.messages[0].id;
  assert.equal(await first,null);assert.equal(old.terminated,true);assert.equal(h.timers.size,1);
  old.reply({id:oldId,ok:true,result:{source:text,preview:{document_key:key}}});
  active.reply({id:id+1,ok:true,result:{source:text,preview:{document_key:key}}});assert.equal(h.timers.size,1);
  const result={source:text,preview:{document_key:key}};active.reply({id,ok:true,result});assert.equal(await second,result);assert.equal(h.timers.size,0);
  const third=h.api.draw(input());assert.equal(h.workers.length,2);assert.equal(active.messages[1].input.tools,null);
  h.api.cancel();assert.equal(await third,null);assert.equal(active.terminated,true);
});
test('wrong key/source, worker error and timeout fail drawing without control/RPC/retry effects',async()=>{
  for(const failure of ['key','source','worker','timeout']){
    const h=manager(),pending=h.api.draw(input()),active=h.workers[0],id=active.messages[0].id;
    const rejected=assert.rejects(pending);
    if(failure==='key')active.reply({id,ok:true,result:{source:text,preview:{document_key:otherKey}}});
    if(failure==='source')active.reply({id,ok:true,result:{source:'other',preview:{document_key:key}}});
    if(failure==='worker')active.onerror();
    if(failure==='timeout')[...h.timers.values()][0]();
    await rejected;assert.equal(h.timers.size,0);assert.equal(h.workers.length,1);assert.equal(active.messages.length,1);
  }
  const h=manager();await assert.rejects(h.api.draw({...input(),preview_context:null}));assert.equal(h.workers.length,0);
});
test('actual worker uses heap UTF8 input, frees both owned buffers, and loads the compiler once',async()=>{
  const sent=[],freed=[],imports=[],allocated=[];let json='',calls=0;
  const module={_malloc:size=>{allocated.push(size);return 11;},lengthBytesUTF8:s=>Buffer.byteLength(s),stringToUTF8:(s,p,n)=>{json=s;assert.equal(p,11);assert.equal(n,Buffer.byteLength(s)+1);},
    _pipnc_preview:p=>{assert.equal(p,11);calls++;return 22;},UTF8ToString:p=>{assert.equal(p,22);return JSON.stringify({ok:true,result:{source:JSON.parse(json).source,preview:{document_key:key,bounds:{low:[0,0,0],high:[1,0,1]},start:[0,0,0],segments:[],segment_instruction_indices:[],tool_diameter:null}}});},
    _pipnc_preview_free:p=>freed.push(['result',p]),_free:p=>freed.push(['input',p])};
  const c=createContext({self:{postMessage:packet=>sent.push(packet)},importScripts:url=>{imports.push(url);if(url==='/program-preview.js')runInContext(managerSource,c);},createPipNcPreviewModule:async options=>{assert.equal(options.locateFile('anything.wasm'),'/program-preview.wasm');return module;}});
  runInContext(workerSource,c);const request=input();request.source+='(ä)';
  const data={source:request.source,compile_context:request.compile_context,...request.preview_context,expected_document_key:key};
  await c.self.onmessage({data:{id:1,input:data}});await c.self.onmessage({data:{id:2,input:data,show_width:true}});
  assert.equal(calls,1);assert.deepEqual(imports,['/program-preview-module.js','/program-preview.js']);assert.equal(sent[0].result.source,request.source);
  assert.deepEqual(freed,[['result',22],['input',11]]);assert.equal(allocated.length,1);
  assert.equal(JSON.parse(json).expected_document_key,key);
  assert.equal(sent[0].result.preview.segments,undefined,'No giant raw segment tree is cloned to the main thread');
  assert.equal(sent[1].result.projection.showWidth,true,'Width changes reuse the exact cached C result');
});
test('actual worker frees owned buffers on compiler/serialization failures and reports OOM once',async()=>{
  for(const failure of ['malloc','compile','json','null-result']){
    const sent=[],freed=[];const module={_malloc:()=>failure==='malloc'?0:11,lengthBytesUTF8:s=>s.length,stringToUTF8(){},
      _pipnc_preview:()=>{if(failure==='compile')throw Error('compiler');return failure==='null-result'?0:22;},UTF8ToString:()=>'{bad',
      _pipnc_preview_free:p=>freed.push(p),_free:p=>freed.push(p)};
    const c=createContext({self:{postMessage:packet=>sent.push(packet)},importScripts(){},createPipNcPreviewModule:async()=>module});runInContext(workerSource,c);
    await c.self.onmessage({data:{id:1,input:{}}});assert.equal(sent.length,1);assert.equal(sent[0].ok,false);
    assert.deepEqual(freed,failure==='malloc'?[]:failure==='json'?[22,11]:[11],failure);
  }
});
function page(){
  const requests=[],renders=[],nodes=new Map();let resolve,reject;
  const byId=id=>{if(!nodes.has(id))nodes.set(id,{value:id==='gcode-source'?text:'',textContent:id==='gcode-notice'?'Eingefrorener Programmstand geladen.':''});return nodes.get(id);};
  const native={source:text,compile_context:{preview_tool_diameter:2},preview_context:input().preview_context,
    preview:{document_key:key,drawing_available:false,bounds:{low:[0,0,0],high:[1,0,2]},start:[0,0,0],end:[1,0,2],length_mm:3,move_count:1,segments:[]}};
  const context=createContext({window:{PipNcBrowserPreview:{cancel(){},draw:data=>{requests.push(data);return new Promise((yes,no)=>{resolve=yes;reject=no;});}}},
    byId,previewOperation:0,compilation:1,executionConnection:1,controllerEpoch:'epoch-one',compiled:native,
    previewToolContext:()=>({preview_tool_diameter:2}),renderPreview:(...args)=>renders.push(args)});
  runInContext(managerSource,context);context.window.PipNcBrowserPreview={cancel(){},draw:data=>{requests.push(data);return new Promise((yes,no)=>{resolve=yes;reject=no;});}};
  runInContext(pageSource.slice(0,pageSource.indexOf('// Geometry stays independent')),context);context.programModel=context.window.PipNcProgramModel;
  runInContext(pageSource.slice(pageSource.indexOf('  function cancelBrowserPreview('),pageSource.indexOf('  async function compile(')),context);
  const drawn=()=>{const result={source:text,preview:{document_key:key,bounds:{low:[-999,-999,-999],high:[999,999,999]},move_count:999,length_mm:999,
    segments:[[0,0,0,1,0,2,false,1,[]]],segment_tool_diameters:[2],segment_instruction_indices:[1],blocks:[{index:1,type:'arc'}],call_source_mapping:true}};result.preview.bounds={low:[0,0,0],high:[1,0,2]};result.preview.start=[0,0,0];result.projection=context.window.PipNcPreviewProjection.prepare(result.preview,false);return result;};
  return {c:context,native,byId,requests,renders,drawn,resolve:value=>resolve(value),reject:error=>reject(error)};
}
test('generic imported source adopts display only after the native key matches, preserving live-run notice and metadata',async()=>{
  const h=page();h.c.queueBrowserPreview(h.native);assert.equal(h.requests.length,1);assert.equal(h.c.compiled,h.native);
  h.resolve(h.drawn());await flush();assert.equal(h.renders.length,1);assert.equal(h.c.compiled.preview.document_key,key);
  for(const field of ['bounds','start','end','move_count','length_mm'])assert.equal(h.c.compiled.preview[field],h.native.preview[field],field);
  assert.equal(h.c.compiled.preview.drawing_available,true);assert.equal(h.c.compiled.preview.segment_instruction_indices[0],1);
  assert.equal(h.byId('gcode-notice').textContent,'Eingefrorener Programmstand geladen.','Drawing completion never claims a real run has not started');
  assert.equal(h.native.preview.drawing_available,false,'Native authority object remains unchanged');
});
test('late drawing cannot cross edits, epoch, socket, tool-context, load/source, or canonical key changes',async()=>{
  for(const change of ['edit','epoch','socket','context','load','key','source','cancel','width']){
    const h=page();h.c.queueBrowserPreview(h.native);const drawn=h.drawn();
    if(change==='edit')h.c.compilation++;
    if(change==='epoch')h.c.controllerEpoch='epoch-two';
    if(change==='socket')h.c.executionConnection++;
    if(change==='context')h.c.previewToolContext=()=>({preview_tool_diameter:3});
    if(change==='load')h.c.compiled={...h.native};
    if(change==='key')drawn.preview.document_key=otherKey;
    if(change==='source')h.byId('gcode-source').value+='(edit)';
    if(change==='cancel')h.c.cancelBrowserPreview();
    if(change==='width')h.byId('gcode-show-width').checked=true;
    h.resolve(drawn);await flush();assert.equal(h.renders.length,0,change);assert.notEqual(h.c.compiled.preview.drawing_available,true,change);
  }
});
test('BOM binding preserves exact editor text; drawing failure preserves validated source/key and existing real feedback',async()=>{
  const h=page();h.byId('gcode-source').value='\uFEFF'+text;h.c.queueBrowserPreview(h.native);
  assert.equal(h.requests.length,1);assert.equal(h.requests[0].source,text);
  h.resolve(h.drawn());await flush();assert.equal(h.renders.length,1);assert.equal(h.byId('gcode-source').value,'\uFEFF'+text);
  const failed=page();failed.c.queueBrowserPreview(failed.native);failed.byId('gcode-notice').textContent='Echter Lauf-/Dateihinweis';failed.reject(Error('Key stimmt nicht'));await flush();
  assert.equal(failed.c.compiled,failed.native);assert.equal(failed.c.compiled.preview.document_key,key);
  assert.match(failed.byId('gcode-notice').textContent,/^Echter Lauf-\/Dateihinweis\nZeichnung: Key stimmt nicht$/);
});
test('renderer failure restores the validated compact document and reports only a drawing error',async()=>{
  const h=page(),rendered=[];h.c.renderPreview=(_,value)=>{rendered.push(value);if(value!==h.native)throw Error('Ungültige Zeichnung');};
  h.c.queueBrowserPreview(h.native);h.resolve(h.drawn());await flush();
  assert.equal(rendered.length,2);assert.equal(rendered[1],h.native);assert.equal(h.c.compiled,h.native);
  assert.equal(h.c.compiled.preview.document_key,key);assert.match(h.byId('gcode-notice').textContent,/Zeichnung: Ungültige Zeichnung/);
});
test('the worker forwards an exact typed compiler diagnostic and frees its owned input/output without sending backend prose',async()=>{
 const descriptor={id:30001,params:{line:17,word:71,token:'G123'}},sent=[],freed=[];
 const module={_malloc:()=>11,lengthBytesUTF8:s=>s.length,stringToUTF8(){},_pipnc_preview:()=>22,UTF8ToString:()=>JSON.stringify({ok:false,message:descriptor,error:'obsolete backend prose'}),_pipnc_preview_free:p=>freed.push(p),_free:p=>freed.push(p)};
 const c=createContext({self:{postMessage:packet=>sent.push(packet)},importScripts(){},createPipNcPreviewModule:async()=>module});runInContext(workerSource,c);await c.self.onmessage({data:{id:2,input:{source:'G123'}}});
 assert.deepEqual(JSON.parse(JSON.stringify(sent)),[{id:2,ok:false,message:descriptor}]);assert.deepEqual(freed,[22,11]);
});
test('only the central main-GUI catalog renders a typed preview diagnostic, without losing parameters or accepting foreign prose',async()=>{
 const h=manager(),promise=h.api.draw(input()),active=h.workers[0],id=active.messages[0].id,descriptor=Object.freeze({id:1014,params:Object.freeze({slave:3})}),caught=promise.catch(error=>error);
 active.reply({id,ok:false,message:descriptor,error:'obsolete backend prose'});const error=await caught;
 assert.equal(error.message,'Teilnehmer 3 · EtherCAT-Kabelverbindung fehlt.');assert.equal(error.diagnostic,descriptor);assert.equal(h.timers.size,0);assert.equal(h.workers.length,1);assert.equal(active.messages.length,1);
 const next=h.api.draw(input()),local=next.catch(error=>error);active.reply({id:active.messages.at(-1).id,ok:false,local_error:'Nicht genügend Speicher für die Bahnzeichnung.'});assert.equal((await local).message,'Nicht genügend Speicher für die Bahnzeichnung.');
});
