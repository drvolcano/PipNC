import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {createContext,runInContext} from 'node:vm';

const source=readFileSync(new URL('../../src/frontend/pages/settings/controller.js',import.meta.url),'utf8');
const panel=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');
class Element{
  constructor(tag='div'){this.tag=tag;this.children=[];this.hidden=false;this.disabled=false;this.textContent='';this.handlers=new Map();this.attributes={};}
  append(...nodes){this.children.push(...nodes);}
  setAttribute(key,value){this.attributes[key]=value;}
  addEventListener(type,handler){this.handlers.set(type,handler);}
  find(id){return this.id===id?this:this.children.map(node=>node.find(id)).find(Boolean);}
}
const settle=async()=>{for(let i=0;i<12;i++)await Promise.resolve();};
function deferred(){let resolve,reject;const promise=new Promise((yes,no)=>{resolve=yes;reject=no;});return {promise,resolve,reject};}
function status(overrides={}){
  return {ok:true,controller_epoch:7,server_time_us:1000000,mode:'idle',boot_verified:true,ethernet_ready:true,control_configured:true,
    shadow_passed:false,shadow_active:false,benchmark_active:false,program_preparing:false,program_ready:false,workspace_pending:false,
    machine_config:{valid:true},master:{opened:false,state:'stopped',outputs:Array(25).fill(0),all_outputs_zero:true},
    control:{sample_us:0,enable_mask:0,program_active:false,recovery_active:false,planned_velocity:[0,0,0],output_velocity:[0,0,0]},...overrides};
}
function view(overrides={}){return {seq:1,can_control:true,busy:false,controller:{runtime:'esp32-p4',epoch:'p4-0000000000000007'},...overrides};}
function harness({observe=false,initialized=true}={}){
  let time=100,serial=0;const timers=new Map(),calls=[],rpcs=[],commands=[],notices=[],events=new Map(),diagnostic=new Element('section'),par=new Element('section');diagnostic.id='diagnostic-view';par.id='settings-view';
  const document={hidden:false,getElementById:id=>id==='settings-view'?par:diagnostic.find(id),createElement:tag=>new Element(tag),addEventListener:(type,fn)=>events.set(type,fn)};
  const context=createContext({window:{location:{search:observe?'?observe=1':''},addEventListener:(type,fn)=>events.set(type,fn)},document,performance:{now:()=>time},URLSearchParams,AbortController,
    setTimeout:(fn,delay)=>{const id=++serial;timers.set(id,{fn,at:time+delay});return id;},clearTimeout:id=>timers.delete(id),
    fetch:(url,options)=>{const reply=deferred();calls.push({url,options,...reply});return reply.promise;}});
  runInContext(source,context);const ui=context.window.PipNcMaintenance;
  const api={status:notice=>notices.push(notice),request:(action,data)=>{const call=deferred();rpcs.push({action,data,...call});return call.promise;},command:action=>{commands.push(action);return true;}};
  if(initialized)ui.init(api);
  const find=id=>diagnostic.find('maintenance-'+id),respond=(index,data,ok=true)=>calls[index].resolve({ok,json:async()=>structuredClone(data)});
  return {ui,calls,rpcs,commands,notices,api,diagnostic,par,document,events,find,respond,get time(){return time;},set time(value){time=value;},
    async advance(ms){time+=ms;const ready=[...timers.entries()].filter(([,timer])=>timer.at<=time);for(const [id,timer] of ready)if(timers.delete(id))timer.fn();await settle();},
    click(name,trusted=true){find(name).handlers.get('click')({isTrusted:trusted});},
    fresh(sequence=2,overrides={}){ui.update(view({seq:sequence,...overrides}));},
  };
}
async function current(h,overrides={}){h.ui.update(view());assert.equal(h.calls.length,1);h.respond(0,status(overrides));await settle();}

