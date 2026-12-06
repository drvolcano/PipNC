// Real panel transport functions, offline browser/HTTP boundary only.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext,Script} from 'node:vm';
import {test} from 'node:test';
import {installStatusText} from './helpers/status-text.mjs';

const source=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');
new Script(source);
const body=source.slice(source.indexOf('function command('),source.indexOf('function numeric('));
const freshness=source.slice(source.indexOf('function freshnessWindow('),source.indexOf('function closeStaleConnection('));
const connection=source.slice(source.indexOf('function isConnected()'),source.indexOf('function controls('));
const bulk=['clear_offsets','clear_offset','slot_zero_all','slot_store','slot_zero','slot_limit','slot_z_guard'];
const metadata={runtime:'esp32-p4',ui_version:7,fresh_ms:250,request_url:'/api/ui-request',request_token:'a'.repeat(32),request_timeout_ms:150000,bulk_commands:bulk};
const settle=()=>new Promise(done=>setImmediate(done));
function harness(controller=metadata){
  let time=1000,timerId=0,sync=false,busy=false;const ws=[],http=[],timers=new Map(),errors=[],ack=[],nodes=new Map();
  const socket={readyState:1,closeCount:0,send:raw=>ws.push(JSON.parse(raw)),close(){this.closeCount++;this.readyState=3;}};
  const c=createContext({state:{controller:structuredClone(controller),can_control:true},socket,controllerEpoch:'A',commandId:0,
    lastStateAt:1000,activePage:'manual',statusError:null,pending:new Map(),queries:new Map(),httpCommands:new Map(),activeJogs:new Map(),
    WebSocket:{OPEN:1},AbortController,TextDecoder,performance:{now:()=>time},stateDisplay:{syncing:()=>sync},
    diagnosticViews:{reset(){}},syncDiagnosticView(){},diagnosticViewMatches:()=>false,
    $:id=>{if(!nodes.has(id))nodes.set(id,{});return nodes.get(id);},
    setTimeout:(fn,ms)=>{timers.set(++timerId,{fn,ms});return timerId;},clearTimeout:id=>timers.delete(id),
    window:{PipNcTouch:{commandSent:(...args)=>ack.push(['sent',...args]),acknowledged:(...args)=>ack.push(['ack',...args]),end:()=>ack.push(['end'])},
      PipNcControlGate:{busy:()=>busy,commandSent:(...args)=>ack.push(['gate-sent',...args]),reply:(...args)=>ack.push(['gate',...args])}},
    showError:message=>errors.push(message),controls(){},endJog(){throw Error('No jog is active in this fixture');},
    fetch:(url,options)=>new Promise((resolve,reject)=>{const call={url,options,resolve,reject,aborts:0};http.push(call);options.signal.addEventListener('abort',()=>{call.aborts++;reject(new Error('aborted'));},{once:true});})});
  installStatusText(c);runInContext(freshness+connection+body,c);
  runInContext(source.slice(source.indexOf('function manualSpeed('),source.indexOf('function renderSignals(')),c);
  return {c,ws,http,timers,errors,ack,nodes,time:value=>time=value,sync:value=>sync=value,busy:value=>busy=value,
    async answer(index,reply,status=200){http[index].resolve({ok:status>=200&&status<300,status,json:async()=>reply});await settle();}};
}
function adoptEpoch(h,epoch='B'){
  Object.assign(h.c,{readyMode:'live:A:7',motionNotice:null,limitSuppression:null,programStatus:null,statusError:null,graphicKey:'',renderStatus(){},controls(){}});
  h.c.window.PipNcPrograms={updateState(){}};h.c.window.PipNcSettings={invalidateController(){}};h.c.window.PipNcTools={invalidateController(){}};
  runInContext(source.slice(source.indexOf('function render(next) {'),source.indexOf('function paintState() {')),h.c);
  h.c.render({controller:{...structuredClone(metadata),epoch},mode:'live',can_control:false,hardware_connected:false,referenced:{X:false,Y:false,Z:false},capabilities:{},build:'fixture'});
}

