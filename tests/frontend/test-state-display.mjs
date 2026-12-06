// Real panel queue/transport functions with bounded, deterministic browser fakes.
// No server, network, controller or machine is contacted.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {createContext,runInContext,Script} from 'node:vm';

const source=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');
new Script(source);
const queueSource=source.slice(source.indexOf('function createStateDisplay('),source.indexOf('function syncPositionDisplay('));
const connectionSource=source.slice(source.indexOf('function forgetJog('),source.indexOf('function startJog('))+
  source.slice(source.indexOf('const guiReloadKey='),source.indexOf('$("stop").onclick'));
const settle=()=>new Promise(resolve=>setImmediate(resolve));
const next=(seq,epoch='A',changes={})=>({type:'state',seq,controller:{epoch},...changes});

function harness(){
  let time=0,id=0,visible=true;
  const frames=new Map(),timers=new Map(),paints=[],syncs=[],accepted=[],barriers=[];
  const c=createContext({});runInContext(queueSource,c);
  const display=c.createStateDisplay({now:()=>time,visible:()=>visible,
    frame:callback=>{frames.set(++id,callback);return id;},cancel:key=>frames.delete(key),
    timer:(callback,ms)=>{timers.set(++id,{callback,at:time+ms});return id;},clearTimer:key=>timers.delete(key),
    paint:state=>paints.push(state),sync:(waiting,failed)=>syncs.push({waiting,failed}),
    barrier:()=>new Promise((resolve,reject)=>barriers.push({resolve,reject}))});
  return {display,frames,timers,paints,syncs,accepted,barriers,
    receive(state){return display.receive(state,s=>accepted.push(s));},
    time:value=>{time=value;},visible:value=>{visible=value;},
    paint(){const batch=[...frames];frames.clear();for(const [,callback] of batch)callback();},
    timeout(){const due=[...timers].filter(([,t])=>t.at<=time);for(const [key,t] of due){timers.delete(key);t.callback();}}};
}

test('a buffered burst accepts every safety state immediately but paints only the newest one',()=>{
  const h=harness();
  for(let seq=1;seq<=41;seq++)h.receive(next(seq,'A',{absolute:{X:seq,Y:-seq,Z:0},can_control:seq!==20,fault:seq===21}));
  assert.equal(h.accepted.length,41);assert.equal(h.accepted[19].can_control,false);assert.equal(h.accepted[20].fault,true);
  assert.equal(h.paints.length,0);assert.equal(h.frames.size,1);
  h.paint();assert.equal(h.paints.length,1);assert.equal(h.paints[0].seq,41);
  assert.equal(h.barriers.length,0);
  assert.equal(h.receive(next(40)),false);assert.equal(h.receive(next(41)),false);
  assert.equal(h.receive(next(NaN)),false);assert.equal(h.accepted.length,41);
});

test('stall discards old position paints and requires one read reply then two increasing states',async()=>{
  const h=harness();h.receive(next(1));h.paint();
  h.time(700);
  for(let seq=2;seq<=35;seq++)h.receive(next(seq));
  await settle();h.paint();
  assert.equal(h.display.syncing(),true);assert.equal(h.paints.length,1);assert.equal(h.barriers.length,1);
  assert.equal(h.accepted.length,35,'Fault and permission state acceptance never waits for the read barrier');
  h.receive(next(36));h.receive(next(37));h.paint();
  assert.equal(h.paints.length,1,'States before the correlated reply cannot satisfy the barrier');
  h.time(750);h.barriers[0].resolve({program:{run_id:'not-adopted'}});await settle();
  h.receive(next(40));h.paint();assert.equal(h.display.syncing(),true);
  h.receive(next(40));h.paint();assert.equal(h.display.syncing(),true,'Duplicate sequence does not count');
  h.receive(next(45));assert.equal(h.display.syncing(),false);h.paint();
  assert.equal(h.paints.at(-1).seq,45);assert.equal(h.paints.length,2);
  assert.equal(h.barriers.length,1,'A queued burst never retries or claims control');
});

test('a long paint gap also synchronizes when state deliveries themselves kept arriving',async()=>{
  const h=harness();h.receive(next(1));h.paint();
  for(let seq=2;seq<=15;seq++){h.time(seq*50);h.receive(next(seq));}
  await settle();h.paint();
  assert.equal(h.display.syncing(),true);assert.equal(h.paints.length,1);assert.equal(h.barriers.length,1);
});