test('Pi has no section/poll, ESP mounts once and never starts anything automatically',async()=>{
  const h=harness();h.ui.update({seq:1,controller:{runtime:'pi'},can_control:true});await h.advance(1000);assert.equal(h.calls.length,0);assert.equal(h.find('start'),undefined);
  h.ui.update(view());const section=h.diagnostic.find('controller-maintenance');assert.ok(section);assert.equal(h.diagnostic.children.length,1);
  for(let seq=2;seq<=22;seq++)h.fresh(seq);assert.equal(h.calls.length,1);assert.equal(h.calls[0].url,'/api/status');assert.equal(h.calls[0].options.method,'GET');
  assert.equal(h.calls[0].options.credentials,'same-origin');assert.equal(h.calls[0].options.cache,'no-store');
  h.respond(0,status());await settle();assert.equal(h.find('start').disabled,false);assert.equal(h.find('shadow').disabled,false);assert.equal(h.find('stop').disabled,true);
  assert.equal(h.find('shadow').textContent,'Echtzeitprüfung · Ausgänge aus');
  assert.deepEqual(section.children[0].children.filter(node=>node.tag==='p').map(node=>node.id),['maintenance-status','maintenance-feedback'],'only actual status and feedback remain as paragraphs');
  assert.equal(h.calls.some(call=>call.options.method==='POST'),false);
});
test('maintenance belongs to the CAT footer and visible PAR never starts status polling',async()=>{
  const h=harness();h.diagnostic.hidden=true;h.par.hidden=false;h.ui.update(view());await h.advance(1000);
  assert.ok(h.diagnostic.find('controller-maintenance'));assert.equal(h.par.children.length,0);assert.equal(h.calls.length,0);assert.equal(h.rpcs.length,0);assert.equal(h.commands.length,0);
  h.diagnostic.hidden=false;h.par.hidden=true;h.fresh(2);assert.equal(h.calls.length,1);assert.equal(h.calls[0].url,'/api/status');
});
test('observer and unowned sessions remain read-only even with good native diagnostics',async()=>{
  for(const options of [{observe:true},{observe:false}]){
    const h=harness(options);await current(h);if(!options.observe)h.fresh(2,{can_control:false});
    for(const name of ['start','shadow','stop']){assert.equal(h.find(name).disabled,true);h.click(name);}
    await settle();assert.equal(h.calls.length,1);assert.equal(h.rpcs.length,0);assert.equal(h.commands.length,0);assert.match(h.find('feedback').textContent,/Nur Anzeige/);
  }
});
test('a fresh same-epoch claim clears the old read-only hint without relaxing native maintenance gates',async()=>{
  const h=harness();h.ui.update(view({can_control:false}));
  h.respond(0,status({mode:'running',shadow_passed:false,master:{opened:true,state:'operational',outputs:Array(25).fill(0),all_outputs_zero:true},control:{...status().control,sample_us:999999}}));await settle();
  assert.match(h.find('feedback').textContent,/Nur Anzeige/);
  h.fresh(2,{can_control:true});assert.equal(h.find('feedback').textContent,'');
  assert.equal(h.find('start').disabled,true);assert.equal(h.find('shadow').disabled,true);assert.equal(h.find('stop').disabled,false);
  assert.doesNotMatch(h.find('status').textContent,/Echtzeitprüfung/);
  assert.equal(h.rpcs.length,0);assert.equal(h.commands.length,0);
  h.fresh(3,{can_control:false});assert.match(h.find('feedback').textContent,/Nur Anzeige/);
  h.fresh(3,{can_control:true});assert.match(h.find('feedback').textContent,/Nur Anzeige/,'a replay cannot restore ownership or clear the hint');
  assert.equal(h.find('stop').disabled,true);
  h.fresh(4,{can_control:true});assert.equal(h.find('feedback').textContent,'');assert.equal(h.find('stop').disabled,false);
});
test('fresh owned frames preserve actual action and HTTP errors instead of clearing all feedback',async()=>{
  const h=harness();await current(h);h.click('start');h.rpcs[0].reject(Error('Machine.ini wurde inzwischen geändert.'));await settle();
  h.fresh(2);assert.equal(h.find('feedback').textContent,'Machine.ini wurde inzwischen geändert.');
  const failed=harness();failed.ui.update(view());failed.calls[0].reject(Error('Wartungsstatus: HTTP 503.'));await settle();
  failed.fresh(2);assert.equal(failed.find('feedback').textContent,'Wartungsstatus: HTTP 503.');
  for(const button of ['start','shadow','stop'])assert.equal(failed.find(button).disabled,true,'a failed status query remains a closed gate');
});
test('a stale view recovers only on a new owned frame and clears its automatic connection hint',async()=>{
  const h=harness();await current(h);h.time+=251;h.ui.update(view());
  assert.equal(h.find('feedback').textContent,'Keine aktuelle Bedienverbindung.');assert.equal(h.find('start').disabled,true);
  h.ui.update(view());assert.equal(h.find('feedback').textContent,'Keine aktuelle Bedienverbindung.','a replay cannot clear a freshness warning');
  h.fresh(2,{can_control:false});assert.match(h.find('feedback').textContent,/Nur Anzeige/);assert.equal(h.find('start').disabled,true);
  h.fresh(3,{can_control:true});assert.equal(h.find('feedback').textContent,'');assert.equal(h.find('start').disabled,false);
  h.time+=251;h.fresh(3);assert.equal(h.find('feedback').textContent,'Keine aktuelle Bedienverbindung.');
  h.fresh(4,{can_control:true});assert.equal(h.find('feedback').textContent,'');assert.equal(h.find('start').disabled,false);
});
test('native closed/config/boot/outputs/job state controls Start and Shadow, not fabricated UI readiness',async()=>{
  for(const [key,value] of [['boot_verified',false],['ethernet_ready',false],['program_ready',true],['program_preparing',true],['shadow_active',true],['benchmark_active',true]]){
    const h=harness();await current(h,{[key]:value});assert.equal(h.find('start').disabled,true,key);if(key!=='ethernet_ready')assert.equal(h.find('shadow').disabled,true,key);
  }
  const bad=harness();await current(bad,{machine_config:{valid:false}});assert.equal(bad.find('start').disabled,true);assert.equal(bad.find('shadow').disabled,true);
  const outputs=harness();const data=status();data.master.outputs[0]=1;data.master.all_outputs_zero=false;await current(outputs,data);assert.equal(outputs.find('start').disabled,true);assert.equal(outputs.find('shadow').disabled,true);
  const open=harness();await current(open,{mode:'running',master:{opened:true,state:'operational',outputs:Array(25).fill(0),all_outputs_zero:true},control:{...status().control,sample_us:999999}});assert.equal(open.find('start').disabled,true);assert.equal(open.find('shadow').disabled,true);assert.equal(open.find('stop').disabled,false);
});
test('one explicit trusted action uses the normal session RPC, never raw POST or an owner/HOME operation',async()=>{
  const h=harness();await current(h);h.click('shadow',false);assert.equal(h.calls.length,1);
  h.click('shadow');h.click('shadow');await settle();assert.equal(h.calls.length,1);assert.equal(h.rpcs.length,1);
  assert.equal(h.rpcs[0].action,'controller_shadow');assert.deepEqual(Object.keys(h.rpcs[0].data),[]);
  assert.equal(h.find('start').disabled,true);assert.equal(h.find('shadow').disabled,true);
  h.rpcs[0].resolve({accepted:true,message:'Auftrag angenommen; tatsächlichen Status abwarten.'});await settle();
  assert.match(h.find('status').textContent,/nicht aktuell/);assert.doesNotMatch(h.find('status').textContent,/bestanden/);
  assert.match(h.find('feedback').textContent,/angenommen/);assert.equal(h.calls.some(c=>c.options.method!=='GET'),false);assert.equal(h.commands.length,0);
});
test('Start is a session RPC and CAT Stop is the explicit master_stop WS command',async()=>{
  for(const [name,data] of [['start',{}],['stop',{mode:'fault'}]]){
    const h=harness();await current(h,data);h.click(name);assert.equal(h.calls.length,1);
    if(name==='start'){assert.equal(h.rpcs.length,1);assert.equal(h.rpcs[0].action,'controller_start');assert.deepEqual(Object.keys(h.rpcs[0].data),[]);assert.equal(h.commands.length,0);}
    else{assert.deepEqual(h.commands,['master_stop']);assert.equal(h.rpcs.length,0);assert.match(h.find('feedback').textContent,/STOP gesendet/);}
  }
});
test('same-sequence rerenders never refresh stale ownership, including direct handler invocation',async()=>{
  const h=harness();await current(h);h.time+=251;h.ui.update(view());assert.equal(h.find('start').disabled,true);h.click('start');assert.equal(h.calls.length,1);assert.equal(h.rpcs.length,0);
  h.fresh(2);assert.equal(h.find('start').disabled,false);h.ui.update(null);assert.equal(h.diagnostic.find('controller-maintenance').hidden,false);assert.equal(h.find('start').disabled,true);h.click('start');assert.equal(h.calls.length,1);assert.equal(h.rpcs.length,0);
});
test('status requests are single-flight, bounded and never catch up as a queue',async()=>{
  const h=harness();h.ui.update(view());for(let seq=2;seq<=50;seq++)h.fresh(seq);assert.equal(h.calls.length,1);
  await h.advance(751);assert.equal(h.calls[0].options.signal.aborted,true);assert.match(h.find('status').textContent,/nicht aktuell/);
  await h.advance(1000);h.fresh(51);assert.equal(h.calls.length,1); /* Ignoring Abort cannot create a second in-flight GET. */
  h.respond(0,status());await settle();assert.equal(h.find('start').disabled,true);await h.advance(1000);assert.equal(h.calls.length,2);
});
test('replayed status timestamp and stale native running sample fail closed',async()=>{
  const h=harness();await current(h);await h.advance(1000);h.fresh(2);assert.equal(h.calls.length,2);h.respond(1,status());await settle();assert.equal(h.find('start').disabled,true);
  const old=harness();await current(old,{mode:'running',control:{...status().control,sample_us:980000}});assert.equal(old.find('stop').disabled,true);assert.match(old.find('status').textContent,/nicht aktuell/);
});
test('epoch/adapter changes abort requests and ignore delayed replies',async()=>{
  const h=harness();h.ui.update(view());h.ui.update({seq:2,controller:{runtime:'pi'},can_control:true});assert.equal(h.calls[0].options.signal.aborted,true);h.respond(0,status());await settle();assert.equal(h.diagnostic.find('controller-maintenance').hidden,true);
  const next=harness();await current(next);next.click('start');next.fresh(2,{controller:{runtime:'esp32-p4',epoch:'p4-0000000000000008'}});
  next.rpcs[0].resolve({accepted:true,message:'OLD ACK MUST NOT APPEAR'});await settle();assert.doesNotMatch(next.find('feedback').textContent,/OLD ACK/);assert.equal(next.find('start').disabled,true);
});
test('backend errors remain factual; hidden pages do not poll or mutate the controller',async()=>{
  const h=harness();await current(h);h.click('start');h.rpcs[0].reject(Error('Machine.ini wurde inzwischen geändert.'));await settle();assert.match(h.find('feedback').textContent,/Machine.ini wurde/);
  const hidden=harness();hidden.diagnostic.hidden=true;hidden.ui.update(view());await hidden.advance(1000);assert.equal(hidden.calls.length,0);
  hidden.diagnostic.hidden=false;hidden.fresh(2);assert.equal(hidden.calls.length,1);hidden.document.hidden=true;hidden.events.get('visibilitychange')();assert.equal(hidden.calls[0].options.signal.aborted,true);assert.equal(hidden.find('start').disabled,true);assert.equal(hidden.calls.length,1);
});

