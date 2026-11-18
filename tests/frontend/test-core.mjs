import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {collect,value,pageHarness,snapshot} from './helpers/diagnostic-dom.mjs';
const source=readFileSync(new URL('../../src/frontend/pages/core/page.js',import.meta.url),'utf8');
test('CORE displays existing controller values, loaded ramp parameters and real timing without new calculations',()=>{
  const {root,context}=pageHarness(source,'core-view'),api=context.window.PipNcCore,state=snapshot(),before=structuredClone(state);api.update(state);
  assert.equal(value(root,'Schrittzähler · fortlaufend'),'-100 inc');assert.equal(value(root,'Maschinenposition · aus Schrittzähler'),'-0.125 mm');
  assert.equal(value(root,'Sollposition'),'100 mm');assert.equal(value(root,'Reglerausgang'),'-2 mm/s');assert.equal(value(root,'Schleppabstand · Schrittzähler'),'-0.002 mm');
  assert.equal(value(root,'Geladene MAN-Beschleunigung'),'20 mm/s²');assert.equal(value(root,'Geladene MAN-Bremsverzögerung'),'30 mm/s²');
  assert.equal(value(root,'Bahn · Totband während Fahrt'),'0 mm');assert.equal(value(root,'Motionregler · zuletzt'),'200 µs');
  assert.equal(collect(root).filter(node=>node.className==='card-head').length,7);assert.deepEqual(state,before);
});
test('CORE retains its last view during pending transport, but accepts bound nulls/ref loss instead of stale values',()=>{
  const {root,context}=pageHarness(source,'core-view'),api=context.window.PipNcCore,state=snapshot();api.update(state);
  api.update({controller:state.controller},{details:false,fresh:false});assert.equal(value(root,'Maschinenposition · aus Schrittzähler'),'-0.125 mm');
  state.core.axes.X.position_mm=null;state.core.axes.X.referenced=false;api.update(state);
  assert.equal(value(root,'Maschinenposition · aus Schrittzähler'),'—');assert.equal(value(root,'Referenziert'),'Nein');
  state.core.axes.X.target_mm=NaN;api.update(state);assert.equal(value(root,'Sollposition'),'—');
  state.core.process_data_valid=false;state.core.mode=0;state.core.timing.historical=true;api.update(state);
  assert.equal(value(root,'Geladene MAN-Beschleunigung'),'20 mm/s²');assert.equal(value(root,'Motionregler · zuletzt'),'200 µs');assert.equal(root.querySelector('.cat-summary'),null);assert.equal(value(root,'Reglermodus'),'STOP','raw motion STOP is independent of native CORE RUN');
  state.core.timing.sampled=false;api.update(state);assert.equal(value(root,'Motionregler · zuletzt'),'—');assert.equal(value(root,'Zyklusvorgabe'),'1000 µs');assert.equal(root.querySelector('.cat-summary'),null);
});
const checklist=root=>collect(root.querySelector('.core-conditions')).filter(node=>node.tagName.toLowerCase()==='td');
test('CORE keeps a four-row OK table even with no active event and uses only current native bits',()=>{
  const {root,context}=pageHarness(source,'core-view'),api=context.window.PipNcCore,state=snapshot();
  state.core.process_data_valid=true;state.core.events=[];state.controller.core_status_bits=0;api.update(state);
  const fields=checklist(root);
  assert.deepEqual(fields.map(node=>node.textContent),['1','1','1','1']);
  assert.equal(root.querySelector('.cat-summary'),null);
  assert.equal(root.querySelector('.core-event-ack'),null);
  state.controller.core_status_bits=0x12;api.update(state);
  assert.deepEqual(checklist(root),fields);assert.deepEqual(fields.map(node=>node.textContent),['1','0','0','1']);
  state.core.process_data_valid=false;api.update(state);
  assert.deepEqual(fields.map(node=>node.textContent),['1','0','—','—']);
  api.update(state,{details:false});assert.deepEqual(fields.map(node=>node.textContent),['—','—','—','—']);
});
test('CORE shows only supplied planner generation/lookahead and HOME/CTRL state, never fabricates CPU load or total duration',()=>{
  const {root,context}=pageHarness(source,'core-view'),api=context.window.PipNcCore,state=snapshot();
  state.core.program={id:123,phase:'running',window_generation:2,published_generation:3,acknowledged_generation:2,buffered_seconds:1.25,total_known:false};
  state.core.homing_active=true;state.core.homing_phase='seek';api.update(state);
  assert.equal(value(root,'Geplanter Vorlauf'),'1.25 s');assert.equal(value(root,'Aktives Fenster'),'2');assert.equal(value(root,'Veröffentlichtes Fenster'),'3');assert.equal(value(root,'Gesamtdauer bekannt'),'Nein');
  assert.equal(root.querySelector('.core-progress'),null);assert.doesNotMatch(collect(root).map(node=>node.textContent).join('\n'),/CPU-Last|100 %/);
  state.core.program=null;api.update(state);assert.equal(value(root,'Native Lauf-ID'),'—');
  state.core.homing_active=false;state.core.error='';state.core.runtime_error='publication-exceeded-1ms';api.update(state);
  assert.equal(root.querySelector('.core-progress'),null);assert.doesNotMatch(collect(root).map(node=>node.textContent).join('\n'),/publication-exceeded-1ms/);
});
test('changing fault causes cannot add a second status line or shift the CORE diagnostic tree',()=>{
  const {root,context}=pageHarness(source,'core-view'),api=context.window.PipNcCore,state=snapshot();
  state.can_control=true;state.core.events=[{id:11,kind:'bus',code:2}];api.update(state);
  const elements=collect(root),texts=elements.map(node=>node.textContent);
  for(const cause of ['Ethernet PHY link is down','','Ethernet PHY link lost during commissioning','EtherCAT-Kabelverbindung fehlt.','']){
    Object.assign(state.core,{error:cause,runtime_error:cause,homing_active:true,homing_error:cause,recovery_active:true,recovery_error:cause});state.core.events[0].cause=cause;
    const before=structuredClone(state);api.update(state);
    assert.deepEqual(collect(root),elements,'error arrival/clear cannot create, remove or replace a diagnostic element');
    assert.deepEqual(collect(root).map(node=>node.textContent),texts,'the cause belongs to the one shared status line');
    assert.equal(root.querySelector('.core-progress'),null);assert.equal(value(root,'Ursache'),undefined);assert.equal(root.querySelector('.cat-summary'),null);assert.deepEqual(state,before);
  }
});
test('CORE keeps CPU1 bus-processing totals but never renders EtherCAT master phases or raw AL-WKC',()=>{
  const {root,context}=pageHarness(source,'core-view'),api=context.window.PipNcCore,state=snapshot();
  state.ethercat.receive_timing={valid:true,cycle:99,stage_mask:63,lrw_send_us:0,al_wkc:-1};
  state.core.receive_timing=structuredClone(state.ethercat.receive_timing);api.update(state);
  assert.equal(value(root,'Busverarbeitung · zuletzt'),'100 µs');
  assert.equal(value(root,'Motionregler · zuletzt'),'200 µs');
  assert.doesNotMatch(collect(root).map(node=>node.textContent).join('\n'),/EtherCAT-Phasen|LRW|AL-WKC|Phasenmaske|OP-Zyklus|SAFEOP-Cleanup/);
});
test('UI12 CORE uses central numeric mode/phase labels and never displays native cause descriptors twice',()=>{
  const {root,context}=pageHarness(source,'core-view'),api=context.window.PipNcCore,state=snapshot();state.controller.ui_version=12;
  state.core.mode=4;state.core.program={phase:24};state.core.error={id:1014,params:{}};state.core.runtime_error={id:4007,params:{}};api.update(state);
  assert.equal(value(root,'Reglermodus'),'Halten');assert.equal(value(root,'Phase'),'Lauf');assert.equal(root.querySelector('.core-progress'),null);
  assert.doesNotMatch(collect(root).map(node=>node.textContent).join('\n'),/EtherCAT-Kabel|Bahnvorlauf|\[object Object\]|running|holding/);
  api.update({controller:state.controller},{details:false});assert.equal(value(root,'Phase'),'Lauf');
  state.core.mode=999;state.core.program.phase=999;api.update(state);assert.equal(value(root,'Reglermodus'),'Reglermodus 999');assert.equal(value(root,'Phase'),'Phase 999');
});
const connection=(id,values={})=>({id,generation:3,ip:'192.0.2.10',user_agent:'Browser fixture',role:'operator',owns_control:false,
  ready:true,ui_version_mismatch:false,requested_ui_version:8,view:'none',last_heartbeat_age_ms:0,
  pending_state_seq:42,pending_state_age_ms:0,last_ack_seq:41,last_ack_age_ms:25,...values});
