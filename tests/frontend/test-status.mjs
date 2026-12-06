import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext,Script} from 'node:vm';
import {collect,pageHarness,snapshot} from './helpers/diagnostic-dom.mjs';
import {installStatusText} from './helpers/status-text.mjs';
const source=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');
new Script(source);
const context=createContext({});
installStatusText(context);
const receipts=context.window.PipNcCommitReceipt;
runInContext(source.slice(source.indexOf('function chooseStatus('),source.indexOf('function showError(')),context);
const state={mode:'live',can_control:true,hardware_connected:true,referenced:{X:false,Y:false,Z:false},capabilities:{},controller:{label:'ncUSB',diagnostics:{connected:true,state:'ready'}}};
const resolve=(changes={},local=[],fresh=true)=>JSON.parse(JSON.stringify(context.chooseStatus({state:{...state,...changes},fresh,local})));
let count=0;
function test(name,run){try{run();count++;}catch(error){error.message=name+': '+error.message;throw error;}}
test('offline USB masks the downstream reference warning',()=>{const list=resolve({hardware_connected:false});assert.equal(list[0].code,'usb');assert.ok(!list.some(x=>x.code==='reference'));});
test('without a current machine state the only message is the neutral connection notice',()=>{
  const list=resolve({},[{text:'Tempo begrenzt.',level:'warning'}],false);
  assert.deepEqual(list.map(item=>[item.text,item.level]),[['Verbinde …','info']]);
});
test('the pending boot event directs the operator to CORE',()=>{
  const controller={runtime:'esp32-p4',ui_version:12,diagnostics:{primary:{message:{id:6001,params:{}},severity:'warning',source:'core'}}};
  const [status]=resolve({controller});
  assert.equal(status.text,'Start quittieren');assert.equal(status.navigate,'core');
});
test('missing ownership masks reference without inventing another owner or an observer role',()=>{for(const control_available of [true,false]){const list=resolve({can_control:false,control_available});assert.equal(list[0].code,'owner');assert.equal(list[0].text,control_available?'Keine Bedienfreigabe · zum Bedienen schieben.':'Bedienfreigabe derzeit nicht verfügbar.');assert.ok(!list.some(x=>x.code==='reference'));}});
test('stored fault masks reference and retains its concrete cause',()=>{const list=resolve({controller:{label:'ncUSB',diagnostics:{connected:false,state:'fault',detail:'USB angehalten: Gerät nicht gefunden.'}}});assert.equal(list[0].level,'critical');assert.match(list[0].text,/Gerät nicht gefunden/);assert.ok(!list.some(x=>x.code==='reference'));});
test('missing machine release masks reference even with healthy USB',()=>{const list=resolve({capabilities:{recover:true},message:'Not-Halt prüfen.'});assert.equal(list[0].code,'release');assert.ok(!list.some(x=>x.code==='reference'));});
test('reference lists only missing axes once prerequisites are met',()=>{assert.match(resolve({referenced:{X:true,Y:false,Z:false}})[0].text,/Y, Z/);});
test('a running reference operation is not described as missing reference',()=>{assert.ok(!resolve({busy:true,operation:'home',message:'Referenz Z'}).some(x=>x.code==='reference'));});
test('the active reference phase takes priority over an old idle message',()=>{const list=resolve({busy:true,operation:'home',homing_phase:{axis:'Y',phase:'seek'},message:'Gestoppt.'});assert.equal(list[0].code,'home');assert.equal(list[0].text,'Referenziere Y · Schalter suchen');assert.ok(!list.some(x=>x.text==='Gestoppt.'));});
test('global faults beat local failures of equal severity',()=>{const list=resolve({hardware_connected:false},[{text:'Lokaler Fehler',level:'error'}]);assert.deepEqual(list.map(x=>x.scope),['global','local']);assert.equal(list[0].code,'usb');});
test('critical local failure may override an ordinary global error',()=>{const list=resolve({hardware_connected:false},[{text:'Kritischer lokaler Fehler',level:'critical'}]);assert.equal(list[0].scope,'local');assert.equal(list[1].code,'usb');});
test('critical global failure wins a severity tie',()=>{const list=resolve({controller:{diagnostics:{state:'fault',detail:'Störung'}}},[{text:'Kritisch lokal',level:'critical'}]);assert.equal(list[0].scope,'global');});
test('two distinct relevant notices remain available for concatenation',()=>{const list=resolve({hardware_connected:false},[{text:'Datei ungültig.',level:'error'}]);assert.equal(list.length,2);assert.ok(list.map(x=>x.text).join(' | ').includes(' | '));});
test('historical machine message does not take the second slot from useful feedback',()=>{const list=resolve({message:'Gestoppt · Bedienkontakt unterbrochen.'},[{text:'Tempo begrenzt.',level:'warning'}]);assert.deepEqual(list.map(x=>x.code),['reference','local']);});
test('identical errors are displayed once',()=>{const text='Anfrage fehlgeschlagen';assert.equal(resolve({},[{text,level:'error'},{text,level:'error'}]).filter(x=>x.text===text).length,1);});
test('no notices leak an HTML interpretation',()=>{assert.equal(resolve({},[{text:'<img src=x>',level:'critical'}])[0].text,'<img src=x>');});
let statusNow=0;
const nodes=new Map();const node=()=>{const classes=new Set();return {textContent:'',title:'',dataset:{},classes,setAttribute(name,value){this[name]=value;},
  append(child){child.parentElement=this;},prepend(child){this.append(child);},closest(){return context.$('drive-fields');},classList:{toggle(name,on){on?classes.add(name):classes.delete(name);}}};};