test('tab return and page changes cannot paint pre-barrier coordinates',async()=>{
  const h=harness();h.receive(next(1));h.paint();
  h.visible(false);for(let seq=2;seq<=30;seq++)h.receive(next(seq));
  assert.equal(h.frames.size,0);h.visible(true);h.display.resume();
  for(let i=0;i<3;i++)h.display.requestPaint();h.paint();await settle();
  assert.equal(h.paints.length,1);assert.equal(h.barriers.length,0,'Resume waits for a new state before sending the read');
  h.receive(next(35));await settle();assert.equal(h.barriers.length,1);
  h.barriers[0].resolve();await settle();h.receive(next(36));h.paint();
  assert.equal(h.paints.length,1);h.receive(next(38));h.paint();assert.equal(h.paints.at(-1).seq,38);
});

test('epoch and socket resets discard pending frames and obsolete barrier results',async()=>{
  const h=harness();h.receive(next(1));const oldFrame=[...h.frames.values()][0];
  h.receive(next(2,'B'));oldFrame();assert.equal(h.paints.length,0);h.paint();assert.equal(h.paints.at(-1).controller.epoch,'B');
  h.display.resume();h.receive(next(3,'B'));await settle();assert.equal(h.barriers.length,1);
  h.receive(next(4,'C'));await settle();assert.equal(h.barriers.length,2);
  h.barriers[0].resolve();await settle();h.receive(next(5,'C'));h.receive(next(6,'C'));h.paint();assert.equal(h.display.syncing(),true);
  h.barriers[1].resolve();await settle();h.receive(next(7,'C'));h.receive(next(8,'C'));h.paint();assert.equal(h.paints.at(-1).seq,8);
  h.display.resume();h.receive(next(9,'C'));await settle();h.display.reset();
  h.barriers[2].resolve();await settle();assert.equal(h.frames.size,0);
  assert.equal(h.receive(next(1,'new-server')),true,'A new socket can legitimately start with a smaller sequence');
  h.paint();assert.equal(h.paints.at(-1).controller.epoch,'new-server');
});

test('the entire barrier and two-state phase shares one bounded deadline, without retry',async()=>{
  const h=harness();h.receive(next(1));h.paint();h.display.resume();h.receive(next(2));await settle();
  h.time(450);h.barriers[0].resolve();await settle();h.receive(next(3));
  h.time(501);h.receive(next(4));h.paint();
  assert.equal(h.display.syncing(),true);assert.deepEqual(h.syncs.at(-1),{waiting:true,failed:true});
  for(let seq=5;seq<50;seq++)h.receive(next(seq));await settle();h.paint();
  assert.equal(h.barriers.length,1);assert.equal(h.paints.length,1);
  const late=harness();late.receive(next(1));late.paint();late.display.resume();late.receive(next(2));await settle();
  late.time(600);late.barriers[0].resolve();await settle();late.receive(next(3));late.receive(next(4));late.paint();
  assert.equal(late.display.syncing(),true);assert.equal(late.paints.length,1);
});

test('read rejection and timeout keep positions hidden and never retry automatically',async()=>{
  for(const failure of ['reject','timeout']){
    const h=harness();h.receive(next(1));h.paint();h.display.resume();h.receive(next(2));await settle();
    if(failure==='reject'){h.barriers[0].reject(new Error('offline'));await settle();}
    else{h.time(501);h.timeout();}
    h.receive(next(3));h.receive(next(4));h.paint();
    assert.equal(h.display.syncing(),true);assert.equal(h.paints.length,1);assert.equal(h.barriers.length,1);
  }
});

