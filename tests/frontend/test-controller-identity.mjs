import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext} from 'node:vm';
import {test} from 'node:test';

const source=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');

test('the PipNC header adds no controller badge or adapter-selection surface',()=>{
  assert.doesNotMatch(source,/controller-label|mountControllerLabel/);
  assert.doesNotMatch(source,/controller_select|allowEpochChange|controller-select|controller-choice|controllerChoice|controllerOptionsKey/);
  assert.doesNotMatch(source,/last_switch|switch_reasons|can_select|\.switching|controller\?\.options/);
  const nav=runInContext(source.slice(source.indexOf('const navigationItems='),source.indexOf("$('program-global').onclick"))+';navigationItems',createContext({}));
  assert.equal(nav.programs.short,'GEN');assert.equal(nav.programs.name,'Generator');assert.equal(nav.generator,undefined,'only the label changes; the programs page identity remains');
});
test('actual header painting uses short factual mode and authority labels without hardware identity or commands',()=>{
  let fresh=true,syncing=false;const nodes=new Map(),context=createContext({state:null,isFresh:()=>fresh,stateDisplay:{syncing:()=>syncing},
    $:id=>{if(!nodes.has(id))nodes.set(id,{textContent:'',hidden:id==='build',style:{},dataset:{},classList:{add(){},toggle(){}},setAttribute(){}});return nodes.get(id);},
    renderSignals(){},renderDiagnostics(){},renderPositions(){},renderMachine(){},renderStatus(){},
    request(){throw Error('Painting must not request anything');},command(){throw Error('Painting must not command anything');}});
  runInContext(source.slice(source.indexOf('function headerStateLabels('),source.indexOf('function createStateDisplay(')),context);
  for(const [mode,hardware,fault,owned,expected] of [
    ['live',true,false,true,'Online'],['live',true,false,false,'Online'],['live',false,false,false,'Störung'],
    ['live',false,true,false,'Störung'],['live',true,true,true,'Störung'],['simulation',false,false,true,'Simulation']]){
    context.state={mode,hardware_connected:hardware,can_control:owned,build:'native-C ESP32-P4',busy:false,controller:{id:'ethercat',diagnostics:{state:fault?'fault':'ready'}}};
    const before=structuredClone(context.state);context.paintState();
    assert.equal(nodes.get('mode').textContent,expected);assert.equal(nodes.get('link-label').textContent,owned?'Freigegeben':'Anzeige');
    assert.doesNotMatch(nodes.get('mode').textContent+' '+nodes.get('link-label').textContent,/ESP|EtherCAT|CAT|native|USB/i);
    assert.equal(nodes.get('build').hidden,true,'painting never reveals the hidden compatibility build element');
    assert.deepEqual(context.state,before,'display labels cannot change fault or ownership data');
  }
  for(const [runtime,hardware,busy,expected] of [[0,false,false,'Online'],[8,false,true,'Online'],[2,false,true,'Online'],[2,true,false,'Online'],[3,false,false,'Online']]){
    context.state={mode:'live',hardware_connected:hardware,busy,speed:0,can_control:true,controller:{runtime:'esp32-p4',runtime_mode:runtime,diagnostics:{state:'ready'}}};
    context.paintState();assert.equal(nodes.get('mode').textContent,expected);assert.equal(nodes.get('link-label').textContent,'Freigegeben');
  }
  context.state.program={run_id:'p4-1',status:'running'};context.state.busy=true;
  for(const [speed,text] of [[null,'— mm/s'],[undefined,'— mm/s'],[NaN,'— mm/s'],[Infinity,'— mm/s'],['10','— mm/s'],[0,'0,0 mm/s'],[12.34,'12,3 mm/s']]){
    context.state.speed=speed;const before=structuredClone(context.state);assert.doesNotThrow(()=>context.paintState());assert.equal(nodes.get('activity').textContent,text);assert.deepEqual(context.state,before);
  }
  fresh=false;context.paintState();assert.equal(nodes.get('mode').textContent,'Offline');assert.equal(nodes.get('link-label').textContent,'Anzeige');
  fresh=true;syncing=true;context.paintState();assert.notEqual(nodes.get('mode').textContent,'Offline');assert.equal(nodes.get('link-label').textContent,'Anzeige');
  syncing=false;context.state.controller.runtime_mode=2;context.state.hardware_connected=true;let stable=false;context.connectionToast={transportFresh:()=>stable};
  context.paintState();assert.equal(nodes.get('mode').textContent,'Offline');assert.equal(nodes.get('link-label').textContent,'Freigegeben','presentation recovery never changes actual authority');
  stable=true;context.paintState();assert.equal(nodes.get('mode').textContent,'Online');
  context.uiReloadRequired=true;for(const value of [true,false,true]){fresh=value;context.paintConnectionLabels();assert.equal(nodes.get('mode').textContent,'Seite neu laden');assert.equal(nodes.get('link-label').textContent,'Anzeige');}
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
