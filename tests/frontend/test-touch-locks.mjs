// Execute the real shared controls() function with state and button substitutes.
// These presentation flags must never change the functional disabled guards.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext,Script} from 'node:vm';
import {installStatusText} from './helpers/status-text.mjs';

const source=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');
new Script(source);
const controlsSource=source.slice(source.indexOf('function coreAcknowledgement('),source.indexOf('window.PipNcControlGate='))+
  source.slice(source.indexOf('function controls() {'),source.indexOf('function command('));

function harness(){
  let fresh=true,localTouch=false;
  function button(dataset={}){
    const classes=new Set();return {dataset,disabled:false,classList:{
      toggle(name,force){force?classes.add(name):classes.delete(name);},contains:name=>classes.has(name)}};
  }
  const nodes=new Map();
  const drives=['X','Y','Z'].map(axis=>button({axis}));
  const context=createContext({
    state:{can_control:true,hardware_connected:true,controller:{switching:false},busy:false,operation:null,
      referenced:{X:true,Y:true,Z:true},capabilities:{axes:['X','Y','Z'],home:true,park:true,probe:true,outputs:true},
      spindle:false,coolant:false,ethercat:{do:0},program:{status:'idle'},touch:{active:false},mode:'simulation'},
    socket:null,uiReloadRequired:false,activeJogs:new Map(),pending:new Map(),activePage:'touch',driveMode:'endless',observerOnly:false,
    usbResetSlider:{update(options){context.reset=options;}},
    isFresh:()=>fresh,isConnected:()=>fresh,stateDisplay:{syncing:()=>false},$:id=>{if(!nodes.has(id))nodes.set(id,button());return nodes.get(id);},
    all:selector=>selector==='[data-drive]'?drives:[],controlGestureGuard(){},diagnosticViewMatches:()=>false,
    window:{PipNcSettings:{update(view){context.settings=view;}},PipNcTools:{update(view){context.tools=view;}},PipNcTouch:{active:()=>localTouch,update(_state,view){context.touchState=_state;context.touch=view;}},PipNcMemory:{update(_state,view){context.memory=view;}},PipNcEthercat:{update(_state,view){context.cat=view;}}}
  });
  installStatusText(context);
  const touchSource=readFileSync(new URL('../../src/frontend/pages/touch/page.js',import.meta.url),'utf8');
  runInContext(touchSource.slice(0,touchSource.indexOf('// Touch page DOM')),context);
  runInContext(controlsSource,context);
  return {context,drives,run:()=>runInContext('controls()',context),
    local(value){localTouch=value;},fresh(value){fresh=value;},
    state(changes){context.state={...context.state,...changes};}};
}
let count=0;
const test=(name,run)=>{try{run();count++;}catch(error){error.message=name+': '+error.message;throw error;}};