const connectionEntries=root=>collect(root).filter(node=>node.className.split(' ').includes('core-connection'));
const text=element=>collect(element).map(node=>node.textContent).join('\n');
test('CORE lists individual GUI connections, separates ownership from role and renders reported peer text without HTML',()=>{
  const {root,context}=pageHarness(source,'core-view'),api=context.window.PipNcCore,state=snapshot();
  state.core.connections=[connection(101,{owns_control:true,view:'core',user_agent:'<img src=x onerror=alert(1)>'}),
    connection(102,{role:'observer',requested_ui_version:7,ready:false,ui_version_mismatch:true,view:'none'})];
  const before=structuredClone(state);api.update(state);const entries=connectionEntries(root);
  assert.equal(entries.length,2);assert.match(text(entries[0]),/Verbindung 101 · Generation 3 · IP 192\.0\.2\.10/);
  assert.match(text(entries[1]),/Verbindung 102.*IP 192\.0\.2\.10/,'same-IP tabs remain separate connections');
  assert.match(text(entries[0]),/Rolle: Bedienfenster · Bedienhoheit: Ja/);assert.match(text(entries[1]),/Rolle: Nur Anzeige · Bedienhoheit: Nein/);
  assert.match(text(entries[0]),/GUI: bereit · angeforderte UI: 8 · Datensicht: CORE/);
  assert.match(text(entries[1]),/Version passt nicht · Seite neu laden · angeforderte UI: 7 · Datensicht: Basis/);
  assert.match(text(entries[0]),/Heartbeat-Alter: 0 ms · State \/ Alter: #42 · 0 ms · ACK \/ Alter: #41 · 25 ms/);
  assert.match(text(entries[0]),/Browser: <img src=x onerror=alert\(1\)>/);
  assert.ok(!collect(root).some(node=>['img','script','button'].includes(node.tagName)||Object.hasOwn(node,'innerHTML')));
  assert.deepEqual(state,before);
});
test('CORE retains stale connection rows only as decoration and removes closed rows or a freshly confirmed empty list',()=>{
  const {root,context}=pageHarness(source,'core-view'),api=context.window.PipNcCore,state=snapshot();
  state.core.connections=[connection(1),connection(2)];api.update(state);const first=connectionEntries(root)[0],second=connectionEntries(root)[1];
  api.update({core:{fresh:true,connections:[]}},{details:false,fresh:false});
  assert.deepEqual(connectionEntries(root),[first,second]);assert.equal(root.querySelector('.core-connections').classes.has('cat-stale'),true);
  assert.match(text(root.querySelector('.core-connections')),/Letzter Stand.*nicht aktuell/);
  api.update(state,{fresh:false});assert.deepEqual(connectionEntries(root),[first,second]);
  state.core.connections=[connection(2,{last_ack_age_ms:0})];api.update(state);
  assert.deepEqual(connectionEntries(root),[second]);assert.equal(root.querySelector('.core-connections').classes.has('cat-stale'),false);
  assert.match(text(second),/ACK \/ Alter: #41 · 0 ms/);assert.match(text(root.querySelector('.core-connections')),/1 PipNC-GUI-Verbindung\n/);
  state.core.connections=[];api.update(state);assert.equal(connectionEntries(root).length,0);assert.match(text(root),/0 PipNC-GUI-Verbindungen/);
  state.core.connections=null;api.update(state);assert.match(text(root),/Keine Verbindungsdaten verfügbar/);assert.doesNotMatch(text(root),/0 PipNC-GUI-Verbindungen/);
});
test('CORE keeps unknown peer and timing values unknown, while zero ages and explicit unowned roles remain factual',()=>{
  const {root,context}=pageHarness(source,'core-view'),api=context.window.PipNcCore,state=snapshot();
  state.core.connections=[connection(7,{ip:null,user_agent:'',role:'operator',owns_control:false,view:'none',
    last_heartbeat_age_ms:null,pending_state_seq:null,pending_state_age_ms:null,last_ack_seq:null,last_ack_age_ms:null}),
    connection(8,{view:'constructor',requested_ui_version:null,last_heartbeat_age_ms:-1,pending_state_seq:0,pending_state_age_ms:NaN,last_ack_age_ms:Infinity})];
  api.update(state);const entries=connectionEntries(root);
  assert.match(text(entries[0]),/IP —/);assert.match(text(entries[0]),/Browser: —/);
  assert.match(text(entries[0]),/Rolle: Bedienfenster · Bedienhoheit: Nein/);assert.match(text(entries[0]),/Datensicht: Basis/);
  assert.match(text(entries[0]),/Heartbeat-Alter: — · State \/ Alter: kein State offen · ACK \/ Alter: noch kein ACK/);
  assert.match(text(entries[1]),/angeforderte UI: — · Datensicht: —/);assert.match(text(entries[1]),/Heartbeat-Alter: — · State \/ Alter: — · — · ACK \/ Alter: #41 · —/);
  assert.doesNotMatch(text(root),/NaN|Infinity|Hostname|\[object Object\]|function Object/);
});
test('full transport close retains diagnostic geometry and clears checklist values until fresh data',()=>{
 const {root,context}=pageHarness(source,'core-view'),api=context.window.PipNcCore,state=snapshot();
 state.controller.core_status_bits=0x00;state.core.process_data_valid=true;
 api.update(state);
 const section=root.querySelector('.core-diagnostics'),tree=collect(section);
 for(const details of [false,true]){
   api.update(null,{fresh:false,details});assert.deepEqual(collect(section),tree);
   assert.equal(value(root,'Maschinenposition · aus Schrittzähler'),'-0.125 mm');
   assert.deepEqual(checklist(root).map(node=>node.textContent),['—','—','—','—']);
   assert.equal(section.attributes['aria-busy'],'true');
 }
 state.core.axes.X.position_mm=null;state.core.axes.X.referenced=false;api.update(state);
 assert.equal(value(root,'Maschinenposition · aus Schrittzähler'),'—');assert.equal(value(root,'Referenziert'),'Nein');
});
