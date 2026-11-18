import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext,Script} from 'node:vm';
import {Element,collect} from './helpers/diagnostic-dom.mjs';
import {installStatusText} from './helpers/status-text.mjs';
const source=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');
new Script(source);
const c=createContext({});
installStatusText(c);
runInContext(source.slice(source.indexOf('function diagnosticSummary('),source.indexOf('function recordMotionLimit(')),c);
const state={hardware_connected:true,referenced:{X:true,Y:true,Z:true},controller:{label:'ncUSB',diagnostics:{connected:true,state:'ready',reference_missing:[]}}};
const report=(info={},extra={},fresh=true)=>JSON.parse(JSON.stringify(c.diagnosticSummary({...state,...extra,controller:{...state.controller,diagnostics:{...state.controller.diagnostics,...info}}},fresh)));
let count=0;function test(name,run){try{run();count++;}catch(e){e.message=name+': '+e.message;throw e;}}
test('legacy incident identifies unknown status without claiming a hardware cause',()=>{const r=report({state:'fault',connected:false,status_flags:16,reference_missing:['X','Y','Z'],detail:'USB angehalten: Controller nicht im geklärten Stillstand. Not-Halt/Antriebe prüfen. · Not-Halt lösen und Quittieren wählen.'});assert.equal(r.headline,'Controllerstatus 0x10 ungeklärt');assert.match(r.cause,/nicht aufgezeichnet/);assert.equal(r.connection,'USB-Abfrage beendet');assert.ok(!r.headline.includes('Not-Halt'));});
test('first fault wins over a later failed recovery',()=>{const r=report({state:'fault',fault_event:{kind:'usb_error',message:'USB-Lesen fehlgeschlagen',status_flags:0},detail:'Controller nicht im geklärten Stillstand',recovery_error:{message:'Anderer Fehler'},status_flags:16});assert.equal(r.headline,'USB-Lesen fehlgeschlagen');});
test('unexpected reference is distinct from transport failure',()=>{const r=report({state:'fault',fault_event:{kind:'reference',message:'Unerwarteter Referenzeingang: Y',status_flags:0}});assert.match(r.headline,/Referenzschalter/);assert.match(r.cause,/Y/);});
test('known event gives an honest explanation for an unknown bit',()=>{const r=report({state:'fault',fault_event:{kind:'controller_status',message:'Status',status_flags:32}});assert.match(r.headline,/0x20/);assert.match(r.cause,/noch nicht geklärt/);});
test('raw trace budget is never promoted to a machine error',()=>{const r=report({trace:{budget_reached:true}});assert.equal(r.headline,'Bereit');assert.equal(r.level,'info');});
test('no current connection masks downstream missing reference',()=>{const r=report({connected:false,reference_missing:['X']});assert.equal(r.headline,'Keine aktuelle USB-Rückmeldung');});
test('freshness of server data has priority over old box data',()=>{const r=report({state:'fault',status_flags:16},{},false);assert.match(r.headline,/PipNC-Server/);});
test('missing reference is factual and only shown after a healthy connection',()=>{const r=report({reference_missing:['Y','Z']});assert.equal(r.headline,'Referenz fehlt');assert.equal(r.reference,'Fehlt: Y, Z');});
test('active homing is not presented as a missing reference',()=>{assert.equal(report({state:'busy',reference_missing:['X']},{busy:true,operation:'home'}).headline,'Referenzfahrt läuft');});
test('native homing names the active axis and operator phase',()=>{const r=report({state:'busy',reference_missing:['X','Y']},{busy:true,operation:'home',homing_phase:{axis:'Z',phase:'release_braking'}});assert.equal(r.headline,'Referenz Z · freien Stillstand bestätigen');});
test('critical global storage issue is not presented as ready',()=>{const r=report({}, {system:{storage:{level:'critical',message:'Speicher voll'}}});assert.equal(r.headline,'Systemspeicher fast voll');assert.equal(r.level,'critical');});
test('EtherCAT motion fault keeps the real connection and concrete drive reason',()=>{const r=JSON.parse(JSON.stringify(c.diagnosticSummary({...state,controller:{id:'ethercat',label:'EtherCAT',diagnostics:{state:'fault',connected:true,fault_event:{kind:'motion',message:'Y · Antrieb meldet Fehler (Status 0x800D).'}}}})));assert.match(r.headline,/Y.*0x800D/);assert.equal(r.connection,'Aktuell');assert.match(r.cause,/Verbindung ist aktuell/);assert.ok(!r.headline.includes('USB'));});
test('incomplete EtherCAT process data retain the actual WKC explanation',()=>{const r=JSON.parse(JSON.stringify(c.diagnosticSummary({...state,hardware_connected:false,ethercat:{fresh:true},controller:{id:'ethercat',diagnostics:{connected:false,detail:'WKC 0 statt 12.'}}})));assert.equal(r.headline,'EtherCAT-Prozessdaten nicht bereit');assert.match(r.cause,/WKC 0/);});
test('a pending recovery displays its progress while fault bits are still active',()=>{const r=report({state:'fault',fault_event:{kind:'motion',message:'Z · Fehler 0x000D'}},{busy:true,operation:'recover',message:'Antriebsfehler werden quittiert.'});assert.equal(r.headline,'Antriebsfehler werden quittiert.');assert.equal(r.level,'warning');});
test('a terminal warning is not presented as ready even without the Error bit',()=>{const r=report({state:'warning',detail:'Z · Klemmenwarnung (Status 0x0005).'});assert.equal(r.level,'warning');assert.match(r.headline,/Z.*0x0005/);assert.notEqual(r.headline,'Bereit');});
test('legacy USB status and technical details still mount once without occupying CORE',()=>{
  const root=new Element('main'),cat=new Element('section'),core=new Element('section');cat.id='diagnostic-view';core.id='core-view';root.append(cat,core);
  cat.prepend=node=>{node.parent=cat;cat.children.unshift(node);};
  const context=createContext({state:{controller:{id:'ncusb'}},document:{createElement:tag=>new Element(tag)},$:id=>collect(root).find(node=>node.id===id),
    slideToConfirm:()=>({node:new Element('div')})});
  runInContext('let usbResetSlider;'+source.slice(source.indexOf('function mountDiagnostics('),source.indexOf('function renderDiagnostics(')),context);
  context.mountDiagnostics();context.mountDiagnostics();
  assert.equal(cat.children.length,1);assert.equal(cat.children[0].id,'adapter-diagnostics');assert.equal(core.children.length,0);
  assert.ok(collect(cat).some(node=>node.id==='diagnostic-details'));
});
console.log(`${count} concise diagnostic summary tests passed.`);