test('MEM editing depends on ownership and idle state',()=>{
  const h=harness();h.context.activePage='memory';h.run();
  assert.equal(h.context.memory.idle,true);
  h.state({can_control:false});h.run();assert.equal(h.context.memory.idle,false);
  h.state({can_control:true,busy:true});h.run();assert.equal(h.context.memory.idle,false);
});
test('native drive controls disable only blocked directions for hold and distance',()=>{
  const h=harness();
  const drives=['X','Y','Z'].flatMap(axis=>[-1,1].map(sign=>({dataset:{axis,sign},disabled:false})));
  h.context.all=selector=>selector==='[data-drive]'?drives:[];
  h.state({direction_block_mask:(1<<1)|(1<<4),
    controller:{runtime:'esp32-p4',ui_version:12,permissions:{jog:{allowed:true},move:{allowed:true}}}});
  for(const driveMode of ['endless','distance']){
    h.context.driveMode=driveMode;h.run();
    assert.deepEqual(drives.map(button=>button.disabled),[false,true,false,false,true,false]);
  }
  h.state({direction_block_mask:0});h.run();
  assert.ok(drives.every(button=>!button.disabled));
});
test('a held native MAN axis leaves buttons on the other axes enabled',()=>{
  const h=harness();
  const drives=['X','Y','Z'].flatMap(axis=>[-1,1].map(sign=>({dataset:{axis,sign},disabled:false})));
  h.context.all=selector=>selector==='[data-drive]'?drives:[];
  h.state({busy:true,jog_mask:1,controller:{runtime:'esp32-p4',ui_version:12,permissions:{jog:{allowed:true}}}});
  h.context.activeJogs.set('X',{axis:'X',button:drives[1]});
  h.run();
  assert.deepEqual(drives.map(button=>button.disabled),[true,false,false,false,false,false]);
});
test('removing generic diagnostics cancels and retires its slider before real controls can update detached DOM',()=>{
  for(const cleanup of ['mountDiagnostics','renderDiagnostics']){
    const h=harness(),lookup=h.context.$;let attached=true,cancelled=0,updates=0,removed=0;
    const block={remove(){assert.equal(cancelled,1,'the gesture is cancelled before its caption is removed');attached=false;removed++;}};
    h.context.$=id=>id==='adapter-diagnostics'?(attached?block:null):lookup(id);
    h.context.usbResetSlider={cancel(){assert.equal(attached,true);cancelled++;},update(){updates++;if(!attached)throw TypeError('Cannot set properties of null (caption removed)');}};
    h.state({controller:{id:'ethercat',runtime:'esp32-p4',ui_version:10},mode:'live'});
    h.run();assert.equal(updates,1,'controls exercise the preexisting slider while its DOM is attached');
    runInContext(source.slice(source.indexOf('function mountDiagnostics('),source.indexOf('function updateProgramStatus(')),h.context);
    h.context[cleanup]();assert.equal(removed,1);assert.equal(h.context.usbResetSlider,null);
    h.run();assert.equal(updates,1,'the detached caption cannot be accessed by the next state/control render');
    assert.equal(h.context.touch.fresh,true);assert.equal(h.context.cat.fresh,true,'control rendering reaches consumers after the former slider update');
    h.context[cleanup]();h.fresh(false);h.run();assert.equal(cancelled,1);assert.equal(removed,1);assert.equal(updates,1);
    assert.equal(h.context.touch.fresh,false);assert.ok(h.drives.every(button=>button.disabled));
  }
});
test('PAR and TOOL reads require their current view ACK without changing raw connected/control gates',()=>{
  const h=harness();h.state({controller:{runtime:'esp32-p4',ui_version:10}});h.context.activePage='settings';h.run();
  assert.equal(h.context.settings.connected,true);assert.equal(h.context.settings.readReady,false);assert.equal(h.context.settings.canSave,true);
  h.context.diagnosticViewMatches=page=>page==='par';h.run();assert.equal(h.context.settings.readReady,true);assert.equal(h.context.tools.readReady,false);
  h.context.activePage='tools';h.context.diagnosticViewMatches=page=>page==='tools';h.run();assert.equal(h.context.settings.readReady,false);assert.equal(h.context.tools.readReady,true);
  h.fresh(false);h.run();assert.equal(h.context.tools.readReady,false);assert.equal(h.context.tools.connected,false);assert.equal(h.context.tools.canSave,false);
});
test('PAR and TOOL local editing follows fresh ownership throughout automatic service transitions, while saving stays separately guarded',()=>{
  const h=harness();h.context.activePage='settings';
  for(const [runtime_mode,busy] of [[0,false],[10,true],[1,true],[9,true],[3,false],[10,true]]){
    h.state({mode:'live',hardware_connected:false,busy,control_available:true,controller:{runtime:'esp32-p4',runtime_mode,motion_ready:false,motion_locked:true}});h.run();
    for(const view of [h.context.settings,h.context.tools]){assert.equal(view.canEdit,true);assert.equal(view.canSave,!busy);}
    assert.equal(h.context.$('home').disabled,true);assert.ok(h.drives.every(button=>button.disabled));
  }
  for(const changes of [{busy:false,program:{status:'running'}},{program:{status:'idle'},spindle:true},{spindle:false,coolant:true}]){
    h.state(changes);h.run();assert.equal(h.context.settings.canEdit,true);assert.equal(h.context.tools.canEdit,true);
    assert.equal(h.context.settings.canSave,false);assert.equal(h.context.tools.canSave,false);
  }
  h.state({coolant:false});h.local(true);h.run();assert.equal(h.context.settings.canEdit,true);assert.equal(h.context.settings.canSave,false);h.local(false);
  h.state({can_control:false});h.run();assert.equal(h.context.settings.canEdit,false);assert.equal(h.context.tools.canEdit,false);
  h.state({can_control:true});h.context.observerOnly=true;h.run();assert.equal(h.context.settings.canEdit,false);
  h.context.observerOnly=false;h.context.stateDisplay.syncing=()=>true;h.run();assert.equal(h.context.tools.canEdit,false);assert.equal(h.context.tools.canSave,false);
  h.context.stateDisplay.syncing=()=>false;h.fresh(false);h.run();assert.equal(h.context.settings.canEdit,false);assert.equal(h.context.settings.canSave,false);
  h.fresh(true);h.state({controller:{id:'ethercat'},busy:true});h.run();assert.equal(h.context.settings.canEdit,undefined,'legacy clients keep the original canSave fallback');
});
test('basic motion readiness blocks normal controls and Touch while retaining maintenance ownership, recover and Stop',()=>{
  const h=harness();h.state({mode:'live',controller:{id:'ethercat',runtime:'esp32-p4',runtime_mode:2,motion_ready:false},capabilities:{axes:['X','Y','Z'],home:true,outputs:true,recover:true}});h.run();
  assert.equal(h.context.$('home').disabled,true);assert(h.drives.every(button=>button.disabled));assert.equal(h.context.$('spindle').disabled,true);
  assert.equal(h.context.touchState.can_control,false);assert.equal(h.context.$('recover').disabled,false);assert.equal(h.context.$('stop').disabled,false);
  h.state({controller:{motion_ready:true}});h.run();assert.equal(h.context.$('home').disabled,false);assert.equal(h.context.touchState.can_control,true);
  h.fresh(false);h.run();assert.equal(h.context.touchState.can_control,false);
});
test('owned motion lock blocks starts and outputON, while editors, POS, outputOFF and STOP keep their original gates',()=>{
  const h=harness();h.context.activePage='memory';h.state({mode:'live',controller:{runtime:'esp32-p4',motion_ready:true,motion_locked:true},spindle:true,coolant:false});h.run();
  for(const id of ['home','park','probe','coolant'])assert.equal(h.context.$(id).disabled,true,id);assert.ok(h.drives.every(button=>button.disabled));
  for(const id of ['stop','spindle','distance','speed'])assert.equal(h.context.$(id).disabled,false,id);
  assert.equal(h.context.touchState.can_control,false);assert.equal(h.context.memory.idle,true);assert.equal(h.context.settings.canSave,false);assert.equal(h.context.tools.canSave,false);assert.equal(h.context.state.can_control,true);
  h.state({spindle:false});h.run();assert.equal(h.context.settings.canSave,true);assert.equal(h.context.tools.canSave,true);
  h.state({controller:{runtime:'esp32-p4',motion_ready:true,motion_locked:false},spindle:false});h.run();assert.equal(h.context.$('home').disabled,false);assert.equal(h.context.touchState.can_control,true);
});