test('real WebSocket handlers deliver ACK/results immediately and ignore obsolete socket callbacks',()=>{
  const nodes=new Map(),sockets=[],events=[],pending=new Map([[7,0]]),queries=new Map();
  const c=createContext({location:{protocol:'http:',host:'fixture'},observerOnly:true,
    socket:null,lastStateAt:0,performance:{now:()=>25},pending,queries,httpCommands:new Map(),controllerEpoch:'A',
    setTimeout:()=>1,clearTimeout(){},$:id=>{if(!nodes.has(id))nodes.set(id,{});return nodes.get(id);},
    WebSocket:class {constructor(url){this.url=url;this.readyState=1;sockets.push(this);}close(){events.push('close');}},
    stateDisplay:{receive(state,accept){events.push(['state',state.seq]);accept(state);return true;},reset(){events.push('reset');}},
    render:state=>events.push(['accept',state.seq]),showError:message=>events.push(message),activeJogs:new Map(),closeStaleConnection(){},
    window:{PipNcPrograms:{connected:()=>events.push('connected')},PipNcTouch:{acknowledged:()=>events.push('ack')},PipNcControlGate:{reply:()=>events.push('gate')}}});
  runInContext(source.slice(source.indexOf('function httpRequestTransport('),source.indexOf('function numeric(')),c);
  runInContext(connectionSource,c);
  c.connect();const old=sockets[0];c.connect();const current=sockets[1];
  assert.deepEqual(events,['reset','reset']);events.length=0;
  queries.set('r',{timer:1,epoch:'A',resolve:data=>events.push(['result',data]),reject(){throw Error('Unexpected rejection');}});
  old.onmessage({data:JSON.stringify(next(1))});old.onclose();assert.deepEqual(events,[]);assert.equal(queries.size,1);
  current.onmessage({data:JSON.stringify({type:'ack',id:7})});
  assert.equal(pending.size,0);assert.deepEqual(events,['ack','gate']);
  current.onmessage({data:JSON.stringify({type:'result',id:'r',ok:true,data:'barrier'})});
  assert.deepEqual(events.at(-1),['result','barrier']);
  current.onmessage({data:JSON.stringify(next(40))});assert.deepEqual(events.slice(-3),[['state',40],['accept',40],'connected']);
  assert.match(current.url,/observe=1$/);
});

