// Real panel heartbeat and unchanged expiry housekeeping with a deterministic
// scheduler. No sockets, server, owner claims or machine calls are made.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext,Script} from 'node:vm';
import {test} from 'node:test';

const source=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');
new Script(source);
const body=source.slice(source.indexOf('function heartbeatInterval('),source.indexOf('function initializePages('));
function harness(controller={}){
  let time=0,closes=0,ends=0,resumes=0;const timers=new Map(),sent=[],commands=[],errors=[];
  const context=createContext({state:{controller},controllerEpoch:'epoch-A',activeJogs:new Map([['X',{token:'jog-A',button:{classList:{remove(){}}}}]]),lastStateAt:0,uiReloadRequired:false,
    performance:{now:()=>time},document:{hidden:false},WebSocket:{OPEN:1},pending:new Map(),statusError:null,motionNotice:null,
    socket:{readyState:1,send:json=>sent.push(JSON.parse(json)),close:()=>{closes++;}},
    window:{PipNcTouch:{token:()=>context.touchToken??context.zToken??null,
      tokens:()=>[context.touchToken??null,context.zToken??null],end:()=>{ends++;}}},
    stateDisplay:{resume:()=>{resumes++;}},
    stopAll:scope=>{commands.push(['stop',{scope}]);context.activeJogs.clear();context.touchToken=null;ends++;},
    setInterval:(fn,ms)=>{timers.set(ms,fn);return ms;},
    endJog:()=>{context.activeJogs.clear();},clearJogs:()=>{context.activeJogs.clear();},showError:message=>errors.push(message),renderStatus(){},renderDiagnostics(){},controls(){},command:(...args)=>commands.push(args)});
  runInContext(body,context);
  return {context,timers,sent,commands,errors,closes:()=>closes,ends:()=>ends,resumes:()=>resumes,
    tick(value){time=value;timers.get(50)();},housekeep(value){time=value;timers.get(200)();}};
}
test('transient feedback expires even when no controller state arrives',()=>{
  const h=harness();let paints=0;
  h.context.renderStatus=()=>paints++;
  h.context.socket.readyState=3;h.context.statusError={expires:4000};h.context.motionNotice={expires:4000};
  h.housekeep(3800);assert.equal(paints,0);
  h.housekeep(4000);assert.equal(paints,1);
  assert.equal(h.context.statusError,null);assert.equal(h.context.motionNotice,null);
  h.housekeep(4200);assert.equal(paints,1);
});

test('only explicit valid ESP runtime metadata changes the Pi200ms default',()=>{
  const h=harness();assert.equal(h.context.heartbeatInterval(null),200);
  for(const heartbeat_ms of [undefined,null,false,true,'50',NaN,Infinity,-1,0,49,50.5,201]){
    assert.equal(h.context.heartbeatInterval({controller:{runtime:'esp32-p4',heartbeat_ms}}),200);
  }
  for(const heartbeat_ms of [50,51,75,100,199,200]){
    assert.equal(h.context.heartbeatInterval({controller:{runtime:'esp32-p4',heartbeat_ms}}),heartbeat_ms);
    assert.equal(h.context.heartbeatInterval({controller:{runtime:'linux',heartbeat_ms}}),200);
  }
});

test('Pi heartbeat remains200ms and existing expiry housekeeping remains200ms',()=>{
  const h=harness();assert.deepEqual([...h.timers.keys()],[50,200]);
  for(const time of [50,100,150])h.tick(time);assert.equal(h.sent.length,0);
  h.tick(200);for(const time of [250,300,350])h.tick(time);assert.equal(h.sent.length,1);
  h.tick(400);assert.equal(h.sent.length,2);assert.equal(h.closes(),0);
  assert.deepEqual(h.sent[0],{type:'heartbeat',jog_token:'jog-A',touch_token:null,controller_epoch:'epoch-A'});
});

test('ESP50ms sends only the current epoch and gesture tokens, never a motion command',()=>{
  const h=harness({runtime:'esp32-p4',heartbeat_ms:50});h.context.touchToken='touch-A';h.context.zToken='touch-Z';
  h.context.activeJogs.set('Z',{token:'jog-Z'});
  h.tick(50);h.context.activeJogs.delete('X');
  for(const time of [100,150,200])h.tick(time);
  assert.equal(h.sent.length,4);assert.deepEqual(h.sent[0],{type:'heartbeat',jog_tokens:['jog-A',null,'jog-Z'],touch_tokens:['touch-A','touch-Z'],controller_epoch:'epoch-A'});
  assert.deepEqual(h.sent[1].jog_tokens,[null,null,'jog-Z']);
  h.context.controllerEpoch='epoch-B';h.context.activeJogs.clear();h.context.touchToken=h.context.zToken=null;h.tick(250);
  assert.deepEqual(h.sent.at(-1),{type:'heartbeat',jog_tokens:[null,null,null],touch_tokens:[null,null],controller_epoch:'epoch-B'});
  assert.deepEqual(h.commands,[]);
});
test('an owned motion lock keeps HOME and program leases alive without starting or stopping an actor',()=>{
  for(const operation of ['home','program']){
    const h=harness({runtime:'esp32-p4',heartbeat_ms:50,motion_locked:true});h.context.state.can_control=true;h.context.state.operation=operation;h.context.activeJogs.clear();
    for(const time of [50,100,150,200])h.tick(time);
    assert.equal(h.sent.length,4);assert.ok(h.sent.every(message=>message.type==='heartbeat'&&message.jog_tokens.every(token=>token===null)));assert.equal(h.closes(),0);assert.deepEqual(h.commands,[]);
  }
});