test('a pointer gesture cannot fall through when a disabled action becomes available or an epoch changes',async()=>{
  const h=harness();h.ui.update(view());const button=h.find('start');
  button.handlers.get('pointerdown')({isTrusted:true,button:0,isPrimary:true,pointerId:1});
  h.respond(0,status());await settle();assert.equal(button.disabled,false);
  button.handlers.get('click')({isTrusted:true,detail:1,pointerType:'mouse',pointerId:1});assert.equal(h.calls.length,1);assert.equal(h.rpcs.length,0);
  button.handlers.get('pointerdown')({isTrusted:true,button:0,isPrimary:true,pointerId:2});
  h.fresh(2,{can_control:false});h.fresh(3,{can_control:true});
  button.handlers.get('click')({isTrusted:true,detail:1,pointerType:'mouse',pointerId:2});assert.equal(h.calls.length,1);assert.equal(h.rpcs.length,0);
  button.handlers.get('pointerdown')({isTrusted:true,button:0,isPrimary:true,pointerId:3});
  button.handlers.get('pointercancel')();button.handlers.get('click')({isTrusted:true,detail:1,pointerType:'touch',pointerId:3});assert.equal(h.calls.length,1);assert.equal(h.rpcs.length,0);
  button.handlers.get('pointerdown')({isTrusted:true,button:0,isPrimary:true,pointerId:4});
  button.handlers.get('click')({isTrusted:true,detail:1,pointerType:'mouse',pointerId:4});assert.equal(h.calls.length,1);assert.equal(h.rpcs.length,1);
});