Object.assign(context,{state,motionNotice:null,limitSuppression:null,lastReportedLimit:null,performance:{now:()=>statusNow},statusError:null,activePage:'manual',touchStatus:null,programStatus:null,isFresh:()=>true,renderDiagnostics(){},$:id=>{if(!nodes.has(id))nodes.set(id,node());return nodes.get(id);}});
runInContext(source.slice(source.indexOf('function showError('),source.indexOf('function mountDiagnostics(')),context);
runInContext(source.slice(source.indexOf('function paintConnectionLabels('),source.indexOf('function paintState(')),context);
runInContext(source.slice(source.indexOf('$("reload-gui").onclick'),source.indexOf('$("stop").onclick')),context);
test('native homing names the current phase in amber without masking a fault',()=>{
  const controller={runtime:'esp32-p4',ui_version:12,diagnostics:{state:'busy',primary:{message:{id:9004},severity:'info',source:'runtime'}}};
  context.state={...state,can_control:false,busy:true,operation:'home',homing_phase:{axis:null,phase:25},controller};
  context.renderStatus();const message=nodes.get('message');
  assert.equal(message.textContent,'Referenziere · Schalter suchen');assert.equal(message.dataset.level,'active');assert.ok(!message.classes.has('error'));
  context.state.homing_phase=null;context.renderStatus();assert.equal(message.textContent,'Referenziere …');
  controller.diagnostics.primary={message:{id:1014},severity:'critical',source:'runtime'};
  context.renderStatus();assert.equal(message.textContent,'EtherCAT-Kabelverbindung fehlt.');assert.equal(message.dataset.level,'critical');
  context.state=state;
});
test('the activity color is cleared when a program pauses and returns when it resumes',()=>{
  const controller={runtime:'esp32-p4',ui_version:12,diagnostics:{state:'busy',primary:{message:{id:9004},severity:'info',source:'runtime'}}};
  context.state={...state,busy:true,operation:'program',controller,program:{run_id:'fixture',status:'running'}};
  const message=nodes.get('message');
  for(const [status,level] of [['running','active'],['pausing','active'],['paused','info'],['running','active']]){
    context.state.program.status=status;context.renderStatus();assert.equal(message.dataset.level,level);
  }
  context.state=state;
});
test('one native step selects the status text and a fault replaces stale activity',()=>{
  const primary={message:{id:9004},severity:'info',source:'runtime'};
  const controller={runtime:'esp32-p4',ui_version:12,diagnostics:{state:'busy',primary}};
  context.state={...state,operation:'home',busy:true,controller,program:{run_id:'fixture',status:'running',progress_percent:42}};
  const message=nodes.get('message');
  for(const [step,axis,text] of [[25,'Z','Referenziere Z · Schalter suchen'],[22,'Y','Referenziere Y · Freifahren'],
    [26,'X','Referenziere X · Schalter abbremsen'],[29,'X','Tippe X'],[30,'Y','Bremse Y'],[31,'Z','Fahrgrenze Z erreicht']]){
    Object.assign(primary,{step,axis});context.renderStatus();assert.equal(message.textContent,text);assert.equal(message.dataset.level,'active');
  }
  delete primary.axis;context.state.operation='program';primary.step=14;
  context.renderStatus();assert.equal(message.textContent,'G-Code pausiert · 42 %');assert.equal(message.dataset.level,'info');
  Object.assign(primary,{step:8,severity:'critical',message:{id:1014}});
  context.renderStatus();assert.equal(message.textContent,'EtherCAT-Kabelverbindung fehlt.');assert.equal(message.dataset.level,'critical');
  context.state=state;
});
test('the native manual step names every active axis during parallel jog',()=>{
  const primary={step:29,severity:'info',source:'runtime'};
  const controller={runtime:'esp32-p4',ui_version:12,diagnostics:{state:'busy',primary}};
  assert.equal(resolve({controller,jog_mask:7})[0].text,'Tippe X, Y, Z');
  primary.step=30;
  assert.equal(resolve({controller,jog_mask:3})[0].text,'Bremse X, Y');
});
test('an OTA reports firmware activity instead of a machine job',()=>{
  const controller={runtime:'esp32-p4',ui_version:12,runtime_mode:5,diagnostics:{state:'busy',primary:{message:{id:9004},severity:'info',source:'runtime'}}};
  const [status]=resolve({controller,busy:true});
  assert.equal(status.text,'Firmware wird aktualisiert …');assert.equal(status.level,'active');
});
test('one connection state updates the badge and message together immediately',()=>{
  const previous=context.state,previousFresh=context.isFresh;
  let fresh=false;
  context.isFresh=()=>fresh;
  const cable={id:1014,params:{}};
  context.state={...state,program:{run_id:'old',status:'running'},controller:{runtime:'esp32-p4',ui_version:12,
    diagnostics:{primary:{message:cable,severity:'critical',source:'runtime'}}}};
  context.renderStatus();
  const message=nodes.get('message');
  assert.equal(message.textContent,'Verbinde …');
  assert.equal(message.dataset.level,'info');assert.ok(!message.classes.has('error'));
  assert.equal(nodes.get('mode').textContent,'Offline');
  context.state=null;context.renderStatus();
  assert.equal(message.textContent,'Verbinde …');
  context.state={...state,controller:{runtime:'esp32-p4',ui_version:12,
    diagnostics:{primary:{message:cable,severity:'critical',source:'runtime'}}}};
  fresh=true;context.renderStatus();
  assert.equal(nodes.get('mode').textContent,'Online');
  assert.equal(message.textContent,'EtherCAT-Kabelverbindung fehlt.');
  assert.equal(message.dataset.level,'critical');assert.ok(message.classes.has('error'));
  context.state.controller.diagnostics.primary={message:null,severity:'ready',source:'none'};
  context.renderStatus();assert.equal(message.textContent,'Kein Ablauf aktiv');
  fresh=false;context.renderStatus();
  assert.equal(nodes.get('mode').textContent,'Offline');assert.equal(message.textContent,'Verbinde …');
  context.state=previous;context.isFresh=previousFresh;
});
test('only a stale GUI shows the reload button, and clicking it reloads the document',()=>{
  const previousFresh=context.isFresh;
  let reloads=0;
  context.location={reload(){reloads++;}};
  context.uiReloadRequired=false;
  for(const fresh of [true,false]){
    context.isFresh=()=>fresh;context.renderStatus();
    assert.equal(nodes.get('reload-gui').hidden,true);
  }
  const button=nodes.get('reload-gui');
  button.onclick();assert.equal(reloads,0);
  context.uiReloadRequired=true;
  context.renderStatus();
  const message=nodes.get('message');
  assert.equal(nodes.get('mode').textContent,'Veraltet');
  assert.equal(nodes.get('mode').dataset.connection,'stale');
  assert.equal(message.textContent,'GUI veraltet · Seite neu laden');
  assert.equal(message.dataset.level,'error');assert.ok(message.classes.has('error'));
  assert.equal(message.role,'status');assert.equal(message.onclick,null);
  assert.equal(button.hidden,false);
  assert.equal(reloads,0);
  button.onclick();assert.equal(reloads,1);
  delete context.uiReloadRequired;delete context.location;context.isFresh=previousFresh;context.renderStatus();
});
test('request errors survive state renders and expire',()=>{context.showError('Verbindungstest fehlgeschlagen.');for(let i=0;i<100;i++)context.renderStatus();assert.match(nodes.get('message').textContent,/Verbindungstest fehlgeschlagen/);statusNow+=5001;context.renderStatus();assert.doesNotMatch(nodes.get('message').textContent,/Verbindungstest fehlgeschlagen/);});
test('reference prerequisites are scoped to motion pages and do not appear in CAT or other editors',()=>{context.statusError=null;for(const page of ['manual','touch','gcode','memory','programs','settings','diagnostic','core','tools','help']){context.activePage=page;context.renderStatus();assert.equal(nodes.get('message').textContent.includes('Referenz fehlt'),['manual','touch','gcode','memory'].includes(page));}});
test('limit toast is red, identifies exact bound, and expires after four seconds',()=>{context.state={...state,referenced:{X:true,Y:true,Z:true}};statusNow=0;context.recordMotionLimit({axis:'X',direction:1,boundary:400,kind:'native'},true);assert.match(nodes.get('message').textContent,/X.*400 mm erreicht/);assert.ok(nodes.get('message').classes.has('motion-limit'));statusNow=4001;context.renderStatus();assert.ok(!nodes.get('message').classes.has('motion-limit'));});
test('reverse immediately clears a limit toast and ignores an in-flight old report',()=>{statusNow=5000;context.recordMotionLimit({axis:'Z',direction:-1,boundary:23.5,kind:'test'},true);context.motionIntent({axis:'Z',direction:1});assert.equal(context.motionNotice,null);context.recordMotionLimit({axis:'Z',direction:-1,boundary:23.5,kind:'test'});assert.equal(context.motionNotice,null);assert.ok(!nodes.get('message').classes.has('motion-limit'));});
test('repeating the same limit frame does not reset the display timeout',()=>{
  const limit={axis:'Y',direction:1,boundary:23.5,kind:'native'};
  statusNow=6000;context.recordMotionLimit(limit);assert.equal(context.motionNotice.expires,10000);
  statusNow=10001;context.recordMotionLimit(limit);context.renderStatus();assert.ok(!nodes.get('message').classes.has('motion-limit'));
  context.recordMotionLimit(null);context.recordMotionLimit(limit);assert.equal(context.motionNotice.expires,14001);
  context.motionNotice=null;context.lastReportedLimit=null;
});
test('a rejected jog or finite move at a software limit times out without hiding genuine faults',()=>{
  Object.assign(context,{socket:{},queries:new Map(),pending:new Map(),activeJogs:new Map()});
  runInContext(source.slice(source.indexOf('function acceptedWriteReceipt('),source.indexOf('function failRequestTransport(')),context);
  context.state={...state,referenced:{X:true,Y:true,Z:true}};
  for(const id of [20043,20047]){
    context.receiveReply({type:'error',message:{id,params:{axis:0}}},context.socket);
    const message=nodes.get('message');assert.match(message.textContent,/Fahrgrenzen/);assert.equal(message.dataset.level,'warning');
    statusNow+=4001;context.renderStatus();assert.equal(message.textContent,'Kein Ablauf aktiv');
  }
  context.receiveReply({type:'error',message:{id:2059}},context.socket);
  statusNow+=4001;context.renderStatus();assert.match(nodes.get('message').textContent,/Fahrgrenze wird nicht eingehalten/);
  context.statusError=null;
});
test('a rejected touch input clears on a later manual ACK or times out',()=>{
  Object.assign(context,{activePage:'touch',statusError:null,httpCommands:new Map(),
    state:{...state,referenced:{X:true,Y:true,Z:true}}});
  const reply=(id,type,manualInput=true)=>{
    context.pending.set(id,{at:statusNow,manualInput});
    context.receiveReply({id,type,...(type==='error'?{message:{id:20040}}:{})},context.socket);
  };
  reply(3,'error');
  const message=nodes.get('message');
  assert.match(message.textContent,/Tippbefehl abgelehnt/);
  assert.equal(message.dataset.level,'warning');
  reply(2,'ack');assert.match(message.textContent,/Tippbefehl abgelehnt/);
  reply(4,'ack',false);assert.match(message.textContent,/Tippbefehl abgelehnt/);
  reply(5,'ack');assert.equal(message.textContent,'Kein Ablauf aktiv');
  reply(6,'error');
  statusNow+=4000;context.renderStatus();
  assert.equal(message.textContent,'Kein Ablauf aktiv');
  context.statusError=null;context.activePage='manual';
});
test('critical system storage error is visible even with Simulator selected',()=>{const list=resolve({mode:'simulation',system:{storage:{level:'critical',message:'Systemspeicher voll'}}});assert.equal(list[0].code,'storage');assert.equal(list[0].level,'critical');});
test('an unused errored drive does not label the whole EtherCAT adapter locked',()=>{const list=resolve({capabilities:{manual_unreferenced:true},controller:{id:'ethercat',label:'EtherCAT',diagnostics:{connected:true,state:'ready'}},ethercat:{fresh:true,slaves:[{status:1},{status:32781}]}});assert.ok(!list.some(x=>['fault','usb'].includes(x.code)));assert.match(list[0].text,/ohne Referenz/);});
test('pending EtherCAT acknowledgement shows progress instead of the previous fault',()=>{const result=resolve({operation:'recover',busy:true,message:'Antriebsfehler werden quittiert.',capabilities:{recover:true},controller:{id:'ethercat',diagnostics:{connected:true,state:'fault',fault_event:{kind:'motion',message:'Z · 0x000D'}}}});assert.equal(result[0].code,'recover');assert.match(result[0].text,/werden quittiert/);});
test('terminal warning survives a healthy OP connection and is never green-ready',()=>{const r=resolve({controller:{id:'ethercat',label:'EtherCAT',diagnostics:{connected:true,state:'warning',detail:'Z · Klemmenwarnung (Status 0x0005).'}}});assert.equal(r[0].code,'drive-warning');assert.equal(r[0].level,'warning');assert.match(r[0].text,/0x0005/);});
test('EtherCAT offline header shows one concise connection cause without protocol prefixes or repetition',()=>{
  const text='Keine aktuellen EtherCAT-Prozessdaten.';
  const list=resolve({hardware_connected:false,can_control:false,message:text,controller:{id:'ethercat',label:'EtherCAT',diagnostics:{connected:false,state:'offline',detail:text}}});
  assert.deepEqual(list.map(item=>[item.text,item.code,item.level]),[['Keine Verbindung zur Maschine','usb','error']]);
  for(const detail of ['WKC 0 statt 12.','EtherCAT · WKC 0 statt 12.']){
    const r=resolve({hardware_connected:false,controller:{id:'ethercat',label:'EtherCAT',diagnostics:{connected:false,state:'offline',detail}}});
    assert.equal(r[0].text,'WKC 0 statt 12.');assert.equal(r[0].level,'error');assert.ok(!r.some(item=>item.code==='reference'));
  }
});
test('a fresh intentionally stopped P4 is not a lost connection or a fabricated fault, regardless of maintenance ownership',()=>{
  for(const can_control of [false,true]){
    const changes={hardware_connected:false,can_control,control_available:!can_control,message:'',referenced:{X:false,Y:false,Z:false},capabilities:{recover:false},
      controller:{id:'ethercat',runtime:'esp32-p4',runtime_mode:0,motion_ready:false,diagnostics:{connected:false,state:'stopped',detail:''}}};
    const list=resolve(changes);assert.ok(!list.some(item=>['usb','fault','reference','server'].includes(item.code)));assert.ok(list.every(item=>item.rank<3));
    assert.equal(list.some(item=>item.code==='owner'),!can_control);assert.ok(!JSON.stringify(list).includes('Verbindung zur Maschine'));
    const stale=resolve(changes,[],false);assert.equal(stale[0].text,'Verbinde …');
  }
});
test('P4 busy diagnostics show the actual transition instead of mistaking temporarily absent PDOs for a connection failure',()=>{
  for(const [runtime_mode,label] of [[1,'Startet …'],[8,'Übernehmen …'],[10,'Prüfen …']]){
    const list=resolve({hardware_connected:false,can_control:false,busy:true,message:'Keine aktuellen EtherCAT-Prozessdaten.',
      controller:{id:'ethercat',runtime:'esp32-p4',runtime_mode,motion_ready:false,diagnostics:{connected:false,state:'busy',detail:'Keine aktuellen EtherCAT-Prozessdaten.'}}});
    assert.deepEqual(list.map(item=>[item.code,item.text,item.level]),[['busy',label,'active']]);
  }
});
test('P4 faults retain exact native causes, while generic missing PDO text remains a bus diagnostic',()=>{
  for(const [detail,expected] of [['WKC 8 statt 12.','WKC 8 statt 12.'],['Z · Schleppabstand 2.3 mm.','Z · Schleppabstand 2.3 mm.'],['Keine aktuellen EtherCAT-Prozessdaten.','Keine aktuellen Busdaten.']]){
    const list=resolve({hardware_connected:false,controller:{id:'ethercat',runtime:'esp32-p4',runtime_mode:3,motion_ready:false,diagnostics:{connected:false,state:'fault',detail}}});
    assert.equal(list[0].text,expected);assert.equal(list[0].level,'critical');assert.equal(list[0].code,'fault');assert.ok(!JSON.stringify(list).includes('Verbindung zur Maschine'));
  }
});
test('UI12 physical-link message IDs render once without changing descriptors, while legacy strings stay separate',()=>{
  for(const id of [1004,1014,1015,1028]){
    const detail={id,params:{}},controller={id:'ethercat',runtime:'esp32-p4',ui_version:12,runtime_mode:3,motion_ready:false,diagnostics:{connected:false,state:'fault',detail,primary:{message:detail,severity:'critical',source:'ethercat'}}};
    const before=structuredClone(controller),list=resolve({hardware_connected:false,message:detail,controller});
    assert.equal(list[0].text,'EtherCAT-Kabelverbindung fehlt.');assert.equal(list[0].level,'critical');assert.equal(list[0].code,'machine-primary');assert.equal(list.length,1);assert.deepEqual(controller,before);
  }
  const raw='Ethernet PHY negotiation status unknown';assert.equal(resolve({controller:{id:'ethercat',runtime:'esp32-p4',diagnostics:{state:'fault',detail:raw}}})[0].text,raw);
});
test('REF is requested only after native motion readiness is confirmed on a motion page',()=>{
  for(const motion_ready of [false,true]){
    const list=resolve({controller:{id:'ethercat',runtime:'esp32-p4',motion_ready,diagnostics:{connected:true,state:'ready'}}});
    assert.equal(list.some(item=>item.code==='reference'),motion_ready);
  }
});
test('concise EtherCAT fault and warning text retains exact safety reasons and severity ordering',()=>{
  const fault='Z · Schleppabstand überschritten (0x800D).';
  const list=resolve({controller:{id:'ethercat',label:'EtherCAT',diagnostics:{connected:true,state:'fault',fault_event:{kind:'motion',message:fault}}}},[{text:'Dateifehler',level:'critical'}]);
  assert.deepEqual(list.map(item=>[item.text,item.scope,item.level]),[[fault,'global','critical'],['Dateifehler','local','critical']]);
  const detail='CPU1-Motionprüfung noch nicht bestätigt.';
  const warning=resolve({message:detail,controller:{id:'ethercat',label:'EtherCAT',diagnostics:{connected:true,state:'warning',detail}}});
  assert.equal(warning[0].text,detail);assert.equal(warning[0].level,'warning');assert.equal(warning[0].code,'drive-warning');
  assert.equal(warning.length,1);assert.ok(!warning.some(item=>item.code==='reference'));
});
test('external program stays globally visible on every page without hiding ownership or safety notices',()=>{
  context.state={...state,can_control:false,program:{run_id:'foreign',status:'running',source_line:123,remaining_seconds:61}};
  for(const page of ['manual','touch','gcode','programs','settings','diagnostic']){context.activePage=page;context.renderStatus();assert.match(nodes.get('message').textContent,/G-Code läuft · Zeile 123 · Rest ca. 2 min/);assert.match(nodes.get('message').textContent,/Bedienfreigabe/);}
  context.state.controller={diagnostics:{state:'fault',detail:'Gespeicherter Fehler'}};context.renderStatus();assert.match(nodes.get('message').textContent,/Gespeicherter Fehler/);assert.match(nodes.get('message').textContent,/G-Code läuft/);
});
test('a rejected start does not change the machine status on any page',()=>{
  const primary={message:null,severity:'ready',source:'none'};
  const controller={runtime:'esp32-p4',ui_version:12,diagnostics:{primary}};
  const program={run_id:'p4-12',native_phase:32,status:'aborted',message:{id:4008,params:{axis:2,sequence:2}}};
  const message=nodes.get('message');
  context.state={...state,controller,program};
  for(const page of ['manual','gcode','programs','touch','core']){
    context.activePage=page;context.renderStatus();
    assert.equal(message.textContent,'Kein Ablauf aktiv');assert.equal(message.dataset.level,'info');
  }
  primary.message={id:1014};primary.severity='critical';context.renderStatus();
  assert.equal(message.textContent,'EtherCAT-Kabelverbindung fehlt.');
  assert.equal(message.dataset.level,'critical');
  context.state=state;context.activePage='manual';
});
test('the MAN rejection expires locally and never colors the running program banner',()=>{
  const previousWindow=context.window;
  const controller={runtime:'esp32-p4',ui_version:12,diagnostics:{state:'ready',primary:{message:null,severity:'ready',source:'none'}}};
  context.state={...state,controller};context.activePage='manual';
  context.window={PipNcCommitReceipt:receipts,PipNcTools:{hasChanges:()=>true}};
  Object.assign(context,{socket:{},pending:new Map([[62,{at:statusNow,page:'manual',manualInput:true,jogToken:'old-contact'}]]),activeJogs:new Map(),httpCommands:new Map(),controls(){}});
  context.receiveReply({type:'error',id:62,message:{id:20042}},context.socket);
  const feedback=nodes.get('action-feedback'),message=nodes.get('message');
  assert.match(feedback.textContent,/Richtung oder Achsgeschwindigkeit/);
  assert.equal(feedback.parentElement,nodes.get('drive-fields'));
  assert.equal(message.textContent,'Kein Ablauf aktiv');
  receipts.record({committed:true,cleanup_required:false},'program:kreis.nc');
  controller.diagnostics={state:'busy',primary:{message:{id:9004},severity:'info',source:'runtime'}};
  Object.assign(context.state,{operation:'program',busy:true,program:{run_id:'p4-14',status:'running',source_line:46}});
  context.activePage='gcode';context.renderStatus();
  assert.equal(feedback.hidden,true);
  assert.equal(message.textContent,'G-Code läuft · Zeile 46');
  assert.equal(message.dataset.level,'active');assert.ok(!message.classes.has('error'));
  statusNow+=4001;context.activePage='manual';context.renderStatus();
  assert.equal(feedback.hidden,true);
  controller.diagnostics.primary={message:{id:1014},severity:'critical',source:'ethercat',step:8};context.renderStatus();
  assert.equal(message.textContent,'EtherCAT-Kabelverbindung fehlt.');assert.equal(message.dataset.level,'critical');
  context.window=previousWindow;context.statusError=null;context.state=state;
});
test('global status follows pause, completion and abort',()=>{
  const p={run_id:'foreign',status:'pausing'};
  assert.match(context.programRunStatus({program:p}),/wird pausiert/);
  for(const [status,label] of [['paused','pausiert'],['waiting_tool','Werkzeugwechsel'],['completed','fertig'],['aborted','abgebrochen'],['error','Fehler']])assert.match(context.programRunStatus({program:{...p,status}}),new RegExp(label));
  assert.equal(context.programRunStatus({program:{status:'running'}}),'');
});
test('loading is called preparation and malformed remaining time is never displayed as a valid estimate',()=>{
  assert.match(context.programRunStatus({program:{run_id:'run',status:'running',native_phase:'loading',remaining_seconds:NaN}}),/^G-Code wird vorbereitet$/);
});
test('unsaved tools use the existing status line on every page behind faults but ahead of owner info',()=>{
  let changed=true;context.window={PipNcTools:{hasChanges:()=>changed}};
  context.state={...state,controller:{id:'ethercat',diagnostics:{state:'fault',detail:'Antriebsfehler'}},program:{run_id:'running',status:'running'}};
  for(const page of ['manual','programs','gcode','settings','help','tools']){context.activePage=page;context.renderStatus();assert.equal(nodes.get('message').textContent,'Antriebsfehler | TOOL nicht gespeichert | G-Code läuft');assert.equal(nodes.get('message').classes.has('unsaved-warning'),true);assert.equal(nodes.get('message').classes.has('tools-link'),page!=='tools');assert.match(nodes.get('message').textContent,/läuft/);}
  context.state={...state,can_control:false};context.renderStatus();assert.match(nodes.get('message').textContent,/^TOOL nicht gespeichert \| Bedienfreigabe/);
  context.activePage='manual';changed=false;context.renderStatus();assert.ok(!nodes.get('message').textContent.includes('TOOL nicht gespeichert'));assert.equal(nodes.get('message').classes.has('unsaved-warning'),false);
  const html=readFileSync(new URL('../../src/frontend/panel.html',import.meta.url),'utf8'),css=readFileSync(new URL('../../src/frontend/pages.css',import.meta.url),'utf8');
  assert.doesNotMatch(source+html+css,/tools-unsaved-global/);assert.doesNotMatch(css,/\.unsaved-warning::before/);assert.match(css,/\.unsaved-warning:not\(#message\)::before/);
  assert.doesNotMatch(nodes.get('message').textContent,/[⚠△▲]/);
  delete context.window;
});
test('the existing status line can navigate to TOOL only when its tool warning is visible',()=>{
  const views=[];context.window={PipNcTools:{hasChanges:()=>true}};context.setView=page=>{views.push(page);context.activePage=page;context.renderStatus();};
  context.state={...state,referenced:{X:true,Y:true,Z:true}};context.activePage='manual';context.renderStatus();assert.equal(nodes.get('message').textContent,'TOOL nicht gespeichert');assert.equal(nodes.get('message').role,'button');assert.equal(nodes.get('message').tabIndex,0);
  let prevented=false;nodes.get('message').onkeydown({key:'Enter',preventDefault(){prevented=true;}});
  assert.deepEqual(views,['tools']);assert.equal(prevented,true);assert.equal(nodes.get('message').textContent,'TOOL nicht gespeichert');assert.equal(nodes.get('message').role,'status');assert.equal(nodes.get('message').onclick,null);assert.equal(nodes.get('message').onkeydown,null);
  context.activePage='manual';context.renderStatus();nodes.get('message').onclick();assert.deepEqual(views,['tools','tools']);delete context.window;
});
test('a native CORE STOP message navigates to CORE without inventing STOP from pending events or weakening faults',()=>{
  const views=[];context.window={PipNcTools:{hasChanges:()=>true}};context.setView=page=>views.push(page);context.activePage='manual';
  const controller={id:'ethercat',runtime:'esp32-p4',core_state:'STOP',events_pending:true,motion_ready:false,diagnostics:{connected:true,state:'ready'}};
  context.state={...state,controller};context.renderStatus();assert.equal(nodes.get('message').textContent,'CORE STOP · Meldungen | TOOL nicht gespeichert');assert.equal(nodes.get('message').classes.has('unsaved-warning'),true);
  nodes.get('message').onclick();assert.deepEqual(views,['core']);
  context.state.controller={...controller,diagnostics:{connected:true,state:'fault',detail:'WKC 8 statt 12.'}};context.renderStatus();assert.equal(nodes.get('message').textContent,'WKC 8 statt 12. | CORE STOP · Meldungen');
  context.state.controller={...controller,core_state:'RUN'};context.renderStatus();assert.ok(!nodes.get('message').textContent.includes('CORE STOP'));
  context.state.controller={...controller,events_pending:false};context.renderStatus();assert.ok(!nodes.get('message').textContent.includes('CORE STOP'));delete context.window;
});
test('the global status line is the only rendered physical-link cause, while CORE shows the condition checklist',()=>{
  const raw={id:1014,params:{}},view=snapshot();view.controller.ui_version=12;
  Object.assign(view,{can_control:true,hardware_connected:false,message:raw});Object.assign(view.controller,{core_state:'STOP',events_pending:true,motion_ready:false,diagnostics:{state:'fault',connected:false,detail:raw,primary:{message:raw,severity:'critical',source:'runtime'}}});
  view.core.error=raw;view.core.runtime_error=raw;view.core.events=[{id:42,kind:'bus',code:2,cause:raw,pending:true,requires_ack:true,can_ack:false}];
  context.state={...state,...view};context.activePage='core';context.renderStatus();
  const message=nodes.get('message');
  assert.equal(message.textContent,'EtherCAT-Kabelverbindung fehlt.');
  assert.equal(message.dataset.level,'critical');assert.ok(message.classes.has('error'));
  const coreSource=readFileSync(new URL('../../src/frontend/pages/core/page.js',import.meta.url),'utf8'),{root,context:core}=pageHarness(coreSource,'core-view');core.window.PipNcCore.update(view);
  const visible=[nodes.get('message').textContent,...collect(root).map(node=>node.textContent)].join('\n');
  assert.equal(visible.split('EtherCAT-Kabelverbindung fehlt.').length-1,1);assert.ok(!visible.includes('[object Object]'));assert.equal(root.querySelector('.core-event-ack'),null);assert.ok(root.querySelector('.core-conditions'));
});
test('fixed EtherCAT removes the generic NC diagnosis block and never rebuilds it on CAT',()=>{
  let removed=0,block={remove(){removed++;block=null;}};const snapshot={controller:{id:'ethercat',runtime:'esp32-p4'},referenced:{X:false,Y:false,Z:false}};
  const c=createContext({state:snapshot,diagnosticsKey:null,usbResetSlider:{cancel(){}},$:id=>id==='adapter-diagnostics'?block:null,document:{createElement(){throw Error('The fixed CAT view must not mount generic NC UI');}}});
  runInContext(source.slice(source.indexOf('function mountDiagnostics('),source.indexOf('function updateProgramStatus(')),c);
  c.mountDiagnostics();c.renderDiagnostics();c.mountDiagnostics();assert.equal(removed,1);assert.equal(block,null);assert.deepEqual(snapshot,{controller:{id:'ethercat',runtime:'esp32-p4'},referenced:{X:false,Y:false,Z:false}});
  block={};c.state={controller:{id:'ncusb',diagnostics:{state:'ready'}}};c.isFresh=()=>true;
  c.statusError=null;c.diagnosticsKey=JSON.stringify(['ncusb',c.state.controller.diagnostics,undefined,undefined,undefined,null,true]);
  c.mountDiagnostics();c.renderDiagnostics();assert.ok(block);assert.equal(removed,1,'legacy USB diagnostics remain available');
});
test('global status distinguishes M0 and G4, including a paused dwell timer',()=>{
  for(const [status,wait_reason,label] of [['paused','m0','wartet bei M0'],['running','dwell','Verweilzeit G4'],['paused','dwell','Verweilzeit pausiert']]){
    const text=context.programRunStatus({program:{run_id:'run',status,wait_reason,remaining_seconds:2}});
    assert.ok(text.includes(label));assert.equal(text.includes('Bedienpause'),wait_reason==='m0');
  }
});
test('pending override is visible globally without presenting the old forecast as current',()=>{
  const text=context.programRunStatus({program:{run_id:'run',status:'paused',override_preparing:true,override_requested_percent:25,remaining_seconds:100}});
  assert.match(text,/Tempo 25 % wird bestätigt/);assert.ok(!text.includes('Rest ca.'));
});
test('the existing status line opens CODE for an active run and describes idle without a second row',()=>{
  const views=[];context.setView=page=>views.push(page);
  context.activePage='manual';context.state={...state,program:{run_id:'run',status:'running'}};
  context.renderStatus();nodes.get('message').onclick();assert.deepEqual(views,['gcode']);
  context.activePage='gcode';context.state={...state,referenced:{X:true,Y:true,Z:true}};
  context.renderStatus();assert.equal(nodes.get('message').textContent,'Kein Ablauf aktiv');
  assert.equal(nodes.get('message').dataset.level,'info');assert.ok(!nodes.get('message').classes.has('error'));
});
test('UI12 canonical primary is the only native diagnosis despite contradictory raw fields or absent reference',()=>{
  const primary={message:null,severity:'ready',source:'none'};
  const native={...state,hardware_connected:false,can_control:false,control_available:false,busy:true,operation:'recover',message:{id:1014,params:{}},controller:{runtime:'esp32-p4',ui_version:12,id:'ethercat',core_state:'STOP',events_pending:true,diagnostics:{state:'fault',detail:{id:1002,params:{}},primary}}};
  const before=structuredClone(native);assert.equal(context.chooseStatus({state:native,fresh:true}).length,0);assert.deepEqual(native,before);
  for(const [source,navigate] of [['core','core'],['config','settings'],['reference','manual'],['ethercat',null]]){
    primary.message={id:1014,params:{}};primary.severity='critical';primary.source=source;
    const list=context.chooseStatus({state:native,fresh:true});assert.equal(list.length,1);assert.equal(list[0].text,'EtherCAT-Kabelverbindung fehlt.');assert.equal(list[0].navigate,navigate);
  }
  delete native.controller.diagnostics.primary;assert.equal(context.chooseStatus({state:native,fresh:true})[0].text,'Maschinenstatus nicht verfügbar.');
});
test('clean writes stay quiet and resource-specific cleanup warnings stay local on native controllers',()=>{
  const record=receipts,render=context.renderStatus;let paints=0;context.renderStatus=()=>paints++;
  assert.equal(record.record({committed:false,cleanup_required:true},'tools'),false);assert.equal(record.notice(),null);
  record.record({committed:true,cleanup_required:true,message:{id:9010,params:{}}},'tools');assert.equal(record.notice().code,'storage-cleanup');assert.match(record.notice().text,/Gespeichert.*Bereinigung erforderlich/);
  record.record({committed:true,cleanup_required:false,message:null},'program:a.nc');assert.equal(record.notice().code,'storage-cleanup','another clean resource cannot erase an outstanding cleanup fact');
  assert.equal(record.notice(['program']),null);assert.equal(record.notice(['tools']).code,'storage-cleanup');
  const native={controller:{runtime:'esp32-p4',ui_version:12,diagnostics:{primary:{message:{id:1014,params:{}},severity:'critical',source:'ethercat'}}}};
  const list=context.chooseStatus({state:native,fresh:true,receipt:record.notice()});assert.equal(list.length,1);assert.equal(list[0].code,'machine-primary');
  record.record({committed:true,cleanup_required:false,message:null},'tools');assert.equal(record.notice(),null);assert.equal(paints,3);
  record.record({committed:true,cleanup_required:false,message:null},'program:a.nc');assert.equal(record.notice(),null);
  context.renderStatus=render;
});
console.log(`${count} global/local status precedence tests passed.`);
