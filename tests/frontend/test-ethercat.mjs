import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {Element,collect,value,pageHarness,snapshot} from './helpers/diagnostic-dom.mjs';
const source=readFileSync(new URL('../../src/frontend/pages/ethercat/page.js',import.meta.url),'utf8');
test('UI12 CAT shows bus facts only; the canonical global status owns machine causes',()=>{
  const {root,context}=pageHarness(source,'diagnostic-view'),api=context.window.PipNcEthercat,state=snapshot();state.controller.ui_version=12;
  state.ethercat.fresh=false;state.ethercat.state=5;state.ethercat.error={id:1014,params:{}};const before=structuredClone(state);api.update(state);
  assert.equal(root.querySelector('.cat-summary').textContent,'Störung');assert.deepEqual(state,before);
  api.update({controller:state.controller,ethercat:{state:0}},{details:false});assert.equal(root.querySelector('.cat-summary').textContent,'Störung');
  for(const error of [{id:999999,params:{}},'Ethernet PHY link is down']){state.ethercat.error=error;api.update(state);assert.equal(root.querySelector('.cat-summary').textContent,'Störung');}
  state.ethercat.state=4;state.ethercat.fresh=true;state.ethercat.process_data_valid=false;api.update(state);assert.match(root.querySelector('.cat-summary').textContent,/OP.*Keine aktuellen Prozessdaten/);assert.doesNotMatch(root.querySelector('.cat-summary').textContent,/läuft/);
  state.ethercat.process_data_valid=true;api.update(state);assert.match(root.querySelector('.cat-summary').textContent,/EtherCAT läuft.*6 Teilnehmer/);assert.doesNotMatch(root.querySelector('.cat-summary').textContent,/Kabel|Unbekannte|Ethernet|\[object Object\]/);
  for(const [status,label] of [[0,'EtherCAT aus'],[1,'Startversuch'],[2,'PREOP'],[3,'SAFEOP']]){state.ethercat.state=status;state.ethercat.operational=false;api.update(state);assert.ok(root.querySelector('.cat-summary').textContent.startsWith(label));}
});
test('CAT contains protocol/PDO/SDO values and no controller positions, parameters or CPU timer statistics',()=>{
  const {root,context}=pageHarness(source,'diagnostic-view'),api=context.window.PipNcEthercat,state=snapshot(),before=structuredClone(state);api.update(state);
  const text=collect(root).map(node=>node.textContent).join('\n');
  assert.match(text,/6 Teilnehmer · WKC 12 \/ 12 · OP bestätigt/);assert.equal(value(root,'Zähler · roh 16 Bit'),'1003');assert.equal(value(root,'Sollgeschwindigkeit'),'-123');
  assert.equal(value(root,'Nenn-Versorgungsspannung'),'48000 mV');assert.equal(value(root,'Maximaler Fahrstrom'),'4200 mA');
  assert.doesNotMatch(text,/Maschinenposition ·|Schrittzähler · fortlaufend|Positionsverstärkung|Totband während|Maximalgeschwindigkeit|GPTimer|Task-Priorität|Verspätung|µs Zyklus|Normalabweichung/);
  assert.doesNotMatch(text,/Erwartete Belegung|RefX\/Y\/Z nutzt|REF fährt Z → Y → X|MAN\/TOUCH erfordern vollständige Referenz|X\/Y\/Z = Teilnehmer/);
  assert.doesNotMatch(text,/stehen unter CORE|Leitungslaufzeit|Keine eigenen Prozessdaten|Keine zusätzlichen Motor-Startparameter|keine Not-Halt- oder Referenzfunktion|keine Rückmeldung vom Aggregat|bei jeder Businitialisierung angewendet/);
  assert.equal(collect(root).filter(node=>node.textContent==='Beim Busstart angewendet.').length,0);
  assert.ok(collect(root).some(node=>node.textContent==='REF wird verworfen.'));
  assert.equal(value(root,'Ausgang 1 · Alive'),'0');assert.equal(value(root,'Ausgang 2 · Spindel'),'1');assert.equal(value(root,'Ausgang 3 · Kühlung'),'0');
  const fields=collect(root),address=label=>fields.find(node=>node.textContent===label).parent.querySelector('.cat-address').textContent;
  assert.equal(address('Geschwindigkeitsbereich'),'8012:08');assert.equal(address('Feedback: 1 = intern'),'8012:05');assert.deepEqual(state,before);
  const categories=root.querySelector('.cat-categories');categories.children[1].onclick();assert.equal(root.children[0].dataset.category,'startup');
});
test('EL2008 shows physical Alive/Spindle/Coolant bits read-only, independently of logical auxiliary states',()=>{
  const {root,context}=pageHarness(source,'diagnostic-view'),api=context.window.PipNcEthercat,state=snapshot();state.spindle=false;state.coolant=false;state.ethercat.do=7;api.update(state);
  const card=root.querySelector('.cat-columns').children[2];
  for(const label of ['Ausgang 1 · Alive','Ausgang 2 · Spindel','Ausgang 3 · Kühlung'])assert.equal(value(card,label),'1',label);
  for(let i=4;i<=8;i++)assert.equal(value(card,'Ausgang '+i),'0');
  const address=label=>collect(card).find(node=>node.textContent===label).parent.querySelector('.cat-address').textContent;
  assert.equal(address('Ausgang 1 · Alive'),'7000:01');assert.equal(address('Ausgang 2 · Spindel'),'7010:01');assert.equal(address('Ausgang 3 · Kühlung'),'7020:01');
  assert.ok(!collect(card).some(node=>['button','input','select'].includes(node.tagName)),'Alive has no operator write surface');
  state.ethercat.do=5;api.update(state);assert.equal(value(card,'Ausgang 1 · Alive'),'1');assert.equal(value(card,'Ausgang 2 · Spindel'),'0');assert.equal(value(card,'Ausgang 3 · Kühlung'),'1');
  state.ethercat.process_data_valid=false;api.update(state);assert.equal(value(card,'Ausgang 1 · Alive'),'—','no healthy Alive signal is invented from an invalid process image');
});
test('expected cards never invent detected types, OP or PDOs for missing or mismatched participants',()=>{
  const {root,context}=pageHarness(source,'diagnostic-view'),api=context.window.PipNcEthercat,state=snapshot();api.update(state);
  const cards=root.querySelector('.cat-columns').children;assert.equal(cards.length,6);assert.equal(value(cards[3],'Erkannter Typ'),'EL7041');
  state.ethercat.slaves[3].product_code=0x03fa3052;api.update(state);assert.equal(value(cards[3],'Erkannter Typ'),'EL1018');assert.equal(value(cards[3],'Zähler · roh 16 Bit'),'—');
  state.ethercat.responding=0;api.update(state);assert.ok(cards.every(card=>value(card,'Buszustand')==='—'));assert.ok(cards.every(card=>value(card,'Erkannter Typ')==='—'));
});
test('EL1018 names only the two assigned inputs and preserves actual raw bits without claiming contact feedback',()=>{
  const {root,context}=pageHarness(source,'diagnostic-view'),api=context.window.PipNcEthercat,state=snapshot();state.ethercat.di=3;api.update(state);
  const card=root.querySelector('.cat-columns').children[1];
  assert.equal(value(card,'Eingang 1 · Abschaltzweig OK'),'1');assert.equal(value(card,'Eingang 2 · Maschine eingeschaltet'),'1');
  for(let i=3;i<=8;i++)assert.equal(value(card,'Eingang '+i),'0');
  state.ethercat.di=1;api.update(state);assert.equal(value(card,'Eingang 1 · Abschaltzweig OK'),'1');assert.equal(value(card,'Eingang 2 · Maschine eingeschaltet'),'0');
  state.ethercat.di_valid=false;api.update(state);assert.equal(value(card,'Eingang 1 · Abschaltzweig OK'),'—');assert.equal(value(card,'Eingang 2 · Maschine eingeschaltet'),'—');
  assert.doesNotMatch(collect(card).map(node=>node.textContent).join('\n'),/A1|Schützkontakt|Kontaktrückmeldung/);
});
test('view wait retains CAT rows while recovery permissions still follow the current base immediately',()=>{
  const {root,context}=pageHarness(source,'diagnostic-view'),api=context.window.PipNcEthercat,state=snapshot(),calls=[];
  let generation;api.update(state,{canRecover:true,onRecover:()=>calls.push('recover'),protect:(_root,fn)=>{generation=fn;}});
  const button=root.querySelector('.cat-recover');assert.equal(button.disabled,false);const before=generation();
  api.update({controller:state.controller,capabilities:state.capabilities,busy:true,ethercat:{do:0}},{details:false,canRecover:true,onRecover:()=>calls.push('recover')});
  assert.equal(button.disabled,true);assert.ok(generation()>before);button.onclick();assert.deepEqual(calls,[]);assert.equal(value(root,'Zähler · roh 16 Bit'),'1003');
  state.ethercat.process_data_valid=false;api.update(state);assert.equal(value(root,'Zähler · roh 16 Bit'),'—');assert.equal(value(root,'Maximaler Fahrstrom'),'4200 mA');
});
test('CAT alone reads master-phase data with measured masks, raw negative AL-WKC and pre-cleanup time',()=>{
  const {root,context}=pageHarness(source,'diagnostic-view'),api=context.window.PipNcEthercat,state=snapshot();
  state.core.receive_timing={valid:true,cycle:123,stage_mask:63,al_wkc:6};api.update(state);
  assert.equal(value(root,'AL-WKC · roh'),'—');assert.equal(value(root,'Erfasster OP-Zyklus'),'—','obsolete CORE fields are not adopted');
  state.ethercat.receive_timing={valid:true,cycle:99,stage_mask:63,lrw_send_us:0,lrw_wait_us:100,al_send_us:5,al_wait_us:650,
    lrw_send_max_us:25,lrw_wait_max_us:100,al_send_max_us:5,al_wait_max_us:650,pre_fault_us:780,al_wkc:-1};
  const before=structuredClone(state);api.update(state);assert.deepEqual(state,before);
  assert.equal(value(root,'Erfasster OP-Zyklus'),'99');assert.equal(value(root,'LRW senden · letzter OP-Zyklus'),'0 µs');
  assert.equal(value(root,'AL-Abfrage empfangen · letzter OP-Zyklus'),'650 µs');assert.equal(value(root,'LRW senden · Maximum seit Businitialisierung'),'25 µs');
  assert.equal(value(root,'Zeit vor Fehlerbereinigung · ohne SAFEOP-Cleanup'),'780 µs');assert.equal(value(root,'AL-WKC · roh'),'-1');
  const row=collect(root).find(node=>node.textContent==='AL-WKC · roh').parent;
  api.update({controller:state.controller},{details:false,fresh:false});
  assert.equal(value(root,'AL-WKC · roh'),'-1');assert.equal(collect(root).find(node=>node.textContent==='AL-WKC · roh').parent,row,'view wait preserves the actual DOM');
  state.ethercat.fresh=false;state.ethercat.process_data_valid=false;api.update(state);
  assert.equal(value(root,'AL-WKC · roh'),'-1','a fresh CAT snapshot keeps measured history after STOP');assert.equal(value(root,'Zähler · roh 16 Bit'),'—');
  state.ethercat.receive_timing.stage_mask=1;state.ethercat.receive_timing.al_wkc=6;api.update(state);
  for(const label of ['AL-WKC · roh','AL-Abfrage empfangen · letzter OP-Zyklus','Zeit vor Fehlerbereinigung · ohne SAFEOP-Cleanup'])assert.equal(value(root,label),'—');
  assert.equal(value(root,'AL-Abfrage empfangen · Maximum seit Businitialisierung'),'650 µs');
  state.ethercat.receive_timing.valid=false;api.update(state);
  assert.equal(value(root,'LRW senden · letzter OP-Zyklus'),'—');assert.equal(value(root,'AL-Abfrage empfangen · Maximum seit Businitialisierung'),'—');
  state.ethercat.receive_timing=null;api.update(state);assert.equal(value(root,'Erfasster OP-Zyklus'),'—');
  state.ethercat.receive_timing={valid:true,stage_mask:16,al_wkc:NaN};api.update(state);assert.equal(value(root,'AL-WKC · roh'),'—');
});
test('diagnostic navigation is always CAT/Ethernet and never selects another adapter',()=>{
  const {context}=pageHarness(source,'diagnostic-view'),meta=context.window.PipNcAdapterDiagnostics.meta;
  for(const controller of [null,{id:'ethercat'},{id:'ncusb'},{id:'picobob'}])assert.equal(meta(controller).label,'CAT');
  assert.doesNotMatch(source,/PicoBOB|ncUSB|pico_bob|pico-bob|const usb=/);
});
test('a full socket close retains CAT DOM/values instead of selecting USB fallback, while every action stays withdrawn',()=>{
 const {root,context}=pageHarness(source,'diagnostic-view'),api=context.window.PipNcEthercat,state=snapshot(),calls=[];state.controller.ui_version=12;state.controller.permissions={recover:{allowed:true}};
 api.update(state,{canRecover:true,onRecover:()=>calls.push('recover')});const section=root.querySelector('.cat-diagnostics'),tree=collect(section),button=root.querySelector('.cat-recover');assert.equal(section.hidden,false);assert.equal(value(root,'Zähler · roh 16 Bit'),'1003');
 for(const details of [false,true]){api.update(null,{fresh:false,details,canRecover:true,onRecover:()=>calls.push('recover')});assert.equal(section.hidden,false);assert.deepEqual(collect(section),tree);assert.equal(value(root,'Zähler · roh 16 Bit'),'1003');assert.equal(section.attributes['aria-busy'],'true');assert.equal(button.disabled,true);button.onclick();}
 assert.deepEqual(calls,[]);state.ethercat.process_data_valid=false;api.update(state);assert.equal(value(root,'Zähler · roh 16 Bit'),'—','a new bound invalid value overrides retained decoration');
});
test('cold unknown destination never shows USB markup, P4 topology is correct before CAT details, and genuine legacy states still reveal their own view',()=>{
 const {root,context}=pageHarness(source,'diagnostic-view'),api=context.window.PipNcEthercat;
 const head=new Element('div'),signals=new Element('div'),note=new Element('p');head.className='signals-head';signals.id='signal-groups';note.className='signal-note';for(const node of [head,signals,note]){node.hidden=true;root.append(node);}
 const html=readFileSync(new URL('../../src/frontend/panel.html',import.meta.url),'utf8');for(const marker of ['class="signals-head" hidden','id="signal-groups" hidden','class="signal-note" hidden'])assert.ok(html.includes(marker));
 api.mount();api.update(null,{fresh:false,details:false});for(const node of [head,signals,note])assert.equal(node.hidden,true);
 const state=snapshot();api.update({controller:state.controller},{details:false,fresh:true});assert.equal(root.querySelector('.cat-columns').children.length,6);assert.equal(root.querySelector('.cat-diagnostics').hidden,false);for(const node of [head,signals,note])assert.equal(node.hidden,true);
 api.update(state);api.update(null,{fresh:false,details:false});for(const node of [head,signals,note])assert.equal(node.hidden,true);assert.equal(value(root,'Zähler · roh 16 Bit'),'1003');
 api.update({controller:{id:'ncusb'}},{details:false});assert.equal(root.querySelector('.cat-diagnostics').hidden,true);for(const node of [head,signals,note])assert.equal(node.hidden,false,'a confirmed legacy connection retains its existing signal presentation');
});