test('real first-boot pending workspace permits only closed zero-output Start/Shadow to obtain the first native ACK',async()=>{
  const h=harness();await current(h,{workspace_pending:true});assert.equal(h.find('start').disabled,false);assert.equal(h.find('shadow').disabled,false);
  h.click('start');assert.equal(h.rpcs[0].action,'controller_start');assert.equal(h.calls.length,1);
  const running=harness();await current(running,{mode:'configuring',workspace_pending:true,master:{opened:true,state:'operational',outputs:Array(25).fill(0),all_outputs_zero:true},control:{...status().control,sample_us:999999}});
  assert.equal(running.find('start').disabled,true);assert.equal(running.find('shadow').disabled,true);assert.equal(running.find('stop').disabled,false);
});

test('repeated older WS frames cannot reset their sequence watermark and regain maintenance permission',async()=>{
  const h=harness();await current(h);h.fresh(20);assert.equal(h.find('start').disabled,false);
  for(let n=0;n<3;n++)h.fresh(2);assert.equal(h.find('start').disabled,true);h.click('start');assert.equal(h.calls.length,1);assert.equal(h.rpcs.length,0);
  h.fresh(20);assert.equal(h.find('start').disabled,true);h.fresh(21);assert.equal(h.find('start').disabled,false);
});