function bindJogButtons(h){
  const windowListeners=new Map();
  h.c.window.addEventListener=(type,fn)=>windowListeners.set(type,fn);
  const buttons={};
  for(const [axis,sign] of [['X',1],['X',-1],['Y',1],['Z',1]]){
    const listeners=new Map(),classes=new Set();
    buttons[axis+(sign===1?'+':'-')]={
      dataset:{axis,sign:String(sign)},disabled:false,
      classList:{add:name=>classes.add(name),remove:name=>classes.delete(name),contains:name=>classes.has(name)},
      addEventListener:(type,fn)=>listeners.set(type,fn),setPointerCapture(){},
      fire:(type,details={})=>listeners.get(type)?.({button:0,preventDefault(){},...details})
    };
  }
  Object.assign(h.c,{all:()=>Object.values(buttons),driveMode:'endless',numeric:()=>5,usbResetSlider:null});
  const begin=source.indexOf('all("[data-drive]").forEach(button => {');
  runInContext(source.slice(begin,source.indexOf('document.addEventListener("visibilitychange"',begin)),h.c);
  return {buttons,windowEvent:(type,details)=>windowListeners.get(type)?.(details)};
}
test('native MAN holds independent pointers per axis and releases only the matching contact',()=>{
  const h=harness({...metadata,ui_version:12});
  const {buttons,windowEvent}=bindJogButtons(h);
  buttons['X+'].fire('pointerdown',{pointerId:1});
  buttons['X-'].fire('pointerdown',{pointerId:2});
  buttons['Y+'].fire('pointerdown',{pointerId:2});
  buttons['X+'].fire('blur');
  buttons['Z+'].fire('pointerdown',{pointerId:3});
  assert.deepEqual(h.ws.map(frame=>[frame.action,frame.axis]),[['jog_start','X'],['jog_start','Y'],['jog_start','Z']]);
  assert.ok(buttons['X+'].classList.contains('held'),'focus on another axis does not release X');
  windowEvent('pointerup',{pointerId:17});
  buttons['Y+'].fire('pointerup',{pointerId:2});
  windowEvent('pointerup',{pointerId:2});
  assert.deepEqual(h.ws.slice(3).map(frame=>[frame.action,frame.token]),[['jog_stop',h.ws[1].token]]);
  assert.deepEqual([...h.c.activeJogs.keys()],['X','Z']);
  windowEvent('pointercancel',{pointerId:3});
  assert.deepEqual([...h.c.activeJogs.keys()],['X']);
  windowEvent('blur');
  assert.equal(h.c.activeJogs.size,0);
  assert.deepEqual(h.ws.slice(3).map(frame=>frame.token),[h.ws[1].token,h.ws[2].token,h.ws[0].token]);
});
test('a keyboard release leaves a simultaneous pointer contact in MAN active',()=>{
  const h=harness({...metadata,ui_version:12});
  const {buttons}=bindJogButtons(h);
  buttons['X+'].fire('keydown',{key:' '});
  buttons['Z+'].fire('pointerdown',{pointerId:4});
  buttons['X+'].fire('keyup',{key:'Enter'});
  assert.deepEqual([...h.c.activeJogs.keys()],['X','Z']);
  buttons['X+'].fire('keyup',{key:' '});
  assert.deepEqual([...h.c.activeJogs.keys()],['Z']);
  assert.deepEqual(h.ws.map(frame=>frame.action),['jog_start','jog_start','jog_stop']);
  assert.equal(h.ws.at(-1).token,h.ws[0].token);
  h.c.stopAll('manual');
  assert.equal(h.c.activeJogs.size,0);
  assert.equal(h.ws.at(-1).action,'stop');
});
test('legacy MAN continues to admit one pointer contact',()=>{
  const h=harness({runtime:'linux'});
  const {buttons}=bindJogButtons(h);
  buttons['X+'].fire('pointerdown',{pointerId:1});
  buttons['Y+'].fire('pointerdown',{pointerId:2});
  assert.deepEqual(h.ws.map(frame=>[frame.action,frame.axis]),[['jog_start','X']]);
  buttons['X+'].fire('pointerup',{pointerId:1});
  buttons['Y+'].fire('pointerdown',{pointerId:2});
  assert.deepEqual(h.ws.map(frame=>frame.action),['jog_start','jog_stop','jog_start']);
});
test('MAN validates the chosen axis without clamping the entered speed',()=>{
  const h=harness({...metadata,ui_version:12});
  const {buttons}=bindJogButtons(h);
  h.c.state.axis_max_speed={X:100,Y:100,Z:30};h.c.numeric=()=>50;
  buttons['Z+'].fire('pointerdown',{pointerId:1});
  assert.equal(h.ws.length,0);assert.equal(h.c.activeJogs.size,0);
  assert.match(h.errors.at(-1),/Z · Tempo 0,1 bis 30 mm\/s/);
  buttons['X+'].fire('pointerdown',{pointerId:2});
  assert.equal(h.ws[0].speed,50);assert.equal(h.ws[0].axis,'X');
  h.c.numeric=()=>.05;buttons['Y+'].fire('pointerdown',{pointerId:3});
  assert.equal(h.ws.length,1);assert.match(h.errors.at(-1),/Y · Tempo 0,1 bis 100 mm\/s/);
});
test('a late native jog rejection never cancels a newer contact or the other axis',()=>{
  const h=harness({...metadata,ui_version:12});
  const {buttons}=bindJogButtons(h);
  buttons['X+'].fire('pointerdown',{pointerId:1});
  const first=h.ws[0];
  buttons['Y+'].fire('pointerdown',{pointerId:2});
  const second=h.ws[1];
  buttons['X+'].fire('pointerup',{pointerId:1});
  buttons['X+'].fire('pointerdown',{pointerId:3});
  const third=h.ws.at(-1);
  h.c.receiveReply({type:'error',id:first.id,message:{id:20040}},h.c.socket);
  assert.equal(h.c.activeJogs.get('X').token,third.token);
  assert.equal(h.c.activeJogs.get('Y').token,second.token);
  h.c.receiveReply({type:'error',id:third.id,message:{id:20040}},h.c.socket);
  assert.deepEqual([...h.c.activeJogs.keys()],['Y']);
  assert.equal(h.ws.length,4,'a rejected start sends no release to other axes');
});
test('native jog mask retires only an acknowledged, previously observed contact',()=>{
  const h=harness({...metadata,ui_version:12});
  const {buttons}=bindJogButtons(h);
  runInContext(source.slice(source.indexOf('function render(next) {'),source.indexOf('function paintState() {')),h.c);
  Object.assign(h.c,{readyMode:'live:A:12',renderStatus(){},recordMotionLimit(){}});
  const next={mode:'live',controller:{...metadata,ui_version:12,epoch:'A'},can_control:true,
    busy:true,referenced:{X:true,Y:true,Z:true},jog_mask:1};
  buttons['X+'].fire('pointerdown',{pointerId:1});
  buttons['Y+'].fire('pointerdown',{pointerId:2});
  h.c.render(next);h.c.render({...next,jog_mask:0});
  assert.deepEqual([...h.c.activeJogs.keys()],['X','Y'],'unconfirmed old states must not retire a new contact');
  h.c.receiveReply({type:'ack',id:h.ws[0].id},h.c.socket);
  h.c.render(next);h.c.render({...next,jog_mask:0});
  assert.deepEqual([...h.c.activeJogs.keys()],['Y'],'only the previously observed X contact is gone');
});
test('the first native limit status releases a matching held jog exactly once',()=>{
  const h=harness({...metadata,ui_version:12}),removed=[];
  const touchSource=readFileSync(new URL('../../src/frontend/pages/touch/page.js',import.meta.url),'utf8');
  runInContext(touchSource.slice(0,touchSource.indexOf('// Touch page DOM')),h.c);
  runInContext(source.slice(source.indexOf('function endJog('),source.indexOf('function stopAll(')),h.c);
  runInContext(source.slice(source.indexOf('function render(next) {'),source.indexOf('function paintState() {')),h.c);
  Object.assign(h.c,{readyMode:'live:A:12',renderStatus(){},recordMotionLimit(){}});
  h.c.activeJogs.set('X',{axis:'X',button:{dataset:{axis:'X',sign:'1'},classList:{remove:name=>removed.push(name)}},token:'hold-x-plus'});
  h.c.activeJogs.set('Y',{axis:'Y',button:{dataset:{axis:'Y',sign:'1'},classList:{remove(){throw Error('Y must not stop');}}},token:'hold-y-plus'});
  const next={mode:'live',controller:{...metadata,ui_version:12,epoch:'A'},can_control:true,
    busy:true,referenced:{X:true,Y:true,Z:true},direction_block_mask:1};
  h.c.render(next);assert.equal(h.ws.length,0,'the opposite limit must not release an active jog');
  next.direction_block_mask=2;
  h.c.render(next);h.c.render(next);
  assert.deepEqual([...h.c.activeJogs.keys()],['Y']);
  assert.deepEqual(removed,['held']);
  assert.deepEqual(h.ws,[{type:'command',id:1,action:'jog_stop',token:'hold-x-plus',controller_epoch:'A'}]);
});
test('Pi requests and ordinary control remain original WebSocket messages and timers',async()=>{
  const h=harness({runtime:'linux',request_url:'/api/ui-request',request_token:'a'.repeat(32)});
  const result=h.c.request('settings_read');assert.equal(h.ws.length,1);assert.equal(h.http.length,0);assert.equal([...h.timers.values()][0].ms,15000);
  assert.deepEqual(h.ws[0],{type:'request',id:'request-1',action:'settings_read',data:{},controller_epoch:'A'});
  h.c.receiveReply({type:'result',id:'request-1',ok:true,data:{revision:'Pi'}},h.c.socket);assert.equal((await result).revision,'Pi');
  assert.equal(h.c.command('move',{axis:'X',distance:1,speed:5}),true);assert.equal(h.ws[1].action,'move');assert.equal(h.http.length,0);
});
test('every WebSocket result remains bound to its original controller epoch',async()=>{
  const h=harness({runtime:'linux'}),result=h.c.request('settings_read'),rejected=assert.rejects(result,/Steuerung neu verbunden/);
  h.c.controllerEpoch='B';h.c.receiveReply({type:'result',id:h.ws[0].id,ok:true,data:{old:true}},h.c.socket);
  await rejected;assert.equal(h.c.queries.size,0);assert.equal(h.ws.length,1);assert.equal(h.http.length,0);
});
test('explicit unavailable claim is not sent, while current-owner release and Stop remain unchanged',()=>{
  const h=harness();h.c.state.can_control=false;h.c.state.control_available=false;assert.equal(h.c.command('take_control'),false);assert.equal(h.ws.length,0);
  h.c.state.can_control=true;assert.equal(h.c.command('release_control'),true);assert.equal(h.c.command('stop'),true);
  assert.deepEqual(h.ws.map(item=>item.action),['release_control','stop']);
});
test('motion lock rejects starts, ON and playback overrides while preserving pause, release and editing',async()=>{
  const h=harness();h.c.state.controller.motion_locked=true;
  for(const action of ['home','jog_start','move','touch_begin','touch_delta','park','probe'])assert.equal(h.c.command(action),false,action);
  assert.equal(h.c.command('output',{output:'spindle',value:true}),false);assert.equal(h.c.command('touch_release',{token:'old',coast:true}),false);
  for(const action of ['program_start','program_resume','program_park'])await assert.rejects(h.c.request(action),/Bewegungsstarts gesperrt/);
  await assert.rejects(h.c.request('program_override'),/Bedienung gesperrt/);
  assert.equal(h.http.length,0);assert.equal(h.ws.length,0);assert.equal(h.c.state.can_control,true);
  for(const action of ['jog_stop','touch_brake','touch_release','stop'])assert.equal(h.c.command(action,{token:'old'}),true,action);
  assert.equal(h.c.command('output',{output:'spindle',value:false}),true);
  for(const action of ['settings_read','program_pause']){
    const result=h.c.request(action);await settle();const call=h.http.at(-1),id=JSON.parse(call.options.body).id;
    await h.answer(h.http.length-1,{type:'result',id,ok:true,data:{}});await result;
  }
  assert.ok(h.ws.every(message=>['jog_stop','touch_brake','touch_release','stop','output'].includes(message.action)));assert.equal(h.c.state.can_control,true);
});
test('native touch sample rejection is scoped to its contact and leaves machine faults visible',()=>{
  const h=harness();let contact='old';
  h.c.window.PipNcTouch.token=()=>contact;
  h.c.command('touch_delta',{token:contact});
  h.c.receiveReply({type:'error',id:1,message:{id:20013}},h.c.socket);
  assert.equal(h.ack.some(([kind])=>kind==='end'),false);
  h.c.command('touch_delta',{token:contact});contact='new';
  h.c.receiveReply({type:'error',id:2,message:{id:20012}},h.c.socket);
  assert.equal(h.ack.some(([kind])=>kind==='end'),false,'old reply cannot end a newer finger');
  h.c.command('touch_delta',{token:contact});
  h.c.receiveReply({type:'error',id:3,message:{id:20012}},h.c.socket);
  assert.equal(h.ack.filter(([kind])=>kind==='end').length,1);
  assert.deepEqual(h.errors,[]);
  h.c.command('touch_delta',{token:contact});
  h.c.receiveReply({type:'error',id:4,message:{id:20043}},h.c.socket);
  assert.equal(h.ack.filter(([kind])=>kind==='end').length,2);
  assert.equal(h.errors.length,1);
});
test('a late native coast rejection can retire only the transport',()=>{
  const h=harness();
  const retired=[];
  h.c.window.PipNcTouch.token=()=> 'released';
  h.c.window.PipNcTouch.contactEnded=token=>{retired.push(token);return true;};
  h.c.command('touch_delta',{token:'released'});
  h.c.receiveReply({type:'error',id:1,message:{id:20012}},h.c.socket);
  assert.deepEqual(retired,['released']);
  assert.ok(!h.ack.some(([kind])=>kind==='end'));
  assert.deepEqual(h.errors,[]);
});
test('ESP RPC uses same-origin fetch with exact envelope/source and the private session header',async()=>{
  const h=harness(),sourceText='G1 X1 F600\n'.repeat(20000);
  const result=h.c.request('program_compile',{source:sourceText});await settle();
  assert.equal(h.ws.length,0);assert.equal(h.http.length,1);assert.equal([...h.timers.values()][0].ms,150000);
  const call=h.http[0];assert.equal(call.url,'/api/ui-request');assert.equal(call.options.method,'POST');assert.equal(call.options.credentials,'same-origin');
  assert.deepEqual(JSON.parse(JSON.stringify(call.options.headers)),{'Content-Type':'application/json','X-PipNC-Session':'a'.repeat(32)});
  assert.deepEqual(JSON.parse(call.options.body),{type:'request',id:'request-1',action:'program_compile',data:{source:sourceText},controller_epoch:'A'});
  await h.answer(0,{type:'result',id:'request-1',ok:true,data:{source:sourceText}});assert.equal((await result).source,sourceText);assert.equal(h.c.queries.size,0);
});
test('non-2xx JSON retains the bounded concrete server rejection and HTTP status without retry',async()=>{
  const h=harness(),result=h.c.request('settings_read'),failed=assert.rejects(result,/Ein Datei- oder Anzeigeauftrag läuft bereits\. \(HTTP 409\)/);await settle();
  h.http[0].resolve(new Response(JSON.stringify({ok:false,error:'Ein Datei- oder Anzeigeauftrag läuft bereits.'}),{status:409,headers:{'Content-Type':'application/json; charset=utf-8'}}));
  await failed;assert.equal(h.http.length,1);assert.equal(h.ws.length,0);assert.equal(h.c.queries.size,0);
});
test('UI12 machine-message descriptors reach RPC errors and ACK feedback without object strings, state mutation or retries',async()=>{
  const h=harness({...metadata,ui_version:12}),before=structuredClone(h.c.state);
  const result=h.c.request('settings_save'),failed=assert.rejects(result,/Bedienfreigabe verloren/);await settle();
  await h.answer(0,{type:'result',id:'request-1',ok:false,error:null,message:{id:8004,params:{}}});await failed;
  assert.equal(h.c.command('event_ack',{event_id:1}),true);const command=h.ws.at(-1);
  h.c.receiveReply({type:'error',id:command.id,error:null,message:{id:1054,params:{actual:-1,expected:12}}},h.c.socket);
  assert.match(h.errors.at(-1),/Arbeitszähler.*-1 \/ 12/);assert.doesNotMatch(h.errors.at(-1),/\[object Object\]/);assert.deepEqual(h.c.state,before);
  assert.equal(h.http.length,1);assert.equal(h.ws.length,1);assert.equal(h.c.pending.size,0);
  const validation=h.c.request('settings_read'),rejected=assert.rejects(validation,/Dateikanal belegt/);await settle();await h.answer(1,{type:'result',id:'request-3',ok:false,error:'Dateikanal belegt.',message:null});await rejected;
});
test('non-2xx UI12 machine descriptors use the same bounded JSON error path and no retry',async()=>{
  const h=harness({...metadata,ui_version:12}),result=h.c.request('tools_read'),failed=assert.rejects(result,/EtherCAT-Kabelverbindung fehlt\. \(HTTP 409\)/);await settle();
  h.http[0].resolve(new Response(JSON.stringify({ok:false,error:null,message:{id:1014,params:{}}}),{status:409,headers:{'Content-Type':'application/json'}}));await failed;
  assert.equal(h.http.length,1);assert.equal(h.ws.length,0);
});
test('HTML, malformed JSON and unexpected error shapes retain the factual HTTP fallback',async()=>{
  for(const [type,body] of [['text/html','<html>Unavailable</html>'],['application/json','not JSON'],['application/json',JSON.stringify({ok:true,error:'Not a rejection'})],['application/json',JSON.stringify({ok:false,error:'x'.repeat(513)})]]){
    const h=harness(),result=h.c.request('tools_read'),failed=assert.rejects(result,/Dateikanal: HTTP 409/);await settle();
    h.http[0].resolve(new Response(body,{status:409,headers:{'Content-Type':type}}));await failed;assert.equal(h.http.length,1);assert.equal(h.ws.length,0);
  }
});
test('oversized HTTP error bodies are cancelled at the4096byte bound instead of being fully parsed',async()=>{
  const h=harness(),result=h.c.request('settings_read'),failed=assert.rejects(result,/HTTP 409/);await settle();let reads=0,cancelled=0,released=0;
  h.http[0].resolve({ok:false,status:409,headers:{get:()=> 'application/json'},body:{getReader:()=>({read:async()=>{reads++;return {done:false,value:new Uint8Array(4097)};},cancel:async()=>{cancelled++;},releaseLock(){released++;}})}});
  await failed;assert.equal(reads,1);assert.equal(cancelled,1);assert.equal(released,1);assert.equal(h.http.length,1);
});
test('state_barrier always uses the ordered existing WebSocket, including during ESP resync',async()=>{
  const h=harness();h.sync(true);const result=h.c.request('state_barrier');
  assert.equal(h.ws.length,1);assert.equal(h.ws[0].action,'state_barrier');assert.equal(h.http.length,0);
  h.c.receiveReply({type:'result',id:h.ws[0].id,ok:true,data:null},h.c.socket);await result;
  assert.match(source,/barrier:\(\)=>request\('state_barrier'\)/);
  for(const action of ['program_start','program_resume','program_override','settings_save'])await assert.rejects(h.c.request(action),/synchronisiert/);
  assert.equal(h.c.command('move'),false);assert.equal(h.c.command('take_control'),false);assert.equal(h.c.command('stop'),true);
  assert.equal(h.ws.at(-1).action,'stop');assert.equal(h.http.length,0);
});
test('only advertised persistent POS actions use HTTP; motion, STOP and release remain WS',async()=>{
  const h=harness();
  for(let i=0;i<bulk.length;i++){
    assert.equal(h.c.command(bulk[i],{axis:'X'}),true);await settle();
    assert.equal(h.http.length,i+1);assert.equal(h.ws.length,0);assert.equal(h.c.pending.size,1);
    const frame=JSON.parse(h.http[i].options.body);assert.equal(frame.type,'command');assert.equal(frame.action,bulk[i]);assert.equal(frame.controller_epoch,'A');
    await h.answer(i,{type:'ack',id:frame.id});
  }
  assert.equal(h.c.pending.size,0);assert.equal(h.c.httpCommands.size,0);assert.equal(h.ack.filter(x=>x[0]==='ack').length,7);assert.match(h.nodes.get('latency').textContent,/HTTP/);
  h.c.state.controller.bulk_commands.push('move','stop','take_control');
  for(const action of ['move','stop','take_control','release_control','jog_stop'])assert.equal(h.c.command(action),true);
  assert.equal(h.ws.length,5);await settle();assert.equal(h.http.length,7);
});
test('invalid/missing endpoint or token cannot redirect or fall back to a control-WS bulk upload',async()=>{
  for(const change of [{request_url:'https://other.invalid/upload'},{request_url:'//other.invalid/upload'},{request_url:'/other'},{request_token:null},{request_token:'short'}]){
    const h=harness({...metadata,...change});await assert.rejects(h.c.request('program_compile',{source:'G1'}),/Dateikanal/);
    assert.equal(h.c.command('slot_store',{slot:'A'}),false);assert.equal(h.ws.length,0);assert.equal(h.http.length,0);
    const barrier=h.c.request('state_barrier');assert.equal(h.ws.length,1);h.c.receiveReply({type:'result',id:h.ws[0].id,ok:true,data:null},h.c.socket);await barrier;
  }
});
test('HTTP result/error correlation cannot resolve another query or fabricate command ACKs',async()=>{
  const h=harness();const result=h.c.request('tools_read');const failed=assert.rejects(result,/passt nicht/);await settle();
  await h.answer(0,{type:'result',id:'another-request',ok:true,data:{secret:'wrong'}});await failed;assert.equal(h.c.queries.size,0);
  const backend=h.c.request('settings_read');const rejected=assert.rejects(backend,/Synthetic failure/);await settle();
  await h.answer(1,{type:'result',id:'request-2',ok:false,error:'Synthetic failure'});await rejected;
  h.c.command('slot_store',{slot:'A'});await settle();await h.answer(2,{type:'error',id:3,message:'Slot changed'});
  assert.equal(h.c.pending.size,0);assert.equal(h.ack.some(x=>x[0]==='ack'&&x[1]===3&&x[2]===false),true);assert.equal(h.errors.at(-1),'Slot changed');
});
test('epoch/socket changes discard old HTTP replies and do not touch newer queries or controls',async()=>{
  for(const kind of ['epoch','socket','closing']){
    const h=harness(),result=h.c.request('program_read'),rejected=assert.rejects(result,/gewechselt/);await settle();
    if(kind==='epoch')h.c.controllerEpoch='B';
    else if(kind==='socket')h.c.socket={readyState:1,send(){}};
    else h.c.socket.readyState=2;
    await h.answer(0,{type:'result',id:'request-1',ok:true,data:{old:true}});await rejected;
    assert.equal(h.c.queries.size,0);assert.equal(h.ack.length,0);assert.equal(h.errors.length,0);
  }
});
test('HTTP timeout aborts only that request and never retries or starts motion',async()=>{
  const h=harness(),result=h.c.request('program_compile',{source:'G1 X1 F100'}),rejected=assert.rejects(result,/nicht bestätigt/);await settle();
  [...h.timers.values()][0].fn();await rejected;await settle();assert.equal(h.http[0].options.signal.aborted,true);
  assert.equal(h.http.length,1);assert.equal(h.ws.length,0);assert.equal(h.c.queries.size,0);
});
test('HTTP409 releases the pending read without closing or retrying the socket',async()=>{
  const h=harness();
  const result=h.c.request('settings_read'),rejected=assert.rejects(result,/409/);await settle();
  assert.equal(h.c.queries.get('request-1').action,'settings_read');
  await h.answer(0,{},409);await rejected;
  assert.equal(h.c.queries.size,0);assert.equal(h.c.socket.closeCount,0);assert.equal(h.http.length,1);assert.equal(h.ws.length,0);
});
test('uncertain start/resume transport outcomes stop and withdraw only the bound connection once',async()=>{
  for(const action of ['program_start','program_resume'])for(const failure of ['timeout','network','http','json','mismatch']){
    const h=harness(),attempt=h.c.socket,result=h.c.request(action),rejected=assert.rejects(result);await settle();
    const timer=[...h.timers.values()][0];
    if(failure==='timeout')timer.fn();
    else if(failure==='network')h.http[0].reject(new Error('lost reply'));
    else if(failure==='http')await h.answer(0,{},503);
    else if(failure==='json')h.http[0].resolve({ok:true,json:async()=>{throw Error('truncated JSON');}});
    else await h.answer(0,{type:'result',id:'wrong',ok:true,data:{}});
    await rejected;await settle();timer.fn();await settle();
    assert.equal(h.c.queries.size,0,failure);assert.equal(attempt.closeCount,1,action+'/'+failure);
    assert.deepEqual(h.ws,[{type:'command',id:2,action:'stop',scope:'manual',controller_epoch:'A'}]);
    assert.equal(h.http[0].aborts,1);assert.equal(h.http.length,1);
  }
});
test('normal start rejection and stale start/resume responses never stop a newer controller',async()=>{
  const rejected=harness(),result=rejected.c.request('program_start'),failure=assert.rejects(result,/Admission rejected/);await settle();
  await rejected.answer(0,{type:'result',id:'request-1',ok:false,error:'Admission rejected'});await failure;
  assert.equal(rejected.c.socket.closeCount,0);assert.equal(rejected.ws.length,0);assert.equal(rejected.http[0].aborts,0);
  for(const action of ['program_start','program_resume'])for(const changed of ['epoch','socket'])for(const timedOut of [false,true]){
    const h=harness(),old=h.c.socket,result=h.c.request(action),failure=assert.rejects(result);await settle();
    const timer=[...h.timers.values()][0];if(changed==='epoch')h.c.controllerEpoch='B';else h.c.socket={readyState:1,close(){throw Error('New controller closed');},send(){throw Error('New controller stopped');}};
    if(timedOut)timer.fn();else await h.answer(0,{type:'result',id:'request-1',ok:true,data:{}});
    await failure;await settle();assert.equal(h.ws.length,0);assert.equal(old.closeCount,0);assert.equal(h.http[0].aborts,1);
  }
});
test('actual epoch adoption aborts the old HTTP request and only sends the existing ready handshake',async()=>{
  const h=harness(),result=h.c.request('program_compile',{source:'G1 X1 F600'}),rejected=assert.rejects(result,/Steuerung neu verbunden/);
  const barrier=h.c.request('state_barrier'),oldBarrier=assert.rejects(barrier,/Steuerung neu verbunden/);
  assert.equal(h.c.command('slot_store',{slot:'A'}),false);await settle();
  const invalidated=[],released=[];
  Object.assign(h.c,{readyMode:'live:A',motionNotice:null,limitSuppression:null,programStatus:null,statusError:null,graphicKey:'',
    renderStatus(){},controls(){}});
  h.c.activeJogs.set('X',{axis:'X',button:{classList:{remove:name=>released.push(name)}}});
  h.c.window.PipNcPrograms={updateState(){}};h.c.window.PipNcSettings={invalidateController(){invalidated.push('settings');}};h.c.window.PipNcTools={invalidateController(){invalidated.push('tools');}};
  h.c.$=id=>{if(!h.nodes.has(id))h.nodes.set(id,{classList:{remove(){}}});return h.nodes.get(id);};
  runInContext(source.slice(source.indexOf('function render(next) {'),source.indexOf('function paintState() {')),h.c);
  h.c.render({controller:{...structuredClone(metadata),epoch:'B'},mode:'live',hardware_connected:false,referenced:{X:false,Y:false,Z:false},capabilities:{},build:'fixture'});
  await Promise.all([rejected,oldBarrier]);await settle();assert.equal(h.http[0].options.signal.aborted,true);assert.equal(h.http.length,1);assert.equal(h.c.queries.size,0);
  assert.equal(h.c.pending.size,0);assert.equal(h.c.httpCommands.size,0);assert.equal(h.c.activeJogs.size,0);assert.deepEqual(released,['held']);
  assert.deepEqual(invalidated,['settings','tools']);assert.deepEqual(h.ws.map(frame=>frame.type),['request','ready']);assert.equal(h.ws[1].controller_epoch,'B');assert.equal(h.c.controllerEpoch,'B');
  assert.ok(h.ack.some(event=>event[0]==='end'));assert.equal(h.c.readyMode,'live:B:7');assert.equal(h.ws[1].ui_version,7);
});
test('only a dispatched settings-save receipt survives coordinate epoch invalidation on its same socket and exact request ID',async()=>{
  const h=harness(),saved=h.c.request('settings_save',{values:{axis_max_speed:{Z:20}},revision:'before'});
  const read=h.c.request('settings_read'),discarded=assert.rejects(read,/Steuerung neu verbunden/);await settle();
  const request=JSON.parse(h.http[0].options.body);adoptEpoch(h);await discarded;await settle();
  assert.equal(h.c.queries.size,1);assert.equal(h.http[0].aborts,0);assert.equal(h.http.length,1);
  const data={kind:'configuration',revision:'after',values:{axis_max_speed:{Z:20}}};
  await h.answer(0,{type:'result',id:request.id,ok:true,data});assert.deepEqual(await saved,data);
  assert.equal(h.c.queries.size,0);assert.equal(h.timers.size,0);assert.equal(h.c.state.can_control,false);assert.equal(h.c.controllerEpoch,'B');
  assert.deepEqual(h.ws.map(frame=>frame.type),['ready'],'Receipt creates no owner, motion or replay message');
});
test('epoch change before fetch dispatch never sends an old settings mutation',async()=>{
  const h=harness(),saved=h.c.request('settings_save',{values:{},revision:'before'}),discarded=assert.rejects(saved,/Steuerung neu verbunden/);
  adoptEpoch(h);await discarded;await settle();assert.equal(h.http.length,0);assert.equal(h.c.queries.size,0);
});
test('settings receipt mismatch, replaced socket and timeout remain failures without retries or control actions',async()=>{
  for(const failure of ['id','socket','timeout']){
    const h=harness(),saved=h.c.request('settings_save',{values:{},revision:'before'}),failed=assert.rejects(saved);await settle();adoptEpoch(h);
    if(failure==='socket')h.c.socket={readyState:1,send:()=>{throw Error('No new controller action');}};
    if(failure==='timeout')[...h.timers.values()][0].fn();
    else await h.answer(0,{type:'result',id:failure==='id'?'other-request':JSON.parse(h.http[0].options.body).id,ok:true,data:{saved:true}});
    await failed;assert.equal(h.http.length,1);assert.equal(h.c.queries.size,0);assert.ok(h.ws.every(frame=>frame.type==='ready'));
  }
});
test('a matched settings rejection across epoch is reported concretely, never converted into saved success',async()=>{
  const h=harness(),saved=h.c.request('settings_save',{values:{},revision:'before'}),failed=assert.rejects(saved,/SD-Schreibfehler/);await settle();adoptEpoch(h);
  await h.answer(0,{type:'result',id:JSON.parse(h.http[0].options.body).id,ok:false,error:'SD-Schreibfehler'});await failed;
  assert.equal(h.c.queries.size,0);assert.equal(h.c.state.can_control,false);assert.equal(h.http.length,1);
});
test('READY uses known UI7/8/9/10/11/12, legacy5/6 fallback and cannot acknowledge an unknown future major',()=>{
  for(const [announced,expected] of [[undefined,5],[5,5],[6,6],[7,7],[8,8],[9,9],[10,10],[11,11],[12,12],[13,12],['8',5],['9',5]]){
    const h=harness();Object.assign(h.c,{readyMode:null,motionNotice:null,limitSuppression:null,renderStatus(){},controls(){}});
    runInContext(source.slice(source.indexOf('function render(next) {'),source.indexOf('function paintState() {')),h.c);
    const next={controller:{...metadata,epoch:'A',ui_version:announced},mode:'live',can_control:false,hardware_connected:false,referenced:{X:false,Y:false,Z:false}};
    h.c.render(next);h.c.render(next);
    assert.deepEqual(h.ws,[{type:'ready',ui_version:expected,mode:'live',controller_epoch:'A'}]);assert.equal(h.c.state.can_control,false);
  }
});
test('READY echoes the executing bundle revision on a matching ESP32',()=>{
  const h=harness(),revision='a'.repeat(64);
  Object.assign(h.c,{readyMode:null,pipncGuiRevision:revision,renderStatus(){},controls(){}});
  runInContext(source.slice(source.indexOf('function render(next) {'),source.indexOf('function paintState() {')),h.c);
  const next={controller:{...metadata,epoch:'A',ui_version:12,gui_revision:revision},mode:'live',can_control:false,hardware_connected:false,referenced:{}};
  h.c.render(next);h.c.render(next);
  assert.deepEqual(h.ws,[{type:'ready',ui_version:12,mode:'live',controller_epoch:'A',gui_revision:revision}]);
});
test('actual close handler aborts side requests and invalidates current state without reopening authority',async()=>{
  for(const action of ['tools_read','settings_save']){
  const h=harness();
  Object.assign(h.c,{location:{protocol:'http:',host:'fixture'},observerOnly:true,readyMode:null,signalNodes:new Map(),
    controls(){},renderSignals(){},renderStatus(){},renderPositions(){},renderMachine(){}});
  h.c.stateDisplay.reset=()=>{};h.c.window.PipNcPrograms={updateState(){}};
  h.c.WebSocket=class{static OPEN=1;constructor(){this.readyState=1;}send(raw){h.ws.push(JSON.parse(raw));}};
  h.c.$=id=>{if(!h.nodes.has(id))h.nodes.set(id,{classList:{remove(){}}});return h.nodes.get(id);};
  runInContext(source.slice(source.indexOf('function connect() {'),source.indexOf('$("stop").onclick')),h.c);h.c.connect();
  const result=h.c.request(action),rejected=assert.rejects(result,/Verbindung getrennt/);await settle();h.c.socket.onclose();
  await rejected;await settle();assert.equal(h.http[0].options.signal.aborted,true);assert.equal(h.c.queries.size,0);assert.equal(h.c.state,null);assert.equal(h.c.lastStateAt,0);
  assert.equal(h.ws.length,0);
  }
});
test('ambiguous bulk transport failure leaves the original unacknowledged-command watchdog armed',async()=>{
  const h=harness();h.c.command('clear_offsets');await settle();h.http[0].reject(new Error('connection lost'));await settle();
  assert.equal(h.c.pending.size,1);assert.equal(h.ack.filter(x=>x[0]==='ack').length,0);assert.equal(h.ws.length,0);assert.match(h.errors.at(-1),/connection lost/);
});
test('ESP freshness is clamped to 100..250ms; Pi remains 1000ms',()=>{
  const h=harness();assert.equal(h.c.freshnessWindow({controller:{runtime:'linux',fresh_ms:100}}),1000);
  for(const [fresh_ms,expected] of [[undefined,250],[null,250],['100',250],[NaN,250],[Infinity,250],[-1,100],[99,100],[150,150],[500,250]])assert.equal(h.c.freshnessWindow({controller:{runtime:'esp32-p4',fresh_ms}}),expected);
  h.time(1249);assert.equal(h.c.isFresh(),true);h.time(1250);assert.equal(h.c.isFresh(),false);
  assert.equal(h.c.command('home'),false);assert.equal(h.ws.length,0);assert.equal(h.http.length,0);
});
test('a latched protocol reload blocks all new requests/claims but keeps explicit open-socketSTOP',async()=>{
  const h=harness();h.c.uiReloadRequired=true;
  assert.equal(h.c.isFresh(),false);assert.equal(h.c.command('take_control'),false);assert.equal(h.c.command('home'),false);
  await assert.rejects(h.c.request('settings_read'),/Seite neu laden/);assert.equal(h.http.length,0);assert.equal(h.ws.length,0);
  assert.equal(h.c.command('stop'),true);assert.equal(h.ws.length,1);assert.equal(h.ws[0].action,'stop');
});
test('page reads share one bulk exchange and obsolete queued navigation never becomes a request',async()=>{
  const h=harness();h.c.activePage='gcode';
  const compile=h.c.request('program_compile',{source:'G1 X1 F600'});await settle();
  h.c.activePage='settings';const old=h.c.request('settings_read'),obsolete=assert.rejects(old,/Leseansicht/);
  h.c.activePage='tools';const tools=h.c.request('tools_read');await obsolete;await settle();
  assert.equal(h.http.length,1);assert.equal(h.c.queries.size,1);
  await h.answer(0,{type:'result',id:JSON.parse(h.http[0].options.body).id,ok:true,data:{key:'compile'}});await compile;await settle();
  assert.equal(h.http.length,2);assert.equal(JSON.parse(h.http[1].options.body).action,'tools_read');
  await h.answer(1,{type:'result',id:JSON.parse(h.http[1].options.body).id,ok:true,data:{revision:'tools'}});
  assert.equal((await tools).revision,'tools');assert.equal(h.c.queries.size,0);assert.equal(h.ws.length,0);
});
test('pending duplicate reads coalesce; writes and motion requests are never queued behind a read',async()=>{
  const h=harness(),read=h.c.request('settings_read');await settle();
  const one=h.c.request('tools_read'),two=h.c.request('tools_read');assert.equal(one,two);
  for(const action of ['settings_save','tools_save','program_save','program_start','program_resume'])await assert.rejects(h.c.request(action),/Dateizugriff/);
  assert.equal(h.c.command('slot_store',{slot:'A'}),false);
  assert.equal(h.c.command('stop'),true);assert.equal(h.ws.at(-1).action,'stop');assert.equal(h.http.length,1);
  await h.answer(0,{type:'result',id:JSON.parse(h.http[0].options.body).id,ok:true,data:{revision:'settings'}});await read;await settle();
  assert.equal(h.http.length,2);await h.answer(1,{type:'result',id:JSON.parse(h.http[1].options.body).id,ok:true,data:{revision:'tools'}});await one;
  assert.equal(h.http.length,2);assert.equal(h.c.pending.size,1,'Only the explicit STOP awaits its ordinary ACK');
});
test('write commit receipts retain exact resource/socket/request binding across an epoch and do not replay writes',async()=>{
  for(const [action,resource] of [['tools_save','tools'],['program_save','program:part.nc'],['program_delete','program:part.nc']]){
    const h=harness(),commits=[];h.c.window.PipNcCommitReceipt={record:(commit,key)=>commits.push({commit,key})};
    const saved=h.c.request(action,{name:'part.nc',revision:'before'});await settle();adoptEpoch(h);
    const commit={committed:true,cleanup_required:true,message:{id:9010,params:{actual:5}}};
    await h.answer(0,{type:'result',id:JSON.parse(h.http[0].options.body).id,ok:true,data:{commit}});assert.deepEqual((await saved).commit,commit);
    assert.deepEqual(commits,[{commit,key:resource}]);assert.equal(h.http.length,1);assert.ok(h.ws.every(frame=>frame.type==='ready'));
  }
  const h=harness(),commits=[];h.c.window.PipNcCommitReceipt={record:(commit,key)=>commits.push({commit,key})};
  assert.equal(h.c.command('slot_store',{slot:'A'}),true);await settle();
  const commit={committed:true,cleanup_required:false,message:null};await h.answer(0,{type:'ack',id:JSON.parse(h.http[0].options.body).id,commit});
  assert.deepEqual(commits,[{commit,key:'pos'}]);assert.equal(h.c.pending.size,0);
});