function receiptHarness(uiVersion=11,storage=new Map()){
  let time=0,id=0;const nodes=new Map(),sockets=[],events=[],frames=new Map(),timers=new Map(),queries=new Map();
  const c=createContext({location:{protocol:'http:',host:'fixture',reload:()=>events.push(['reload'])},observerOnly:true,document:{hidden:false},uiReloadRequired:false,readyMode:null,state:null,
    sessionStorage:{getItem:key=>storage.get(key)??null,setItem:(key,value)=>storage.set(key,value),removeItem:key=>storage.delete(key)},
    cancelQueuedBulkReads(){},socket:null,lastStateAt:0,controllerEpoch:null,performance:{now:()=>time},pending:new Map(),queries,httpCommands:new Map(),activeJogs:new Map(),
    setTimeout(fn,ms){const key=++id;timers.set(key,{fn,at:time+ms});return key;},clearTimeout:key=>timers.delete(key),
    $:key=>{if(!nodes.has(key))nodes.set(key,{classList:{remove(){}}});return nodes.get(key);},
    WebSocket:class{static OPEN=1;constructor(){this.readyState=1;sockets.push(this);}send(raw){events.push(['send',JSON.parse(raw)]);}close(){this.readyState=3;}},
    render(state){c.controllerEpoch=state.controller.epoch;events.push(['accept',state.seq]);},showError:message=>events.push(['error',message]),
    controls(){},renderStatus(){},closeStaleConnection(){},diagnosticViews:{reset(){}},
    window:{PipNcPrograms:{connected:()=>events.push(['connected']),updateState(){}}}});
  runInContext(queueSource,c);
  c.stateDisplay=c.createStateDisplay({now:()=>time,visible:()=>!c.document.hidden,
    frame:fn=>{const key=++id;frames.set(key,fn);return key;},cancel:key=>frames.delete(key),
    timer:c.setTimeout,clearTimer:c.clearTimeout,paint:state=>events.push(['paint',state.seq]),sync(){},
    barrier:()=>new Promise(resolve=>queries.set('barrier',{timer:0,epoch:c.controllerEpoch,resolve,reject(){throw Error('Unexpected barrier rejection');}}))});
  runInContext(source.slice(source.indexOf('function httpRequestTransport('),source.indexOf('function numeric(')),c);
  runInContext(connectionSource,c);
  c.connect();
  return {c,sockets,events,frames,queries,timers,time:value=>{time=value;},
    state(seq,epoch='p4-0000000000000001',version=uiVersion,runtime='esp32-p4'){
      return {type:'state',seq,busy:false,controller:{epoch,ui_version:version,runtime}};
    },receive(message,attempt=c.socket){attempt.onmessage({data:JSON.stringify(message)});},
    receipts:()=>events.filter(event=>event[0]==='send').map(event=>event[1]),
    paint(){const batch=[...frames.values()];frames.clear();for(const fn of batch)fn();}};
}
test('UI8/9/10/11/12 receipts follow actual state adoption immediately, including hidden observer frames, without painting or authority actions',()=>{
  for(const version of [8,9,10,11,12]){
  const h=receiptHarness(version);h.c.document.hidden=true;h.receive(h.state(1));
  assert.deepEqual(h.events,[['accept',1],['send',{type:'state_ack',seq:1,controller_epoch:'p4-0000000000000001'}],['connected']]);
  assert.equal(h.frames.size,0);assert.match(h.sockets[0].constructor.name,/WebSocket/);
  for(const seq of [1,0,-1,null,'2',NaN,Infinity,Number.MAX_SAFE_INTEGER+1])h.receive(h.state(seq));
  assert.equal(h.receipts().length,1,'duplicate, old and invalid states produce no receipt');
  h.c.document.hidden=false;h.receive(h.state(2));assert.equal(h.frames.size,1);assert.equal(h.receipts().at(-1).seq,2);
  assert.ok(h.events.every(event=>event[0]!=='paint'));assert.ok(h.receipts().every(message=>message.type==='state_ack'));
  }
});
test('state receipts remain bound to the actual socket and accepted epoch and never ACK legacy or future majors',()=>{
  const h=receiptHarness(),old=h.c.socket;h.receive(h.state(1));h.c.connect();
  h.receive(h.state(2),old);assert.equal(h.receipts().length,1,'an old socket callback cannot acknowledge on a new socket');
  h.receive(h.state(1,'p4-0000000000000002'));assert.equal(h.receipts().at(-1).controller_epoch,'p4-0000000000000002');
  let seq=2;
  for(const [version,runtime] of [[5,'esp32-p4'],[6,'esp32-p4'],[7,'esp32-p4'],[8,'pi']])
    h.receive(h.state(++seq,'p4-0000000000000002',version,runtime));
  assert.equal(h.receipts().length,2);
  assert.equal(h.events.filter(event=>event[0]==='accept').length,6,'legacy/Pi samples reached adoption without an ESP receipt');
  h.c.render=()=>{h.c.controllerEpoch='p4-0000000000000003';};h.receive(h.state(30,'p4-0000000000000002'));
  assert.equal(h.receipts().length,2,'epoch changed during adoption cannot acknowledge the former epoch');
  h.c.render=state=>{h.c.controllerEpoch=state.controller.epoch;h.c.socket.readyState=3;};h.receive(h.state(31,'p4-0000000000000003'));
  assert.equal(h.receipts().length,2,'a closed socket cannot emit a receipt');
});
test('future versions and reported mismatch latch a manual reload without ACK, adoption or reconnect',()=>{
  for(const mismatch of [false,true]){
    const h=receiptHarness(),message=h.state(1,undefined,mismatch?12:13);message.controller.ui_version_mismatch=mismatch;
    h.receive(message);assert.equal(h.c.uiReloadRequired,true);assert.equal(h.receipts().length,0);assert.equal(h.events.filter(e=>e[0]==='accept').length,0);
    h.receive(h.state(2));assert.equal(h.receipts().length,0,'a later known frame cannot release the document latch');
    assert.equal(h.events.filter(e=>e[0]==='accept').length,0);h.c.connect();assert.equal(h.sockets.length,1);
    h.c.socket.onclose();assert.equal([...h.timers.values()].some(t=>t.at===1500),false,'close cannot queue another connection');
  }
});
test('a packed GUI only adopts ESP32 state from its own bundle even when the protocol is unchanged',()=>{
  const revision='a'.repeat(64);
  const newer='b'.repeat(64);
  for(const serverRevision of [revision,newer,undefined,'invalid']){
    const h=receiptHarness(12);h.c.pipncGuiRevision=revision;
    const message=h.state(1);message.controller.gui_revision=serverRevision;
    h.receive(message);
    const matches=serverRevision===revision;
    assert.equal(h.c.uiReloadRequired,!matches);
    assert.equal(h.events.some(event=>event[0]==='accept'),matches);
    assert.equal(h.receipts().length,matches?1:0);
    assert.equal(h.events.filter(event=>event[0]==='reload').length,serverRevision===newer?1:0);
  }
});
test('one auto-reload survives an unchanged stale document and re-arms on a matching bundle',()=>{
  const old='a'.repeat(64),current='b'.repeat(64),storage=new Map();
  const first=receiptHarness(12,storage);first.c.pipncGuiRevision=old;
  const update=first.state(1);update.controller.gui_revision=current;
  first.receive(update);
  assert.equal(first.events.filter(e=>e[0]==='reload').length,1);
  const stillStale=receiptHarness(12,storage);stillStale.c.pipncGuiRevision=old;
  stillStale.receive(update);
  assert.equal(stillStale.c.uiReloadRequired,true);
  assert.equal(stillStale.events.filter(e=>e[0]==='reload').length,0);
  stillStale.c.$('reload-gui').onclick();
  assert.equal(stillStale.events.filter(e=>e[0]==='reload').length,1,'manual reload remains available');
  const refreshed=receiptHarness(12,storage);refreshed.c.pipncGuiRevision=current;
  refreshed.receive(update);
  const nextUpdate=refreshed.state(2);nextUpdate.controller.gui_revision='c'.repeat(64);
  refreshed.receive(nextUpdate);
  assert.equal(refreshed.events.filter(e=>e[0]==='reload').length,1);
});
test('auto-reload waits for visibility and leaves drafts and active work to manual reload',()=>{
  const setup=()=>{
    const h=receiptHarness(12);h.c.pipncGuiRevision='a'.repeat(64);
    const update=h.state(1);update.controller.gui_revision='b'.repeat(64);
    return {h,update};
  };
  const {h,update}=setup();h.c.document.hidden=true;
  h.receive(update);assert.equal(h.events.some(e=>e[0]==='reload'),false);
  h.c.document.hidden=false;h.c.maybeAutoReloadGui();h.c.maybeAutoReloadGui();
  assert.equal(h.events.filter(e=>e[0]==='reload').length,1);
  for(const blocker of [
    (h)=>{h.c.window.PipNcPrograms.hasChanges=()=>true;},
    (h)=>{h.c.window.PipNcTools={hasChanges:()=>true};},
    (h)=>{h.c.window.PipNcSettings={hasChanges:()=>true};},
    (h)=>{h.queries.set('save',{receiptResource:'machine',reject(){}});},
    (h)=>{h.c.window.PipNcTouch={active:()=>true,end(){}};},
    (h)=>{h.c.state={can_control:true};},
    (_,update)=>{update.busy=true;},
    (h)=>{h.c.sessionStorage.setItem=()=>{throw Error('Storage denied');};}
  ]){
    const {h,update}=setup();blocker(h,update);h.receive(update);
    assert.equal(h.c.uiReloadRequired,true);
    assert.equal(h.events.some(e=>e[0]==='reload'),false);
  }
});
test('the real socket acknowledges barrier states before paint and permits the two post-reply states without replay or a claim',async()=>{
  const h=receiptHarness();h.receive(h.state(1));h.paint();h.c.stateDisplay.resume();h.time(50);h.receive(h.state(2));await settle();
  assert.equal(h.c.stateDisplay.syncing(),true);assert.equal(h.queries.size,1);assert.deepEqual(h.receipts().map(message=>message.seq),[1,2]);
  h.receive({type:'result',id:'barrier',ok:true,data:null});await settle();
  h.receive(h.state(3));assert.equal(h.c.stateDisplay.syncing(),true);h.receive(h.state(4));assert.equal(h.c.stateDisplay.syncing(),false);
  assert.deepEqual(h.receipts().map(message=>message.seq),[1,2,3,4]);
  assert.deepEqual(h.events.filter(event=>event[0]==='paint'),[['paint',1]]);h.paint();assert.equal(h.events.at(-1)[1],4);
  assert.ok(h.receipts().every(message=>message.type==='state_ack'));
});