test('timer stalls and metadata changes do not replay a heartbeat backlog',()=>{
  const h=harness();h.tick(200);h.context.state.controller={runtime:'esp32-p4',heartbeat_ms:50};h.tick(250);
  h.tick(5000);h.tick(5000);h.tick(5000);assert.equal(h.sent.length,3);
  h.context.state.controller.heartbeat_ms=200;h.tick(5050);assert.equal(h.sent.length,3);h.tick(5200);assert.equal(h.sent.length,4);
});

test('hidden pages and closed sockets do not send or resume old gesture intent',()=>{
  const h=harness({runtime:'esp32-p4',heartbeat_ms:50});h.context.document.hidden=true;h.tick(50);h.tick(100);assert.equal(h.sent.length,0);
  h.context.document.hidden=false;h.context.activeJogs.clear();h.tick(150);assert.equal(h.sent.length,1);assert.deepEqual(h.sent[0].jog_tokens,[null,null,null]);
  h.context.socket.readyState=3;h.tick(200);h.tick(300);assert.equal(h.sent.length,1);
  h.context.socket.readyState=1;h.tick(350);assert.equal(h.sent.length,2);assert.deepEqual(h.commands,[]);
});

test('stale connection still closes through the original housekeeping guard',()=>{
  const h=harness({runtime:'esp32-p4',heartbeat_ms:50});h.context.lastStateAt=1;h.housekeep(1201);
  assert.equal(h.closes(),1);assert.equal(h.ends(),1);assert.equal(h.context.activeJogs.size,0);
  assert.deepEqual(h.errors,[],'the canonical disconnected status is not duplicated by a second persistent stale-error record');
});

test('ESP state gap ends manual input without renewing it or immediately reconnecting',()=>{
  const h=harness({runtime:'esp32-p4',heartbeat_ms:50,fresh_ms:250});h.context.lastStateAt=1;
  h.context.state.can_control=true;h.context.touchToken='touch-A';
  h.tick(250);assert.equal(h.closes(),0);assert.equal(h.sent.length,1);
  h.tick(251);h.tick(301);h.housekeep(401);
  assert.equal(h.closes(),0);assert.equal(h.sent.length,1);assert.equal(h.ends(),1);assert.equal(h.resumes(),1);
  assert.deepEqual(h.commands,[['stop',{scope:'manual'}]]);
  h.context.lastStateAt=410;h.tick(450);
  assert.deepEqual(h.sent.at(-1),{type:'heartbeat',jog_tokens:[null,null,null],touch_tokens:[null,null],controller_epoch:'epoch-A'});
  h.tick(1409);assert.equal(h.closes(),0);h.tick(1410);assert.equal(h.closes(),1);
  const pi=harness({runtime:'linux',fresh_ms:250});pi.context.lastStateAt=1;pi.housekeep(999);assert.equal(pi.closes(),0);pi.housekeep(1002);assert.equal(pi.closes(),1);
});

test('an expired delta ACK affects only the matching contact',()=>{
  const h=harness({runtime:'esp32-p4'});h.context.touchToken='current';h.context.zToken='current-Z';
  const canceled=[];
  h.context.window.PipNcTouch.cancelToken=token=>{canceled.push(token);if(token==='current-Z')h.context.zToken=null;return true;};
  h.context.pending.set(1,{at:1,touchToken:'previous'});
  h.housekeep(2201);assert.equal(h.closes(),0);assert.deepEqual(canceled,[]);
  h.context.pending.set(2,{at:1,touchToken:'current-Z'});
  h.housekeep(2301);assert.deepEqual(canceled,['current-Z']);assert.deepEqual(h.commands,[]);
  assert.equal(h.context.touchToken,'current');
  assert.equal(h.closes(),0);assert.equal(h.context.pending.size,0);
});
test('a late arriving state cuts off the old contact even if the heartbeat timer was stalled',()=>{
  const h=harness({runtime:'esp32-p4'});h.context.lastStateAt=1;
  h.context.state.can_control=true;h.context.touchToken='current';
  assert.equal(h.context.closeStaleConnection(1200,true),true);
  assert.equal(h.closes(),0);assert.equal(h.resumes(),1);
  assert.deepEqual(h.commands,[['stop',{scope:'manual'}]]);
});

test('unacknowledged-command expiry still sends scopedSTOP and closes',()=>{
  const h=harness({runtime:'esp32-p4',heartbeat_ms:50});h.context.pending.set(99,{at:1,touchToken:null});h.housekeep(2201);
  assert.deepEqual(JSON.parse(JSON.stringify(h.commands)),[['stop',{scope:'manual'}]]);assert.equal(h.closes(),1);assert.equal(h.context.pending.size,0);
});
test('latched protocol mismatch sends no heartbeat and cannot create a stale-close/reconnect cycle',()=>{
  const h=harness({runtime:'esp32-p4',heartbeat_ms:50});h.context.lastStateAt=1;h.context.uiReloadRequired=true;
  for(const time of [50,250,500,5000]){h.tick(time);h.housekeep(time);}
  assert.equal(h.sent.length,0);assert.equal(h.closes(),0);assert.equal(h.ends(),0);assert.deepEqual(h.commands,[]);
});