test('the real panel init binds its existing request and command functions; missing init cannot start',async()=>{
  let wired;const request=()=>{},command=()=>{};
  const line=panel.match(/window\.PipNcMaintenance\?\.init\(\{request,command,status:.*\}\);/);
  const errors=[];assert.ok(line);runInContext(line[0],createContext({window:{PipNcMaintenance:{init:api=>wired=api}},request,command,showError:text=>errors.push(text)}));
  assert.equal(wired.request,request);assert.equal(wired.command,command);
  wired.status({text:'Fehler'});assert.deepEqual(errors,['Fehler']);
  const h=harness({initialized:false});await current(h);h.click('start');h.click('shadow');
  assert.equal(h.rpcs.length,0);assert.equal(h.find('start').disabled,true);
  h.ui.init(h.api);assert.equal(h.find('start').disabled,false);assert.equal(h.rpcs.length,0);
  assert.doesNotMatch(source,/Basic|method:\s*['"]POST|fetch\(['"]\/api\/['"]\s*\+/);
});
test('an accepted reply only invalidates status; a later native mode supplies the real state',async()=>{
  const h=harness();await current(h);h.click('start');h.rpcs[0].resolve({accepted:true});await settle();
  assert.match(h.find('status').textContent,/nicht aktuell/);assert.equal(h.find('stop').disabled,true);
  await h.advance(1000);h.fresh(2,{busy:true});h.respond(1,status({server_time_us:2000000,mode:'starting'}));await settle();
  assert.match(h.find('status').textContent,/wird gestartet/);assert.equal(h.find('start').disabled,true);assert.equal(h.find('stop').disabled,false);
  assert.equal(h.rpcs.length,1);assert.equal(h.commands.length,0);
});
test('STOP bypasses an in-flight RPC and discards its late reply without queuing another action',async()=>{
  const h=harness();await current(h);h.click('shadow');await h.advance(1000);h.fresh(2,{busy:true});
  h.respond(1,status({server_time_us:2000000,mode:'shadow',shadow_active:true}));await settle();
  assert.equal(h.find('stop').disabled,false);h.click('stop');assert.deepEqual(h.commands,['master_stop']);
  assert.equal(h.rpcs.length,1);assert.equal(h.calls.length,2);assert.match(h.find('feedback').textContent,/STOP gesendet/);
  h.rpcs[0].resolve({accepted:true,message:'OLD START ACK'});await settle();
  assert.doesNotMatch(h.find('feedback').textContent,/OLD START/);assert.equal(h.rpcs.length,1);assert.equal(h.calls.every(call=>call.options.method==='GET'),true);
});
test('rejected or unconfirmed RPCs never retry or fabricate a successful native mode',async()=>{
  for(const result of [{accepted:false,error:'Controller bleibt aus.'},{}]){
    const h=harness();await current(h);h.click('start');h.rpcs[0].resolve(result);await settle();
    assert.match(h.find('status').textContent,/EtherCAT aus/);assert.match(h.find('feedback').textContent,/Controller bleibt aus|Aktion abgelehnt/);assert.equal(h.rpcs.length,1);
  }
  const h=harness();await current(h);h.click('start');h.time+=2001;h.fresh(2);await h.advance(0);
  assert.match(h.find('feedback').textContent,/Keine bestätigte Antwort/);assert.equal(h.rpcs.length,1);
  h.rpcs[0].resolve({accepted:true,message:'LATE ACK'});await settle();assert.doesNotMatch(h.find('feedback').textContent,/LATE ACK/);assert.equal(h.commands.length,0);
});
test('hidden/disconnected generations ignore pending replies and a failed STOP is not reported as sent',async()=>{
  for(const hidden of [true,false]){
    const h=harness();await current(h);h.click('start');
    if(hidden){h.document.hidden=true;h.events.get('visibilitychange')();}else h.ui.update(null);
    h.rpcs[0].resolve({accepted:true,message:'STALE ACK'});await settle();assert.doesNotMatch(h.find('feedback').textContent,/STALE ACK/);assert.equal(h.rpcs.length,1);
  }
  const h=harness();await current(h,{mode:'fault'});h.ui.init({...h.api,command:()=>false});h.click('stop');
  assert.match(h.find('feedback').textContent,/STOP nicht gesendet/);assert.equal(h.rpcs.length,0);
});