test('active touch, running program and stale link block MEM edits',()=>{
  const h=harness();h.context.activePage='memory';
  h.local(true);h.run();assert.equal(h.context.memory.idle,false);
  h.local(false);h.state({program:{status:'paused'}});h.run();assert.equal(h.context.memory.idle,false);
  h.state({program:{status:'idle'}});h.fresh(false);h.run();assert.equal(h.context.memory.idle,false);
});

test('the DIAG reset stays actionable during motion but requires ownership',()=>{
  const h=harness();
  h.context.activePage='diagnostic';
  h.state({busy:true,operation:'move',capabilities:{axes:[],usb_reset:true}});
  h.run();assert.equal(h.context.reset.visible,true);assert.equal(h.context.reset.active,true);
  h.state({can_control:false});h.run();assert.equal(h.context.reset.active,false);
  h.state({can_control:true,operation:'usb_reset'});h.run();assert.equal(h.context.reset.busy,true);
});
test('actual axis limits are displayed without replacing the requested manual speed',()=>{const h=harness();h.state({axis_max_speed:{X:50,Y:50,Z:30}});h.context.$('speed').value='45';h.run();const label=h.context.$('manual-axis-speed-limits');assert.equal(label.textContent,'Max. X 50 · Y 50 · Z 30 mm/s');assert.equal(label.hidden,false);assert.equal(h.context.$('speed').value,'45');h.fresh(false);h.run();assert.equal(label.hidden,true);assert.equal(h.context.$('speed').value,'45');});
test('missing or disconnected axis limits are not fabricated from a global maximum',()=>{const h=harness();h.state({max_speed:50});h.run();assert.equal(h.context.$('manual-axis-speed-limits').hidden,true);h.state({axis_max_speed:{X:50,Y:50,Z:30},hardware_connected:false});h.run();assert.equal(h.context.$('manual-axis-speed-limits').hidden,true);});
test('EtherCAT reference is mandatory while REF and STOP remain available',()=>{const h=harness();h.state({controller:{id:'ethercat',switching:false},referenced:{X:false,Y:false,Z:false},capabilities:{axes:['X','Y','Z'],home:true,manual_unreferenced:false}});h.run();assert.equal(h.context.$('home').disabled,false);assert.equal(h.context.$('stop').disabled,false);assert.ok(h.drives.every(b=>b.disabled));h.state({busy:true,operation:'home',referenced:{X:false,Y:false,Z:true}});h.run();assert.equal(h.context.$('home').disabled,true);assert.equal(h.context.$('stop').disabled,false);assert.ok(h.drives.every(b=>b.disabled));h.state({busy:false,operation:null,referenced:{X:true,Y:true,Z:true}});h.run();assert.ok(h.drives.every(b=>!b.disabled));});
test('EtherCAT recovery remains actionable in a fault and is single-shot while pending',()=>{const h=harness();h.state({controller:{id:'ethercat',diagnostics:{state:'fault'}},capabilities:{axes:[],home:true,recover:true}});h.run();assert.equal(h.context.$('recover').disabled,false);assert.equal(h.context.$('home').disabled,true);assert.match(h.context.$('recover').title,/Motorfreigaben bleiben aus/);h.state({busy:true,operation:'recover'});h.run();assert.equal(h.context.$('recover').disabled,true);assert.equal(h.context.$('recover').textContent,'Quittieren …');assert.equal(h.context.$('stop').disabled,false);h.state({busy:false,operation:null,can_control:false});h.run();assert.equal(h.context.$('recover').disabled,true);});
test('native Quittieren waits for the event ID even if CAT recovery is permitted',()=>{
  const h=harness(),controller={id:'ethercat',runtime:'esp32-p4',ui_version:12,core_ack_required_bits:2,
    permissions:{recover:{allowed:true},event_ack:{allowed:false}}};
  h.state({controller,capabilities:{recover:true}});h.run();
  assert.equal(h.context.$('recover').disabled,true);
  controller.core_ack_id=42;controller.permissions.event_ack.allowed=true;h.run();
  assert.equal(h.context.$('recover').disabled,false);
});
test('the first granted frame enables Quittieren and an outstanding click disables it',()=>{
  const h=harness();let busy=true;
  h.context.window.PipNcControlGate={busy:()=>busy,update:view=>{if(view.can_control)busy=false;}};
  const controller={runtime:'esp32-p4',ui_version:12,core_ack_id:42,permissions:{event_ack:{allowed:true}}};
  h.state({controller,can_control:true});h.run();
  const button=h.context.$('recover');assert.equal(button.disabled,false);
  h.context.pending.set(7,{coreAckId:42});h.run();assert.equal(button.disabled,true);assert.equal(button.textContent,'Quittieren …');
  h.context.pending.delete(7);controller.core_ack_id=43;h.run();assert.equal(button.disabled,false);assert.equal(button.textContent,'Quittieren');
});
test('outputs require fresh ownership; ordinary motion allows OFF while HOME and reset lock both',()=>{const h=harness();h.state({controller:{id:'ethercat'},referenced:{X:false,Y:false,Z:false}});h.run();assert.equal(h.context.$('spindle').disabled,false);assert.equal(h.context.$('coolant').disabled,false);h.state({busy:true,operation:'jog',spindle:true,coolant:false});h.run();assert.equal(h.context.$('spindle').disabled,false);assert.equal(h.context.$('coolant').disabled,true);for(const operation of ['home','recover','path','program']){h.state({operation});h.run();assert.equal(h.context.$('spindle').disabled,true);assert.equal(h.context.$('coolant').disabled,true);}h.state({busy:false,operation:null,can_control:false});h.run();assert.equal(h.context.$('spindle').disabled,true);h.state({can_control:true});h.fresh(false);h.run();assert.equal(h.context.$('spindle').disabled,true);});
test('REF waits for actual zero DO instead of only desired output flags',()=>{const h=harness();h.state({controller:{id:'ethercat'},spindle:false,coolant:false,ethercat:{do:1}});h.run();assert.equal(h.context.$('home').disabled,true);h.state({ethercat:{do:0}});h.run();assert.equal(h.context.$('home').disabled,false);});
test('ESP REF permits physical Alive only and still blocks actual actuator bits or unknown raw output data',()=>{
  const h=harness();h.state({mode:'live',controller:{id:'ethercat',runtime:'esp32-p4',motion_ready:true},spindle:false,coolant:false});
  for(const [raw,disabled] of [[0,false],[1,false],[2,true],[3,true],[4,true],[5,true],[6,true],[7,true],[8,true],[9,true],[128,true],[129,true],[undefined,true],[null,true],[NaN,true],['1',true],[-1,true],[256,true]]){
    h.state({ethercat:{do:raw}});h.run();assert.equal(h.context.$('home').disabled,disabled,String(raw));assert.equal(h.context.state.ethercat.do,raw);
  }
});
test('resynchronization disables new manual/REF/output/MEM actions and claim while open-socket STOP stays enabled',()=>{
  const h=harness();h.context.stateDisplay.syncing=()=>true;h.context.isConnected=()=>true;
  h.context.window.PipNcControlGate={busy:()=>false,update(_state,view){h.context.gate=view;}};h.run();
  assert.equal(h.context.$('stop').disabled,false);assert.equal(h.context.$('home').disabled,true);
  assert.equal(h.context.$('spindle').disabled,true);assert.equal(h.context.$('coolant').disabled,true);
  assert.ok(h.drives.every(b=>b.disabled));assert.equal(h.context.memory.idle,false);
  assert.equal(h.context.memory.fresh,false);assert.equal(h.context.touch.fresh,false);assert.equal(h.context.cat.fresh,false);
  assert.equal(h.context.gate.observerOnly,true);
  h.fresh(false);h.run();assert.equal(h.context.$('stop').disabled,false);
});
test('binary STOP waits for the version handshake and disables on version mismatch',()=>{
  const h=harness();h.context.socket={hmi:true};
  h.run();assert.equal(h.context.$('stop').disabled,true);
  h.context.socket.hmiEpoch='p4-0000000000000001';
  h.run();assert.equal(h.context.$('stop').disabled,false);
  h.context.uiReloadRequired=true;
  h.run();assert.equal(h.context.$('stop').disabled,true);
});
test('pending native limits block motion and output ON without blocking REF, STOP or POS correction',()=>{
  const h=harness();h.context.activePage='memory';h.state({motion_limits_ready:false});h.run();
  assert.ok(h.drives.every(button=>button.disabled));
  assert.equal(h.context.$('park').disabled,true);
  assert.equal(h.context.$('home').disabled,false);
  assert.equal(h.context.$('stop').disabled,false);
  assert.equal(h.context.memory.idle,true);
  assert.equal(h.context.memory.fresh,true);
  assert.equal(h.context.$('spindle').disabled,true);
  assert.equal(h.context.$('coolant').disabled,true);
  h.state({spindle:true,coolant:true});h.run();
  assert.equal(h.context.$('spindle').disabled,false,'Switching an existing output OFF remains possible');
  assert.equal(h.context.$('coolant').disabled,false);
  h.state({motion_limits_ready:true,spindle:false,coolant:false});h.run();
  assert.ok(h.drives.every(button=>!button.disabled));
});
test('UI12 action permissions override raw machine admission facts, while freshness and local bulk commits remain separate',()=>{
  const h=harness(),keys=['home','park','probe','probe_check','jog','move','spindle_on','spindle_off','coolant_on','coolant_off','event_ack','edit_machine','workspace_save','settings_save','tools_save','file_save'];
  const permissions=Object.fromEntries(keys.map(key=>[key,{allowed:true,reason:null}]));h.context.bulkChannelBusy=()=>false;
  h.context.diagnosticViewMatches=()=>true;h.context.socket={};h.context.activePage='memory';
  h.state({hardware_connected:false,busy:true,referenced:{X:false,Y:false,Z:false},spindle:true,coolant:true,motion_limits_ready:false,controller:{runtime:'esp32-p4',ui_version:12,core_ack_id:42,permissions,diagnostics:{state:'fault'}}});h.run();
  for(const id of ['home','park','probe','probe-check','recover','spindle','coolant'])assert.equal(h.context.$(id).disabled,false,id);
  assert.ok(h.drives.every(button=>!button.disabled));assert.equal(h.context.settings.canEdit,true);assert.equal(h.context.settings.canSave,true);assert.equal(h.context.memory.idle,true);assert.equal(h.context.memory.fresh,true);
  h.context.bulkChannelBusy=()=>true;h.run();assert.equal(h.context.settings.canEdit,true);assert.equal(h.context.settings.canSave,false);assert.equal(h.context.tools.canSave,false);assert.equal(h.context.memory.idle,false);assert.equal(h.context.$('home').disabled,false);assert.equal(h.context.$('stop').disabled,false);
  for(const key of keys)permissions[key].allowed=false;h.context.bulkChannelBusy=()=>false;h.run();assert.ok(h.drives.every(button=>button.disabled));assert.equal(h.context.$('home').disabled,true);assert.equal(h.context.settings.canEdit,false);
  permissions.home.allowed=true;h.fresh(false);h.run();assert.equal(h.context.$('home').disabled,true);assert.equal(h.context.$('stop').disabled,true);
});
console.log(`${count} shared control and MEM permission tests passed.`);