test('resynchronization blocks new command/request actions but preserves open-socket STOP and reads',async()=>{
  let fresh=true,open=true;const sent=[],errors=[];
  const c=createContext({stateDisplay:{syncing:()=>true},isFresh:()=>fresh,isConnected:()=>open,
    state:{can_control:true},activePage:'manual',controllerEpoch:'A',commandId:0,pending:new Map(),queries:new Map(),diagnosticViews:{},
    performance:{now:()=>1},setTimeout:()=>1,clearTimeout(){},showError:message=>errors.push(message),
    socket:{send:json=>sent.push(JSON.parse(json))},window:{}});
  runInContext(source.slice(source.indexOf('function command('),source.indexOf('function numeric(')),c);
  for(const action of ['take_control','move','jog_start','touch_delta','path_move','home','recover','output','zero'])assert.equal(c.command(action),false);
  for(const action of ['program_start','program_park','program_resume','program_override','controller_start','controller_shadow','settings_save','tools_save'])await assert.rejects(c.request(action),/synchronisiert/);
  assert.equal(sent.length,0);
  const read=c.request('program_read');assert.equal(sent.length,1);assert.equal(sent[0].action,'program_read');
  c.queries.get(sent[0].id).resolve({program:{status:'running'}});await read;
  fresh=false;assert.equal(c.command('stop'),true);assert.equal(sent.at(-1).action,'stop');assert.equal(sent.at(-1).controller_epoch,undefined);
  assert.equal(c.command('move'),false);assert.equal(c.command('take_control'),false);
  open=false;assert.equal(c.command('stop'),false);assert.equal(sent.length,2);
});