test('advertised UI12 short program requests bypass a busy bulk channel without carrying source or queuing motion',async()=>{
  const command_requests=['program_pause','program_resume','program_abort','program_override','program_start'];
  const h=harness({...metadata,ui_version:12,command_requests});
  const read=h.c.request('tools_read');await settle();assert.equal(h.http.length,1);
  for(const action of command_requests.slice(0,4)){
    const result=h.c.request(action,{job_id:7,key:'fixture',percent:50});
    const sent=h.ws.at(-1);assert.equal(sent.action,action);assert.equal(sent.type,'request');
    assert.equal(sent.data.source,undefined);assert.equal(h.http.length,1);
    h.c.receiveReply({type:'result',id:sent.id,ok:true,data:{accepted:true}},h.c.socket);
    assert.equal((await result).accepted,true);
  }
  await assert.rejects(h.c.request('program_start',{source:'G1 X1'}),/Dateizugriff/);
  assert.equal(h.ws.length,4);assert.equal(h.http.length,1);
  await h.answer(0,{type:'result',id:JSON.parse(h.http[0].options.body).id,ok:true,data:{}});await read;
});
test('unconfirmed UI12 WS resume uses the same fail-closed STOP and owner withdrawal as HTTP start',async()=>{
  const h=harness({...metadata,ui_version:12,command_requests:['program_resume']});
  const result=h.c.request('program_resume',{job_id:7}),failed=assert.rejects(result,/nicht bestätigt/);
  assert.equal(h.http.length,0);assert.equal(h.ws.length,1);
  [...h.timers.values()][0].fn();await failed;
  assert.deepEqual(h.ws.map(x=>x.action),['program_resume','stop']);
  assert.equal(h.c.isFresh(),false);assert.equal(h.c.socket.closeCount,1);
  assert.equal(h.c.queries.size,0);assert.equal(h.http.length,0);
});
