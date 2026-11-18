import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext} from 'node:vm';
import {test} from 'node:test';

const source=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');

test('the PipNC header adds no controller badge or adapter-selection surface',()=>{
  assert.doesNotMatch(source,/controller-label|mountControllerLabel/);
  assert.doesNotMatch(source,/controller_select|allowEpochChange|controller-select|controller-choice|controllerChoice|controllerOptionsKey/);
  assert.doesNotMatch(source,/last_switch|switch_reasons|can_select|\.switching|controller\?\.options/);
  const nav=runInContext(source.slice(source.indexOf('const navigationItems='),source.indexOf("all('[data-page]').forEach",source.indexOf('const navigationItems=')))+';navigationItems',createContext({}));
  assert.equal(nav.programs.short,'GEN');assert.equal(nav.programs.name,'Generator');assert.equal(nav.generator,undefined,'only the label changes; the programs page identity remains');
});
test('the connection badge distinguishes transport loss and stale GUI without issuing commands',()=>{
  let now=1;const nodes=new Map(),context=createContext({state:null,socket:{readyState:1},WebSocket:{OPEN:1},
    performance:{now:()=>now},lastStateAt:1,freshnessWindow:()=>250,stateDisplay:{syncing:()=>true},
    $:id=>{if(!nodes.has(id))nodes.set(id,{textContent:'',style:{},dataset:{},classList:{add(){},toggle(){}},setAttribute(){}});return nodes.get(id);},
    renderSignals(){},renderDiagnostics(){},renderPositions(){},renderMachine(){},
    renderStatus(){context.paintConnectionLabels(context.isFresh());},
    request(){throw Error('Painting must not request anything');},command(){throw Error('Painting must not command anything');}});
  runInContext(source.slice(source.indexOf('function isConnected()'),source.indexOf('function controls()'))+
    source.slice(source.indexOf('function paintConnectionLabels('),source.indexOf('function createStateDisplay(')),context);
  context.renderStatus();assert.equal(nodes.get('mode').textContent,'Offline');
  for(const [mode,hardware,fault,owned] of [
    ['live',true,false,true],['live',true,false,false],['live',false,true,false],['simulation',false,false,true]]){
    context.state={mode,hardware_connected:hardware,can_control:owned,build:'native-C ESP32-P4',firmware_version:'0.3.31',busy:false,controller:{runtime:'esp32-p4',diagnostics:{state:fault?'fault':'ready'}}};
    const before=structuredClone(context.state);context.paintState();
    assert.equal(nodes.get('mode').textContent,'Online');
    assert.equal(nodes.get('mode').dataset.connection,'online');
    assert.equal(nodes.get('build').textContent,' 0.3.31');
    assert.deepEqual(context.state,before);
  }
  context.state.program={run_id:'p4-1',status:'running'};context.state.busy=true;
  for(const [speed,text] of [[null,'— mm/s'],[undefined,'— mm/s'],[NaN,'— mm/s'],[Infinity,'— mm/s'],['10','— mm/s'],[0,'0,0 mm/s'],[12.34,'12,3 mm/s']]){
    context.state.speed=speed;const before=structuredClone(context.state);assert.doesNotThrow(()=>context.paintState());assert.equal(nodes.get('activity').textContent,text);assert.deepEqual(context.state,before);
  }
  const assertOffline=()=>{
    context.paintState();
    assert.equal(nodes.get('mode').textContent,'Offline');
    assert.equal(nodes.get('mode').dataset.connection,'offline');
  };
  now=251;assertOffline();
  context.lastStateAt=now;context.paintState();assert.equal(nodes.get('mode').textContent,'Online');
  context.socket.readyState=3;assertOffline();
  context.socket.readyState=1;context.paintState();assert.equal(nodes.get('mode').textContent,'Online');
  context.uiReloadRequired=true;context.paintState();
  assert.equal(nodes.get('mode').textContent,'Veraltet');
  assert.equal(nodes.get('mode').dataset.connection,'stale');
  assert.equal(nodes.get('mode').title,'Seite neu laden.');
  assert.equal(nodes.has('link-label'),false);
  const markup=readFileSync(new URL('../../src/frontend/panel.html',import.meta.url),'utf8');
  const css=readFileSync(new URL('../../src/frontend/panel.css',import.meta.url),'utf8');
  assert.match(markup,/id="mode" data-connection="offline">Offline<\/span>/);
  assert.doesNotMatch(markup,/link-label|link-dot/);
  assert.match(markup,/PipNC<span id="build"><\/span>/);
  assert.match(css,/#mode:is\(\[data-connection="offline"\],\[data-connection="stale"\]\)\s*\{background:[^}]+\}/);
});
test('unknown axes show the original dash with an accessible reference explanation',()=>{
  const nodes=new Map();const get=id=>{if(!nodes.has(id)){const classes={toggle(){}};nodes.set(id,{textContent:'',classList:classes,setAttribute(name,value){this[name]=value;},closest:()=>({classList:classes}),querySelector:()=>({textContent:''})});}return nodes.get(id);};
  const context=createContext({state:{hardware_connected:true,referenced:{X:false,Y:false,Z:false},capabilities:{}},stateDisplay:{syncing:()=>false},isFresh:()=>true,$:get,renderAxisTravel(){}});
  runInContext(source.slice(source.indexOf('function numberText('),source.indexOf('function renderAxisTravel(')),context);
  runInContext(source.slice(source.indexOf('function renderPositions('),source.indexOf("let graphicKey=")),context);
  context.renderPositions();for(const axis of ['X','Y','Z']){assert.equal(get('rel-'+axis).textContent,'—');assert.equal(get('rel-'+axis)['aria-label'],'Nicht referenziert');}
  context.state.operation='home';context.state.homing_phase={axis:'Z'};context.renderPositions();assert.equal(get('rel-Z').textContent,'Ref. …');assert.equal(get('rel-X').textContent,'—');
});
test('generic USB diagnostics never mount before a real controller identity or reappear on an unknown closed connection',()=>{
 let allocations=0;const c=createContext({state:null,usbResetSlider:null,diagnosticsKey:null,$:()=>null,document:{createElement(){allocations++;throw Error('unknown destination cannot create USB controls');}}});
 runInContext(source.slice(source.indexOf('function mountDiagnostics('),source.indexOf('function updateProgramStatus(')),c);
 assert.doesNotThrow(()=>c.mountDiagnostics());assert.doesNotThrow(()=>c.renderDiagnostics());assert.equal(allocations,0);
 c.state={controller:{runtime:'esp32-p4',id:'ethercat'}};assert.doesNotThrow(()=>c.mountDiagnostics());assert.doesNotThrow(()=>c.renderDiagnostics());c.state=null;assert.doesNotThrow(()=>c.renderDiagnostics());assert.equal(allocations,0);
});