test('real state adoption updates faults and permissions immediately without painting historical positions',()=>{
  const events=[],nodes=new Map();
  const c=createContext({controllerEpoch:'A',motionNotice:null,state:null,lastStateAt:0,activeJogs:new Map(),
    syncDiagnosticView(){},diagnosticViews:{accept(){}},diagnosticViewMatches:()=>false,isFresh:()=>true,stateDisplay:{syncing:()=>false},
    readyMode:'simulation:A:5',socket:{readyState:1},WebSocket:{OPEN:1},performance:{now:()=>1},pending:new Map(),
    $:id=>{if(!nodes.has(id))nodes.set(id,{style:{},dataset:{},classList:{add(){},toggle(){}},setAttribute(){}});return nodes.get(id);},
    renderStatus(){events.push(['status',c.state.fault]);},controls(){events.push(['control',c.state.can_control]);},
    renderPositions(){events.push('positions');},renderMachine(){events.push('machine');},renderSignals(){},renderDiagnostics(){},
    window:{PipNcPrograms:{updateState(state){events.push(['program',state.seq]);}}}});
  runInContext(source.slice(source.indexOf('function render(next) {'),source.indexOf('function createStateDisplay(')),c);
  for(let seq=1;seq<=30;seq++)c.render(next(seq,'A',{mode:'simulation',can_control:seq!==17,fault:seq===18,speed:0}));
  assert.equal(events.filter(e=>e[0]==='program').length,30);
  assert.ok(events.some(e=>e[0]==='control'&&e[1]===false));assert.ok(events.some(e=>e[0]==='status'&&e[1]===true));
  assert.ok(!events.includes('positions'));assert.ok(!events.includes('machine'));
  c.paintState();assert.equal(events.filter(e=>e==='positions').length,1);assert.equal(c.state.seq,30);
});

test('transport resync retains the last MAN picture and numbers as stale until a new picture is painted',()=>{
  const nodes=new Map(),fresh=[],c=createContext({isFresh:()=>true,stateDisplay:{syncing:()=>false},state:{mode:'simulation',speed:0,can_control:false},
    $:id=>{if(!nodes.has(id))nodes.set(id,{style:{},dataset:{},textContent:'last value',classList:{add(){},toggle(){}},setAttribute(){}});return nodes.get(id);},
    numberText(){throw Error('A transport gap must not clear the last readout');},renderAxisTravel(){},controls(){},renderStatus(){},
    window:{PipNcPrograms:{displaySynchronized:value=>fresh.push(value)}},
    renderPositions(){},renderMachine(){nodes.get('machine-graphic').picture='post-barrier';},renderSignals(){},renderDiagnostics(){}});
  runInContext(source.slice(source.indexOf('function syncPositionDisplay('),source.indexOf('const stateDisplay=')),c);
  runInContext(source.slice(source.indexOf('function paintConnectionLabels('),source.indexOf('function createStateDisplay(')),c);
  for(const axis of ['X','Y','Z'])c.$('rel-'+axis);
  c.syncPositionDisplay(true,false);assert.equal(nodes.get('panel').dataset.displayStale,'true');
  for(const axis of ['X','Y','Z'])assert.equal(nodes.get('rel-'+axis).textContent,'last value');
  assert.match(nodes.get('reference-label').textContent,/synchronisiert/);assert.deepEqual(fresh,[false]);
  c.syncPositionDisplay(false,false);assert.equal(nodes.get('panel').dataset.displayStale,'true');
  c.paintState();assert.equal(nodes.get('machine-graphic').picture,'post-barrier');
  assert.equal(nodes.get('machine-graphic').style.visibility,'');assert.equal(nodes.get('panel').dataset.displayStale,'false');assert.deepEqual(fresh,[false,true]);
});
