// Actual UI functions, isolated DOM/request fakes; no server or machine.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext,Script} from 'node:vm';
import {installStatusText} from './helpers/status-text.mjs';
const panel=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');
const source=readFileSync(new URL('../../src/frontend/pages/programs/page.js',import.meta.url),'utf8');
new Script(source);
let count=0;
async function test(name,run){try{await run();count++;}catch(error){error.message=name+': '+error.message;throw error;}}
const preview={source:'G1 X10 F100',preview:{document_key:'frozen-key'},tool:{number:1}};
const program={run_id:'external-run',document_key:'frozen-key',status:'running',source_line:12,override_percent:100};
function fixture({matches=false,readOnly=true,status='running'}={}){
  const nodes=new Map(),requests=[],renders=[];
  const node=id=>{if(!nodes.has(id))nodes.set(id,{value:id==='gcode-source'?'(My unchanged draft)':'100',textContent:'',hidden:false,disabled:false,checked:false,parentElement:{hidden:false},options:[{value:'100'}],setAttribute(){},setSelectionRange(){},add(value){this.options.push(value);}});return nodes.get(id);};
  let resolve,reject;
  const pending=new Promise((done,fail)=>{resolve=done;reject=fail;});
  const c=createContext({window:{},document:{activeElement:null},Option:function(text,value){return {text,value};}});
  installStatusText(c);
  runInContext(source.slice(0,source.indexOf('// Geometry stays independent')),c);
  Object.assign(c,{programModel:c.window.PipNcProgramModel,byId:node,execution:{...program,status},executionOnline:true,executionDisplayFresh:true,executionLimitsReady:true,executionMotionReady:true,executionMotionLocked:false,executionSupported:true,executionBusy:false,executionFeedback:'',executionFollow:true,
    programCanStart:false,programReadOnly:readOnly,controllerSwitching:false,controllerLabel:'EtherCAT',currentPage:'gcode',manualBusy:false,codeBusy:false,detailBusy:false,cycleBusy:false,documentCentres:null,executionP4:false,executionPermissions:null,executionSessionOwned:false,controllerProgramReason:null,
    compiled:matches?preview:null,compilation:1,executionOperation:1,executionConnection:1,executionTempoPending:null,pendingStartRun:null,executionOwnerRun:null,demoPending:true,fileImportOperation:0,codeOrigin:'Entwurf',documentToolContext:{},documentToolContextExact:false,
    codeRevalidationPending:false,codeCompileOperation:0,programDetailsReady:true,executionRetainDisplay:false,executionPositionInvalid:false,executionDetailIdentity:'',executionViews:{},
    executionMatches:()=>matches,executionOwns:()=>false,executionLocksCode:()=>matches&&c.window.PipNcProgramModel.active(c.execution.status),onStatus(notice){c.lastStatus=notice;},
    previewToolContext:()=>({}),clientToken:()=>'observer-token',sessionValue(){},request:(action,data)=>{requests.push({action,data});return pending;},acceptProgram:p=>{c.execution=p;},
    highlightSource(){},updateCodeIdentity(){},renderProgramPoint(){},renderPreview:(...args)=>renders.push(args),message(){},renderProgram(){},lineEditorControls(){},cancelBrowserPreview(){},queueBrowserPreview(){}});
  runInContext(source.match(/  const machineText=.*;\n/)[0],c);
  runInContext(source.slice(source.indexOf('  function patchText('),source.indexOf('  function acceptProgram(')),c);
  runInContext(source.slice(source.indexOf('  async function loadProgram('),source.indexOf('  function renderProgram(')),c);
  runInContext(source.slice(source.indexOf('  async function startProgram('),source.indexOf('  async function controlProgram(')),c);
  runInContext(source.slice(source.indexOf('  async function controlProgram('),source.indexOf('  async function park(')),c);
  runInContext(source.slice(source.indexOf('  async function park('),source.indexOf('  async function loadProgram(')),c);
  runInContext(panel.slice(panel.indexOf('function programRunStatus('),panel.indexOf('function renderStatus(')),c);
  const statusText=()=>c.programRunStatus({program:c.execution},c.lastStatus?.submittedTempo);
  return {c,node,statusText,requests,renders,fail:reject,reply:(changes={})=>resolve({program:{...program},preview_result:structuredClone(preview),can_control:false,...changes})};
}
function installStateUpdates(f){
  Object.assign(f.c,{executionReadNeeded:false,executionReadPending:false,executionRevision:-1,executionSourceLine:0,
    controllerEpoch:'epoch-before',followedLine:0,generation:0,programToolNumber:null,toolRevision:null,toolSelectionTouched:false,
    detailOperation:0,detailDraft:null,clearPreview(){},invalidateCode(){},compile(){},scheduleProgram(){},readProgram(){}});
  runInContext(source.slice(source.indexOf('  function updateState('),source.indexOf('  async function readProgram(')),f.c);
}
function nativeStartFixture(readOnly=false){
  const f=fixture({matches:!readOnly,readOnly,status:'completed'});
  installStateUpdates(f);
  runInContext(source.split('\n').find(line=>line.includes('const codeDetailFields=')),f.c);
  runInContext(source.slice(source.indexOf('  function acceptProgram('),source.indexOf('  function scheduleProgram(')),f.c);
  Object.assign(f.c,{executionP4:true,programCanStart:!readOnly,executionPermissions:{program_start:{allowed:!readOnly}}});
  f.node('gcode-source').value=preview.source;
  const reason={textContent:''},button={},dialog={open:false,opened:0,setAttribute(){},addEventListener(){},querySelector:()=>button,
    show(){this.open=true;this.opened++;},close(){this.open=false;}};
  let mounted=false;
  f.c.document.createElement=tag=>{assert.equal(tag,'dialog');return dialog;};
  f.c.document.body={append(node){assert.equal(node,dialog);mounted=true;}};
  f.c.byId=id=>id==='program-start-rejection'?(mounted?dialog:null):id==='program-start-rejection-reason'?reason:f.node(id);
  f.c.executionControls();
  return {...f,dialog,reason,button};
}
function compileLifecycle(){
  const f=fixture({readOnly:false,status:'completed'});installStateUpdates(f);
  const jobs=[];f.c.currentPage='manual';f.c.document.hidden=false;
  Object.assign(f.c,{updateCodeSelection(){},highlightSource(){},
    request:(action,data)=>new Promise((resolve,reject)=>{f.requests.push({action,data});jobs.push({resolve,reject});})});
  runInContext(source.slice(source.indexOf('  function invalidateCode('),source.indexOf('  function syncHighlightScroll(')),f.c);
  runInContext(source.slice(source.indexOf('  async function compile('),source.indexOf('  return {init,connected,updateState')),f.c);
  const state=epoch=>({controller:{epoch,id:'ethercat'},program:{status:'idle',supported:true,override_percent:100},can_control:true,hardware_connected:true,
    referenced:{X:true,Y:true,Z:true},ethercat:{do:0},spindle:false,coolant:false,motion_limits_ready:true});
  return {...f,jobs,state};
}
const flush=async()=>{await Promise.resolve();await Promise.resolve();};
await test('UI12 CODE consumes numeric preparation phases, machine reasons and separate validation messages without changing native execution data',()=>{
  const f=fixture(),notices=[];f.c.executionP4=true;f.c.onStatus=notice=>{notices.push(notice);f.c.lastStatus=notice;};
  Object.assign(f.c.execution,{native_phase:28,message:{id:4007,params:{}},override_error:null});const before=structuredClone(f.c.execution);f.c.executionControls();
  assert.match(f.statusText(),/wird vorbereitet/);assert.equal(f.c.lastStatus?.text,'Geplanter Bahnvorlauf aufgebraucht.');assert.equal(notices.at(-1).warning,true);assert.deepEqual(f.c.execution,before);assert.equal(f.requests.length,0);
  f.c.execution.message=null;f.c.execution.override_error={id:2044,params:{}};f.c.executionControls();assert.match(f.c.lastStatus?.text,/bestätigten Bewegungshalt/);
  f.c.execution.override_validation_error={id:30010,params:{line:3}};f.c.executionControls();assert.equal(f.c.lastStatus?.text,'Zeile 3 · Zahl liegt außerhalb des endlichen Bereichs.');
  f.c.execution.override_validation_error=null;f.c.execution.override_error=null;f.c.executionSupported=false;f.c.controllerProgramReason={id:6012,params:{}};f.c.executionControls();assert.equal(f.c.lastStatus?.text,'Bewegungsparameter fehlen');
  f.c.execution.reason={id:999999,params:{}};f.c.executionControls();assert.equal(f.c.lastStatus?.text,'Unbekannte Maschinenmeldung · Code 999999');
  f.c.executionP4=false;f.c.execution.reason='Legacy simulation reason';f.c.executionControls();assert.equal(f.c.lastStatus?.text,'Legacy simulation reason');assert.equal(f.requests.length,0);
});
await test('initial demo compiles once only after visible CODE details, never from background connect states',async()=>{
  const f=compileLifecycle();f.c.DEMO_SOURCE='G1 X1 F100';f.node('gcode-source').value=f.c.DEMO_SOURCE;
  runInContext(source.slice(source.indexOf('  function connected() {'),source.indexOf('  function cancelBrowserPreview() {')),f.c);
  for(const page of ['manual','touch','memory','programs','tools','settings','diagnostic','core','help']){f.c.currentPage=page;f.c.programDetailsReady=true;f.c.connected();}
  assert.equal(f.requests.length,0);assert.equal(f.c.demoPending,true,'offpage states cannot consume the deferred one-time demo');
  f.c.currentPage='gcode';f.c.programDetailsReady=false;f.c.connected();f.c.programDetailsReady=true;f.c.document.hidden=true;f.c.connected();
  f.c.document.hidden=false;f.c.executionOnline=false;f.c.connected();assert.equal(f.requests.length,0);
  f.c.executionOnline=true;f.c.connected();assert.equal(f.requests.length,1);assert.equal(f.requests[0].action,'program_compile');assert.equal(f.requests[0].data.source,f.c.DEMO_SOURCE);
  f.c.connected();f.jobs[0].reject(Error('Konkrete Ablehnung.'));await flush();f.c.connected();assert.equal(f.requests.length,1,'an actual rejection does not trigger an automatic retry');
});
await test('the first visible CODE demo waits for its actual program_read to finish on the shared worker',async()=>{
  const f=compileLifecycle();f.c.DEMO_SOURCE='G1 X1 F100';f.node('gcode-source').value=f.c.DEMO_SOURCE;f.c.currentPage='gcode';f.c.executionReadNeeded=true;
  runInContext(source.slice(source.indexOf('  async function readProgram('),source.indexOf('  async function startProgram(')),f.c);
  runInContext(source.slice(source.indexOf('  function connected() {'),source.indexOf('  function cancelBrowserPreview() {')),f.c);
  f.c.updateState(f.state('epoch-before'),{details:true});f.c.connected();assert.deepEqual(f.requests.map(r=>r.action),['program_read']);assert.equal(f.c.demoPending,true);
  f.jobs[0].resolve({program:{status:'idle',supported:true},can_control:false});await flush();f.c.connected();assert.deepEqual(f.requests.map(r=>r.action),['program_read','program_compile']);
  f.jobs[1].resolve({source:f.c.DEMO_SOURCE,preview:{document_key:'demo-key'}});await flush();f.c.connected();assert.equal(f.requests.length,2);
});
await test('explicit basic motion-not-ready blocks CODE start/resume while preserving pause and legacy readiness',()=>{
  const f=compileLifecycle();f.c.currentPage='gcode';f.node('gcode-source').value=preview.source;f.c.compiled=structuredClone(preview);
  const next=f.state('epoch-before');f.c.updateState(next);f.c.executionControls();assert.equal(f.node('program-start').disabled,false);
  next.controller.motion_ready=false;f.c.updateState(next);f.c.executionControls();assert.equal(f.node('program-start').disabled,true);
  assert.equal(f.c.executionMotionReady,false);assert.match(f.c.lastStatus?.text,/Steuerung noch nicht fahrbereit/);
  f.c.executionMatches=()=>true;f.c.executionOwns=()=>true;next.program={...next.program,run_id:'external-run',document_key:'frozen-key',status:'running',can_pause:true};
  f.c.updateState(next);f.c.executionControls();assert.equal(f.node('program-pause').disabled,false,'Existing pause remains possible without claiming new motion readiness');
  next.program.status='paused';next.program.can_resume=true;f.c.updateState(next);f.c.executionControls();assert.equal(f.node('program-start').disabled,true);
  next.controller.motion_ready=true;f.c.updateState(next);f.c.executionControls();assert.equal(f.node('program-start').disabled,false);
  assert.deepEqual(f.requests,[],'Readiness updates never compile or start a program');
});
await test('motion lock preserves the owned running job and Pause, but rejects Resume and new starts',async()=>{
  const f=fixture({matches:true,readOnly:false,status:'running'});installStateUpdates(f);f.c.executionOwns=()=>true;
  const next={controller:{id:'ethercat',epoch:'epoch-before',motion_ready:true,motion_locked:true},can_control:true,hardware_connected:true,referenced:{X:true,Y:true,Z:true},ethercat:{do:0},spindle:false,coolant:false,
    program:{...program,supported:true,status:'running',can_pause:true,can_resume:true}};
  f.c.updateState(next);f.c.executionControls();assert.equal(f.node('program-pause').disabled,false);assert.equal(f.c.programCanStart,true);assert.equal(f.c.executionMotionLocked,true);
  const pausing=f.c.controlProgram('program_pause');assert.equal(f.requests.length,1);assert.equal(f.requests[0].action,'program_pause');
  f.reply({can_control:true,program:{...next.program,status:'paused'}});await pausing;f.c.executionControls();assert.equal(f.node('program-start').disabled,true);
  await f.c.controlProgram('program_resume');assert.equal(f.requests.length,1);
  f.c.updateState({...next,program:{...next.program,status:'completed'}});f.c.executionControls();await f.c.startProgram();await f.c.park();assert.equal(f.requests.length,1);
  f.c.updateState({...next,controller:{...next.controller,motion_locked:false},program:{...next.program,status:'paused'}});f.c.executionControls();assert.equal(f.node('program-start').disabled,false,'unlock permits existing exact bound Continue without replacing the run');
});
await test('completed generated geometry retains its pinned tool revision across epoch and tool changes',async()=>{
  const f=compileLifecycle();f.c.window.PipNcTools={snapshot:()=>({revision:'tool-new',selected_tool:7,tools:[{number:7,effective_diameter:4}]})};
  f.c.documentToolContext={tool_number:7,tool_revision:'tool-old'};f.c.documentToolContextExact=true;
  runInContext(source.slice(source.indexOf('  function previewToolContext('),source.indexOf('  function syncProgramTools(')),f.c);
  f.c.updateState(f.state('epoch-new'));f.c.viewChanged('gcode');
  assert.equal(f.requests.length,1);assert.equal(f.requests[0].data.tool_revision,'tool-old');assert.equal(f.requests[0].data.tool_number,7);
  f.jobs[0].reject(Error('Werkzeugtabelle wurde geändert.'));await flush();
  assert.equal(f.c.compiled,null);f.c.updateState(f.state('epoch-new'));assert.equal(f.requests.length,1,'Stale tool geometry is never rebound or retried');
});
await test('epoch change preserves a large hidden draft and invalidates its old geometry without a compile or start',()=>{
  const f=compileLifecycle(),draft='G1 X1 F100\n'.repeat(40000);f.node('gcode-source').value=draft;
  f.c.compiled={source:draft,preview:{document_key:'old-key'}};f.c.documentToolContext={tool_number:12,tool_revision:'old-tool'};f.c.documentToolContextExact=true;
  const generation=f.c.compilation;f.c.updateState(f.state('epoch-after'));
  assert.equal(f.node('gcode-source').value,draft);assert.equal(f.c.compiled,null);assert.ok(f.c.compilation>generation);
  assert.deepEqual(JSON.parse(JSON.stringify(f.c.documentToolContext)),{tool_number:12,tool_revision:'old-tool'});assert.equal(f.c.documentToolContextExact,true,'Frozen tool geometry keeps its exact compiler revision across reboot');
  assert.equal(f.c.codeRevalidationPending,true);assert.deepEqual(f.requests,[]);
  f.c.executionControls();assert.equal(f.node('program-start').disabled,true);
});
await test('opening CODE consumes one deferred geometry check, repeated paints and page activation do not duplicate it',async()=>{
  const f=compileLifecycle();f.c.updateState(f.state('epoch-after'));
  f.c.viewChanged('gcode');assert.equal(f.requests.length,1);assert.equal(f.requests[0].action,'program_compile');
  assert.equal(f.requests[0].data.source,f.node('gcode-source').value);assert.equal(f.c.codeRevalidationPending,false);
  f.c.viewChanged('gcode');f.c.updateState(f.state('epoch-after'));assert.equal(f.requests.length,1);
  const reply={source:f.node('gcode-source').value,preview:{document_key:'new-key'}};f.jobs[0].resolve(reply);await flush();
  assert.equal(f.c.compiled,reply);assert.equal(f.c.codeBusy,false);assert.deepEqual(f.requests.map(r=>r.action),['program_compile']);
});
await test('a CODE tab hidden by the browser waits for a visible state before checking geometry',()=>{
  const f=compileLifecycle();f.c.currentPage='gcode';f.c.document.hidden=true;f.c.updateState(f.state('epoch-after'));
  assert.equal(f.requests.length,0);assert.equal(f.c.codeRevalidationPending,true);
  f.c.document.hidden=false;f.c.updateState(f.state('epoch-after'));assert.equal(f.requests.length,1);
});
await test('an explicit existing compile flow works on another page and consumes deferred revalidation',async()=>{
  const f=compileLifecycle();f.c.updateState(f.state('epoch-after'));const checking=f.c.compile();
  assert.equal(f.requests.length,1);assert.equal(f.c.codeRevalidationPending,false);
  f.jobs[0].resolve({source:f.node('gcode-source').value,preview:{document_key:'explicit-key'}});await checking;
  f.c.viewChanged('gcode');assert.equal(f.requests.length,1);assert.equal(f.c.compiled.preview.document_key,'explicit-key');
});
await test('an old epoch reply cannot adopt geometry or clear the busy state of a newer visible check',async()=>{
  const f=compileLifecycle(),draft=f.node('gcode-source').value;const old=f.c.compile();
  f.c.updateState(f.state('epoch-after'));assert.equal(f.c.compiled,null);f.c.viewChanged('gcode');assert.equal(f.requests.length,2);
  f.jobs[0].resolve({source:draft,preview:{document_key:'old-key'}});await old;
  assert.equal(f.c.compiled,null);assert.equal(f.c.codeBusy,true);assert.equal(f.renders.length,0);
  const latest={source:draft,preview:{document_key:'new-key'}};f.jobs[1].resolve(latest);await flush();
  assert.equal(f.c.compiled,latest);assert.equal(f.c.codeBusy,false);assert.equal(f.node('gcode-source').value,draft);
});
await test('visible CODE rechecks after epoch invalidation, with no motion action or automatic retry after rejection',async()=>{
  const f=compileLifecycle();f.c.currentPage='gcode';f.c.updateState(f.state('epoch-after'));assert.equal(f.requests.length,1);
  f.jobs[0].reject(Error('Ein Datei- oder Anzeigeauftrag läuft bereits.'));await flush();
  assert.equal(f.c.compiled,null);assert.equal(f.c.codeBusy,false);
  f.c.updateState(f.state('epoch-after'));f.c.viewChanged('manual');f.c.viewChanged('gcode');
  assert.deepEqual(f.requests.map(r=>r.action),['program_compile']);
});
await test('page-details acknowledgement gates deferred epoch compile and background run reads',()=>{
  const f=compileLifecycle();f.c.currentPage='gcode';let reads=0,clears=0;f.c.readProgram=()=>{reads++;};f.c.clearPreview=()=>{clears++;};
  f.c.updateState(f.state('epoch-after'),{details:false});assert.equal(f.requests.length,0);assert.equal(reads,0);
  assert.equal(clears,0,'Absent CODE details do not erase its drawing; GEN has no server preview to invalidate');
  f.c.viewChanged('gcode');assert.equal(f.requests.length,0);
  f.c.updateState(f.state('epoch-after'),{details:true});assert.deepEqual(f.requests.map(r=>r.action),['program_compile']);
  assert.equal(reads,0,'No simultaneous automatic program_read competes with the same compile');
});
await test('base run status and identity update while unmatched geometry is discarded and motion gates stay closed',()=>{
  const f=compileLifecycle();f.c.currentPage='gcode';
  runInContext(source.split('\n').find(line=>line.includes('const codeDetailFields=')),f.c);
  runInContext(source.slice(source.indexOf('  function acceptProgram('),source.indexOf('  function scheduleProgram(')),f.c);
  f.c.updateState({...f.state('epoch-before'),program:{...program,status:'paused',supported:true,position:[999,999,999],instruction_index:999,wait_reason:'m0',wait_event_index:2,wait_nonce:7,can_resume:true}},{details:false});
  assert.equal(f.c.execution.run_id,'external-run');assert.equal(f.c.execution.status,'paused');assert.equal(f.c.execution.wait_nonce,7);
  assert.equal(f.c.execution.position,undefined);assert.equal(f.c.execution.instruction_index,undefined);
  f.c.executionControls();assert.equal(f.node('program-start').disabled,true);assert.equal(f.node('program-override').disabled,true);
  assert.equal(f.requests.length,0);assert.equal(f.node('gcode-source').value,'(My unchanged draft)');
});
await test('fresh base reference loss or null actual hides the retained CODE point immediately',()=>{
  for(const changes of [{referenced:{X:true,Y:true,Z:false}},{absolute:{X:1,Y:2,Z:null}}]){
    const f=compileLifecycle(),attributes={visibility:'visible'};f.c.executionRetainDisplay=true;
    f.c.executionViews={xy:{dot:{setAttribute:(key,value)=>attributes[key]=value}}};
    f.c.updateState({...f.state('epoch-before'),...changes},{details:false});
    assert.equal(attributes.visibility,'hidden');assert.equal(f.c.executionPositionInvalid,true);assert.equal(f.requests.length,0);
  }
});
await test('missing elapsed time is omitted from the one status line and base remaining time stays current',()=>{
  const f=compileLifecycle();f.c.execution={...program,status:'running',elapsed_active_seconds:5,remaining_seconds:10};f.c.executionControls();
  assert.match(f.statusText(),/Aktiv 5 s/);
  f.c.updateState({...f.state('epoch-before'),program:{...program,status:'paused',supported:true,remaining_seconds:20}},{details:false});f.c.executionControls();
  assert.match(f.statusText(),/G-Code pausiert.*Rest ca. 20 s/);assert.doesNotMatch(f.statusText(),/Aktiv/);
  assert.equal(f.c.execution.remaining_seconds,20);assert.equal(f.c.execution.elapsed_active_seconds,undefined);
});
await test('external readonly run identifies a different editor without replacing it or requesting control',()=>{
  const f=fixture();f.c.executionControls();
  assert.equal(f.node('program-load').hidden,false);assert.equal(f.node('program-load').disabled,false);
  assert.equal(f.node('gcode-source').value,'(My unchanged draft)');assert.equal(f.node('gcode-source').readOnly,false);
  assert.equal(f.node('program-start').disabled,true);assert.equal(f.node('program-pause').disabled,true);assert.deepEqual(f.requests,[]);
});
await test('matching frozen editor is labelled and protected during an external run',()=>{
  const f=fixture({matches:true});f.c.executionControls();
  assert.equal(f.node('program-load').hidden,true);assert.equal(f.node('gcode-source').readOnly,true);assert.deepEqual(f.requests,[]);
});
await test('pausing is active and cannot admit a new program or edit the matching source',()=>{
  const f=fixture({matches:true,readOnly:false,status:'pausing'});f.c.programCanStart=true;f.c.executionControls();
  assert.equal(f.statusText(),'G-Code wird pausiert · Zeile 12');
  assert.equal(f.node('program-start').disabled,true);assert.equal(f.node('gcode-source').readOnly,true);
});
await test('completed and aborted runs release editor locking while retaining the truthful source association',()=>{
  for(const status of ['completed','aborted']){const f=fixture({matches:true,status});f.c.executionControls();assert.equal(f.node('gcode-source').readOnly,false);assert.equal(f.node('program-load').hidden,true);}
});
await test('disconnect marks association stale instead of presenting a current match',()=>{
  const f=fixture({matches:true});f.c.executionOnline=false;f.c.executionControls();
  assert.equal(f.node('program-load').disabled,true);
});
await test('resynchronization hides current association and gates new runs without changing source or ownership',()=>{
  for(const status of ['running','paused','completed']){
    const f=fixture({matches:true,readOnly:false,status});f.c.programCanStart=true;f.c.executionOwns=()=>true;f.c.executionDisplayFresh=false;f.c.executionControls();
    assert.equal(f.node('program-start').disabled,true);assert.equal(f.node('program-pause').disabled,true);

    assert.match(f.c.lastStatus?.text,/synchronisiert/);
    assert.equal(f.node('gcode-source').value,'(My unchanged draft)');assert.deepEqual(f.requests,[]);
  }
});
await test('explicit readonly Lauf anzeigen loads only the frozen read response, never starts or claims',async()=>{
  const f=fixture();const loading=f.c.loadProgram();f.reply();await loading;
  assert.equal(f.node('gcode-source').value,preview.source);assert.equal(f.c.executionOwnerRun,null);assert.equal(f.c.codeOrigin,'Programmlauf');
  assert.deepEqual(f.requests.map(x=>x.action),['program_read']);assert.equal(f.requests[0].data.include_preview,true);assert.equal(f.renders.length,1);
});
await test('editing while the frozen source is in flight preserves the new draft',async()=>{
  const f=fixture();const loading=f.c.loadProgram();f.node('gcode-source').value='(New draft)';f.reply();await loading;
  assert.equal(f.node('gcode-source').value,'(New draft)');assert.equal(f.renders.length,0);assert.match(f.c.executionFeedback,/inzwischen geändert/);
});
await test('a newer current run rejects an old delayed reply, even when the server reply matches the requested old run',async()=>{
  const f=fixture();const loading=f.c.loadProgram();f.c.execution={...program,run_id:'new-run',document_key:'new-key'};f.reply();await loading;
  assert.equal(f.c.execution.run_id,'new-run');assert.equal(f.node('gcode-source').value,'(My unchanged draft)');assert.equal(f.renders.length,0);
});
await test('an epoch/reconnect generation change discards the in-flight frozen source',async()=>{
  const f=fixture();const loading=f.c.loadProgram();f.c.executionConnection++;f.reply();await loading;
  assert.equal(f.node('gcode-source').value,'(My unchanged draft)');assert.equal(f.renders.length,0);
});
await test('source/document-key mismatch or absent source cannot replace the editor',async()=>{
  for(const invalid of [{...preview,preview:{document_key:'wrong-key'}},{preview:preview.preview}]){const f=fixture();const loading=f.c.loadProgram();f.reply({preview_result:invalid});await loading;assert.equal(f.node('gcode-source').value,'(My unchanged draft)');assert.equal(f.renders.length,0);assert.match(f.c.executionFeedback,/passende/);}
});
await test('Park starts one visible native program without replacing or compiling the editor draft',async()=>{
  const f=fixture({readOnly:false,status:'completed'});f.c.programCanStart=true;
  const parking=f.c.park();
  assert.equal(f.c.executionBusy,true);assert.deepEqual(f.requests.map(x=>x.action),['program_park']);
  assert.deepEqual(Object.keys(f.requests[0].data),['client_token']);
  await f.c.park();assert.equal(f.requests.length,1);
  f.reply({can_control:true,program:{...program,run_id:'park-run'}});await parking;
  assert.equal(f.c.executionOwnerRun,'park-run');assert.equal(f.node('gcode-source').value,'(My unchanged draft)');
  assert.equal(f.c.executionBusy,false);assert.equal(f.renders.length,0);
});
await test('Park keeps owner, display freshness, limits, switching and active-operation guards',async()=>{
  for(const guard of [{executionOnline:false},{executionDisplayFresh:false},{executionLimitsReady:false},{programReadOnly:true},{controllerSwitching:true},{executionBusy:true},{programCanStart:false},{manualBusy:true},{execution:{...program,status:'paused'}}]){
    const f=fixture({readOnly:false,status:'completed'});f.c.programCanStart=true;Object.assign(f.c,guard);
    await f.c.park();assert.equal(f.requests.length,0,JSON.stringify(guard));
  }
});
await test('a delayed Park reply cannot be adopted after an adapter generation changes',async()=>{
  const f=fixture({readOnly:false,status:'completed'});f.c.programCanStart=true;
  const parking=f.c.park();f.c.executionOperation++;f.reply({can_control:true,program:{...program,run_id:'old-park'}});await parking;
  assert.equal(f.c.executionOwnerRun,null);assert.notEqual(f.c.execution.run_id,'old-park');
});
await test('Park already at target keeps the existing run association and editor',async()=>{
  const f=fixture({readOnly:false,status:'completed'});f.c.programCanStart=true;
  const parking=f.c.park();f.reply({started:false,message:'Parkposition bereits erreicht.'});await parking;
  assert.equal(f.c.execution.run_id,'external-run');assert.equal(f.c.executionOwnerRun,null);
  assert.equal(f.c.executionFeedback,'Parkposition bereits erreicht.');assert.equal(f.c.executionBusy,false);
  assert.equal(f.node('gcode-source').value,'(My unchanged draft)');
});
await test('Park rejection reaches the manual-page caller without hiding its concrete cause',async()=>{
  const f=fixture({readOnly:false,status:'completed'});f.c.programCanStart=true;
  const parking=f.c.park();f.fail(new Error('Parkposition liegt außerhalb der POS-Grenzen.'));
  await assert.rejects(parking,/außerhalb der POS-Grenzen/);assert.match(f.c.executionFeedback,/außerhalb der POS-Grenzen/);
  assert.equal(f.c.executionBusy,false);
});
await test('the actual MAN Park handler publishes request failure globally and keeps disabled controls inert',async()=>{
  const panel=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');
  const buttons=[{dataset:{action:'park'},disabled:false},{dataset:{action:'home'},disabled:false}],messages=[],commands=[];
  const c=createContext({state:{controller:{id:'ethercat'}},all:()=>buttons,window:{PipNcPrograms:{park:()=>Promise.reject(new Error('POS-Grenze fehlt.'))}},showError:message=>messages.push(message),command:action=>commands.push(action)});
  runInContext(panel.slice(panel.indexOf('all("[data-action]").forEach('),panel.indexOf('function setView(')),c);
  buttons[0].onclick();await Promise.resolve();await Promise.resolve();assert.deepEqual(messages,['POS-Grenze fehlt.']);
  buttons[1].onclick();assert.deepEqual(commands,['home']);
  buttons[0].disabled=true;buttons[0].onclick();await Promise.resolve();assert.equal(messages.length,1);
});
await test('M0 is labelled as a program halt and resumes only the exact current wait marker',async()=>{
  const f=fixture({matches:true,readOnly:false,status:'paused'});f.c.executionOwns=()=>true;
  Object.assign(f.c.execution,{wait_reason:'m0',wait_event_index:7,wait_nonce:913,can_resume:true});
  f.c.executionControls();assert.equal(f.statusText(),'G-Code wartet bei M0 · Zeile 12');
  assert.match(f.c.lastStatus?.text,/Haltepunkt.*Weiter/);
  const continuing=f.c.controlProgram('program_resume');
  assert.equal(f.requests[0].action,'program_resume');
  assert.equal(f.requests[0].data.run_id,'external-run');
  assert.equal(f.requests[0].data.wait_event_index,7);assert.equal(f.requests[0].data.wait_nonce,913);
  f.reply();await continuing;
});
await test('M0 with an absent or invalid confirmation marker sends no resume request',async()=>{
  for(const marker of [{},{wait_event_index:0,wait_nonce:0},{wait_event_index:-1,wait_nonce:9},{wait_event_index:2.2,wait_nonce:9}]){
    const f=fixture({matches:true,readOnly:false,status:'paused'});f.c.executionOwns=()=>true;
    Object.assign(f.c.execution,{wait_reason:'m0',...marker});await f.c.controlProgram('program_resume');
    assert.equal(f.requests.length,0);assert.match(f.c.executionFeedback,/nicht eindeutig bestätigt/);
  }
});
await test('ordinary feed-hold resume does not reuse M0 metadata and unconfirmed resume stays disabled',async()=>{
  const f=fixture({matches:true,readOnly:false,status:'paused'});f.c.executionOwns=()=>true;
  Object.assign(f.c.execution,{wait_reason:'operator',can_resume:false,wait_event_index:null,wait_nonce:null});
  f.c.executionControls();assert.equal(f.node('program-start').disabled,true);
  f.c.execution.can_resume=true;const continuing=f.c.controlProgram('program_resume');
  assert.equal('wait_nonce' in f.requests[0].data,false);assert.equal('wait_event_index' in f.requests[0].data,false);
  f.reply();await continuing;
});
await test('dwell countdown and paused dwell state are distinct from moving and M0 states',()=>{
  const f=fixture({matches:true,readOnly:false});f.c.executionOwns=()=>true;
  Object.assign(f.c.execution,{wait_reason:'dwell',dwell_remaining_seconds:7,can_override:false});
  f.c.executionControls();assert.match(f.statusText(),/^G-Code Verweilzeit G4 · Zeile 12/);
  assert.match(f.statusText(),/G4 noch/);assert.equal(f.node('program-override').disabled,true);
  f.c.execution.status='paused';f.c.executionControls();assert.match(f.statusText(),/^G-Code Verweilzeit pausiert · Zeile 12/);
});
await test('ramping native override retains the requested choice during motion and allows another selection',()=>{
  const f=fixture({matches:true,readOnly:false,status:'running'});f.c.executionOwns=()=>true;
  f.c.executionP4=true;f.c.executionPermissions={program_override:{allowed:true},program_pause:{allowed:true}};
  Object.assign(f.c.execution,{override_min:1,override_max:100,override_preparing:false,override_requested_percent:50,override_percent:100,override_revision:2,override_applied_revision:1,can_override:true,remaining_seconds:60});
  f.c.executionControls();assert.equal(f.node('program-override').value,'50');
  assert.equal(f.node('program-override').disabled,false);assert.equal(f.node('program-pause').disabled,false);
  assert.match(f.statusText(),/G-Code läuft · Tempo 50 % wird angepasst/);assert.doesNotMatch(f.statusText(),/Rest ca\./);
  Object.assign(f.c.execution,{override_percent:50,override_applied_revision:2});
  f.c.executionControls();assert.equal(f.node('program-override').value,'50');assert.match(f.statusText(),/Rest ca\./);
  assert.equal(f.c.execution.status,'running');
});
await test('local override request keeps its choice before reply and hides the previous estimate even after blur',async()=>{
  const f=fixture({matches:true,readOnly:false,status:'paused'});f.c.executionOwns=()=>true;
  Object.assign(f.c.execution,{override_min:1,override_max:100,can_override:true,can_resume:true,remaining_seconds:60});
  f.node('program-override').value='50';
  const changing=f.c.controlProgram('program_override',{override_percent:50});
  assert.equal(f.requests[0].data.override_percent,50);assert.equal(f.node('program-override').value,'50');
  assert.match(f.statusText(),/Tempo 50 % wird bestätigt/);
  assert.doesNotMatch(f.statusText(),/Rest ca\./);
  assert.equal(f.node('program-start').disabled,true);
  f.c.document.activeElement=f.node('gcode-source');f.c.executionControls();assert.equal(f.node('program-override').value,'50');
  f.reply({program:{...f.c.execution,override_preparing:false,override_requested_percent:50,override_percent:50,can_resume:true,can_override:true}});await changing;
  f.c.executionControls();assert.equal(f.node('program-override').value,'50');assert.equal(f.c.executionTempoPending,null);
});
await test('a rejected local override displays the reason and the confirmed value again, including a focused select',async()=>{
  const f=fixture({matches:true,readOnly:false,status:'paused'});f.c.executionOwns=()=>true;
  Object.assign(f.c.execution,{override_min:1,override_max:100,can_override:true,can_resume:true,remaining_seconds:60});
  f.node('program-override').value='50';f.c.document.activeElement=f.node('program-override');
  const changing=f.c.controlProgram('program_override',{override_percent:50});
  f.fail(new Error('Tempo nur in bestätigter Bewegungspause ändern.'));await changing;f.c.executionControls();
  assert.equal(f.node('program-override').value,'100');assert.match(f.c.lastStatus?.text,/bestätigter Bewegungspause/);
  assert.doesNotMatch(f.statusText(),/Tempo 50/);assert.match(f.statusText(),/Rest ca\./);
  assert.equal(f.c.executionTempoPending,null);assert.equal(f.c.execution.status,'paused');
});
await test('start choice stays explicitly requested during native preload until its applied echo arrives',async()=>{
  const f=fixture({matches:true,readOnly:false,status:'completed'});f.c.programCanStart=true;
  Object.assign(f.c.execution,{override_min:1,override_max:100,override_percent:100});
  f.node('gcode-source').value=preview.source;f.node('program-override').value='50';
  const starting=f.c.startProgram();assert.equal(f.node('program-override').value,'50');
  const next={...program,run_id:'new-start',status:'running',native_phase:'loading',loaded_blocks:0,total_blocks:8192,
    override_min:1,override_max:100,override_requested_percent:50,override_percent:100,override_preparing:false,remaining_seconds:null};
  f.reply({program:next,can_control:true});await starting;f.c.executionControls();
  assert.equal(f.requests[0].action,'program_start');assert.equal(f.requests[0].data.override_percent,50);
  assert.equal(f.node('program-override').value,'50');assert.match(f.statusText(),/0 \/ 8192 Blöcke · Tempo 50 % angefordert/);
  assert.doesNotMatch(f.statusText(),/Rest ca\./);assert.equal(f.c.executionTempoPending,null);
  Object.assign(f.c.execution,{native_phase:'running',override_percent:50,override_requested_percent:50,remaining_seconds:90});
  f.c.executionControls();assert.equal(f.node('program-override').value,'50');assert.doesNotMatch(f.statusText(),/angefordert|bestätigt/);
  assert.match(f.statusText(),/Rest ca\./);
});
await test('a changed run discards a local tempo request and cannot adopt its late reply',async()=>{
  const f=fixture({matches:true,readOnly:false,status:'paused'});f.c.executionOwns=()=>true;
  const changing=f.c.controlProgram('program_override',{override_percent:50});
  f.c.execution={...program,run_id:'different-run',override_percent:25};f.c.executionControls();
  assert.equal(f.c.executionTempoPending,null);assert.equal(f.node('program-override').value,'25');
  f.reply({program:{...program,override_preparing:true,override_requested_percent:50},can_control:true});await changing;
  assert.equal(f.c.execution.run_id,'different-run');assert.equal(f.node('program-override').value,'25');
});
await test('actual disconnect and epoch handling clear a local tempo request and reject its late response',async()=>{
  for(const disconnect of [true,false]){
    const f=fixture({matches:true,readOnly:false,status:'paused'});f.c.executionOwns=()=>true;
    installStateUpdates(f);
    const changing=f.c.controlProgram('program_override',{override_percent:50});
    const next={controller:{epoch:'epoch-after'},program:{...program,run_id:'new-epoch',supported:true},can_control:false,motion_limits_ready:true};
    f.c.updateState(disconnect?null:next);assert.equal(f.c.executionTempoPending,null);
    const retained=f.c.execution;f.reply({program:{...program,override_preparing:true,override_requested_percent:50}});await changing;
    assert.equal(f.c.execution,retained);assert.equal(f.c.executionBusy,false);assert.equal(f.c.executionTempoPending,null);
  }
});
await test('a rejected start restores the confirmed tempo and preserves the draft',async()=>{
  const f=fixture({matches:true,readOnly:false,status:'completed'});f.c.programCanStart=true;
  Object.assign(f.c.execution,{override_min:1,override_max:100,override_percent:100});
  f.node('gcode-source').value=preview.source;f.node('program-override').value='50';
  const starting=f.c.startProgram();f.fail(new Error('Programmursprung stimmt nicht überein.'));await starting;f.c.executionControls();
  assert.equal(f.node('program-override').value,'100');assert.match(f.c.lastStatus?.text,/Programmursprung/);
  assert.equal(f.node('gcode-source').value,preview.source);assert.equal(f.c.executionTempoPending,null);assert.equal(f.c.execution.status,'completed');
});
await test('only the author of an acknowledged native Start sees its rejection and OK dismisses it once across page changes',async()=>{
  const owner=nativeStartFixture(),observer=nativeStartFixture(true);
  const preparing={...program,run_id:'accepted-start',status:'running',native_phase:28,revision:1};
  const rejected={...preparing,status:'aborted',native_phase:32,revision:2,message:{id:2059,params:{axis:2}}};
  const start=owner.c.startProgram();
  owner.reply({program:preparing,can_control:true});await start;
  owner.c.viewChanged('manual');
  for(const client of [owner,observer]){
    client.c.acceptProgram(rejected,{details:false});client.c.executionControls();
    assert.equal(client.c.lastStatus?.text??'','');
  }
  assert.equal(observer.dialog.opened,0);assert.equal(owner.dialog.opened,1);
  assert.equal(owner.reason.textContent,'Z · Fahrgrenze wird nicht eingehalten.');
  assert.match(owner.dialog.innerHTML,/>OK<\/button>/);
  owner.c.viewChanged('gcode');assert.equal(owner.dialog.open,true);
  assert.equal(owner.node('program-start').disabled,true);
  owner.button.onclick();assert.equal(owner.dialog.open,false);
  assert.equal(owner.node('program-start').disabled,false);
  owner.c.acceptProgram(rejected);assert.equal(owner.dialog.opened,1);
  assert.deepEqual(owner.requests.map(call=>call.action),['program_start']);
});
await test('a rejection that overtakes the Start reply waits for the matching run ID and preserves the terminal state',async()=>{
  const f=nativeStartFixture(),start=f.c.startProgram();
  const preparing={...program,run_id:'quick-start',status:'running',native_phase:28,revision:2};
  f.c.acceptProgram({...preparing,status:'aborted',native_phase:32,message:{id:2059}},{details:false});
  assert.equal(f.dialog.opened,0);
  f.reply({program:preparing,can_control:true});await start;
  assert.equal(f.dialog.opened,1);assert.equal(f.c.execution.status,'aborted');
  assert.equal(f.reason.textContent,'Fahrgrenze wird nicht eingehalten.');
});
await test('direct native Start errors go to the local dialog while runtime aborts and foreign runs never open it',async()=>{
  const direct=nativeStartFixture(),failed=direct.c.startProgram();
  direct.fail(Error('Aktivierter Halt fehlt.'));await failed;
  direct.c.executionControls();
  assert.equal(direct.reason.textContent,'Aktivierter Halt fehlt.');assert.equal(direct.dialog.opened,1);
  assert.equal(direct.c.lastStatus?.text??'','');
  const f=nativeStartFixture(),start=f.c.startProgram();
  const preparing={...program,run_id:'native-run',status:'running',native_phase:28,revision:2};
  f.reply({program:preparing,can_control:true});await start;
  f.c.acceptProgram({...preparing,run_id:'foreign-run',status:'aborted',native_phase:32,message:{id:2059}});
  assert.equal(f.dialog.opened,0);
  f.c.acceptProgram({...preparing,status:'aborted',native_phase:1,message:{id:3017}});
  f.c.executionControls();
  assert.equal(f.dialog.opened,0);assert.match(f.c.lastStatus?.text,/vom Bediener gestoppt/);
});
await test('a late start reply cannot replace a newer run or reuse its pending tempo',async()=>{
  const f=fixture({matches:true,readOnly:false,status:'completed'});f.c.programCanStart=true;
  Object.assign(f.c.execution,{override_min:1,override_max:100,override_percent:100});
  f.node('gcode-source').value=preview.source;f.node('program-override').value='50';const starting=f.c.startProgram();
  f.c.execution={...program,run_id:'newer-run',override_percent:25};f.c.executionControls();
  f.reply({program:{...program,run_id:'late-start',override_requested_percent:50},can_control:true});await starting;
  assert.equal(f.c.execution.run_id,'newer-run');assert.equal(f.node('program-override').value,'25');
  assert.equal(f.c.executionTempoPending,null);assert.equal(f.c.executionOwnerRun,null);assert.equal(f.renders.length,0);
});
await test('EtherCAT new Start and Park require live complete reference and outputs off while simulator keeps its existing gate',async()=>{
  const valid={controller:{id:'ethercat',epoch:'epoch-before'},can_control:true,hardware_connected:true,referenced:{X:true,Y:true,Z:true},
    ethercat:{do:0},spindle:false,coolant:false,motion_limits_ready:true,program:{...program,status:'completed',supported:true}};
  for(const changes of [{hardware_connected:false},{referenced:{X:false,Y:true,Z:true}},{referenced:{X:true,Y:false,Z:true}},
      {referenced:{X:true,Y:true,Z:false}},{ethercat:{do:1}},{spindle:true},{coolant:true}]){
    const f=fixture({matches:true,readOnly:false,status:'completed'});f.c.executionOwns=()=>true;installStateUpdates(f);
    f.c.updateState({...valid,...changes});f.c.executionControls();
    assert.equal(f.c.programCanStart,false,JSON.stringify(changes));assert.equal(f.node('program-start').disabled,true);
    await f.c.park();assert.equal(f.requests.length,0);
  }
  for(const id of ['ethercat','simulator']){
    const f=fixture({matches:true,readOnly:false,status:'completed'});f.c.executionOwns=()=>true;installStateUpdates(f);
    const state=id==='simulator'?{...valid,controller:{id,epoch:'epoch-before'},hardware_connected:false,referenced:{X:false,Y:false,Z:false},ethercat:{do:1},spindle:true}:valid;
    f.c.updateState(state);f.c.executionControls();assert.equal(f.c.programCanStart,true);assert.equal(f.node('program-start').disabled,false);
  }
});
await test('ESP CODE Start/Park admission permits Alive only while rejecting actual actuator/reserved bits and unknown output data',()=>{
  for(const [raw,allowed] of [[0,true],[1,true],[2,false],[4,false],[7,false],[8,false],[9,false],[128,false],[129,false],[undefined,false],[null,false],[NaN,false],['1',false],[-1,false],[256,false]]){
    const f=fixture({matches:true,readOnly:false,status:'completed'});installStateUpdates(f);
    const next={controller:{id:'ethercat',runtime:'esp32-p4',epoch:'epoch-before',motion_ready:true},can_control:true,hardware_connected:true,referenced:{X:true,Y:true,Z:true},ethercat:{do:raw},spindle:false,coolant:false,motion_limits_ready:true,program:{...program,status:'completed',supported:true}};
    f.c.updateState(next);f.c.executionControls();assert.equal(f.c.programCanStart,allowed,String(raw));assert.equal(f.node('program-start').disabled,!allowed);
    assert.equal(next.ethercat.do,raw);assert.deepEqual(f.requests,[],'readiness projection never starts a program or rewrites the physical byte');
  }
});
await test('the new EtherCAT Start gate does not block confirmed M0 Continue or an owned active Pause with outputs on',()=>{
  for(const status of ['paused','running']){
    const f=fixture({matches:true,readOnly:false,status});f.c.executionOwns=()=>true;installStateUpdates(f);
    f.c.updateState({controller:{id:'ethercat',epoch:'epoch-before'},can_control:true,hardware_connected:true,referenced:{X:true,Y:true,Z:true},ethercat:{do:1},spindle:true,coolant:false,
      program:{...program,status,supported:true,can_resume:true,can_pause:true,wait_reason:status==='paused'?'m0':null,wait_event_index:1,wait_nonce:99}});
    f.c.executionControls();assert.equal(f.c.programCanStart,false);
    if(status==='paused'){assert.equal(f.node('program-start').disabled,false);assert.equal(f.node('program-start-caption').textContent,'Weiter');}
    else assert.equal(f.node('program-pause').disabled,false);
  }
});
await test('compact checked source remains startable by its exact source/key without any drawing',async()=>{
  const f=fixture({matches:true,readOnly:false,status:'completed'});f.c.programCanStart=true;
  f.c.compiled={...preview,preview:{...preview.preview,drawing_available:false,segments:[],segment_instruction_indices:[]}};
  f.node('gcode-source').value=preview.source;f.c.executionControls();assert.equal(f.node('program-start').disabled,false);
  const starting=f.c.startProgram();assert.equal(f.requests.length,1);assert.equal(f.requests[0].action,'program_start');
  assert.equal(f.requests[0].data.source,preview.source);assert.equal(f.requests[0].data.document_key,'frozen-key');
  f.reply();await starting;
});
await test('frozen compact compile context is copied exactly, including explicit empty/null values, without a tool fallback',async()=>{
  for(const compile_context of [{tool_number:1,tool_revision:'frozen-revision',preview_tool_diameter:null},{}]){
    const f=fixture();const loading=f.c.loadProgram();
    f.reply({preview_result:{...preview,compile_context,tool:{number:99},preview:{...preview.preview,tool_diameter:8,drawing_available:false,segments:[]}}});await loading;
    f.c.window.PipNcTools={snapshot:()=>({revision:'newer-revision'}),selection:()=>({number:99})};
    runInContext(source.slice(source.indexOf('  function previewToolContext('),source.indexOf('  function syncProgramTools(')),f.c);
    assert.deepEqual(JSON.parse(JSON.stringify(f.c.previewToolContext())),compile_context);
    assert.notEqual(f.c.documentToolContext,compile_context);assert.equal(f.c.documentToolContextExact,true);
  }
});
await test('UI12 program starts and compile follow native policy without losing pause ownership during an active job',async()=>{
  const f=compileLifecycle();f.c.currentPage='gcode';f.node('gcode-source').value=preview.source;f.c.compiled=structuredClone(preview);f.c.executionMatches=()=>true;
  const permissions=Object.fromEntries(['program_start','program_resume','program_pause','program_override','program_abort','program_compile','park'].map(key=>[key,{allowed:true,reason:null}]));
  const next={...f.state('epoch-before'),busy:true,hardware_connected:false,motion_limits_ready:false,referenced:{X:false,Y:false,Z:false},spindle:true,coolant:true,ethercat:{do:255},controller:{id:'ethercat',epoch:'epoch-before',runtime:'esp32-p4',ui_version:12,motion_ready:false,motion_locked:true,permissions}};
  f.c.updateState(next);f.c.executionControls();assert.equal(f.node('program-start').disabled,false);assert.equal(f.c.programCanStart,true);
  next.program.override_min=1;next.program.override_max=100;next.program.can_override=false;permissions.program_override.allowed=false;f.c.updateState(next);f.c.executionControls();assert.equal(f.node('program-override').disabled,false,'initial tempo is a local draft, not a running-job override');
  permissions.program_start.allowed=false;f.c.updateState(next);f.c.executionControls();assert.equal(f.node('program-start').disabled,true);
  f.c.executionOwns=()=>f.c.executionSessionOwned&&f.c.executionOwnerRun===f.c.execution.run_id;f.c.executionOwnerRun='external-run';next.program={...next.program,...program,status:'running',can_pause:true};
  f.c.updateState(next);f.c.executionControls();assert.equal(f.node('program-pause').disabled,false,'NEW start denial does not revoke the current exact run');
  assert.equal(f.node('program-override').disabled,true,'an active job still needs its native override permission');
  next.program.status='paused';next.program.can_resume=true;f.c.updateState(next);f.c.executionControls();assert.equal(f.node('program-start').disabled,false,'native resume policy is independent of start policy');
  permissions.program_resume.allowed=false;f.c.updateState(next);f.c.executionControls();assert.equal(f.node('program-start').disabled,true);
  permissions.program_compile.allowed=false;f.c.executionControls();await f.c.compile();assert.equal(f.requests.length,0);assert.equal(f.node('gcode-compile').disabled,true);
  next.controller.permissions={};f.c.updateState(next);f.c.executionControls();assert.equal(f.node('program-pause').disabled,true);
});
console.log(`${count} program run/editor association and asynchronous load tests passed.`);