test('UI12 maintenance uses native permission and the existing session channel without another status poll or duplicate feedback',async()=>{
 const h=harness(),permissions={controller_start:{allowed:true},controller_shadow:{allowed:false},master_stop:{allowed:true}};
 const next=seq=>view({seq,busy:true,hardware_connected:false,controller:{runtime:'esp32-p4',ui_version:12,epoch:'p4-0000000000000007',permissions}});
 h.ui.update(next(1));await h.advance(1000);assert.equal(h.calls.length,0);h.ui.update(next(2));assert.equal(h.find('start').disabled,false);assert.equal(h.find('shadow').disabled,true);assert.equal(h.find('stop').disabled,false);
 assert.equal(h.find('status').hidden,true);assert.equal(h.find('feedback').hidden,true);h.click('start');assert.equal(h.rpcs.length,1);assert.equal(h.rpcs[0].action,'controller_start');h.rpcs[0].reject(Error('Konkreter RPC-Fehler.'));await settle();assert.equal(h.notices.at(-1).text,'Konkreter RPC-Fehler.');assert.equal(h.find('feedback').textContent,'');
 h.click('stop');assert.deepEqual(h.commands,['master_stop']);assert.equal(h.calls.length,0);await h.advance(10000);h.ui.update(next(2));assert.equal(h.calls.length,0);assert.equal(h.find('start').disabled,true,'same UI snapshot cannot remain an action grant after250ms');
 h.ui.update(next(3));h.click('shadow');assert.equal(h.rpcs.length,1);permissions.controller_start.allowed=false;h.ui.update(next(4));h.click('start');assert.equal(h.rpcs.length,1);
});
