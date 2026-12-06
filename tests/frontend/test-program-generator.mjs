// Real GEN/CODE functions with an offline DOM and a controllable local generator.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {createContext,runInContext} from 'node:vm';

const source=readFileSync(new URL('../../src/frontend/pages/programs/page.js',import.meta.url),'utf8');
const generatorSource=readFileSync(new URL('../../src/frontend/pages/programs/generator.js',import.meta.url),'utf8');
const styles=readFileSync(new URL('../../src/frontend/pages/programs/style.css',import.meta.url),'utf8');
const plain=value=>JSON.parse(JSON.stringify(value));
class Element{
  constructor(tag='div'){this.tagName=tag;this.children=[];this.attributes={};this.value='';this.textContent='';this.namespaceURI='http://www.w3.org/2000/svg';this.classList={toggle(){}};this.disabled=false;}
  setAttribute(key,value){this.attributes[key]=String(value);}
  append(...nodes){this.children.push(...nodes);}
  replaceChildren(...nodes){this.children=nodes;}
}
function harness(){
  const nodes=new Map(),frames=[],requests=[],renders=[],events=[];
  const node=id=>{if(!nodes.has(id))nodes.set(id,new Element());return nodes.get(id);};
  const values={length:40,width:20,radius:3,angle:30,tool:4,depth:1,stepdown:1,stepover:1,feed:300,entry:80,safe:5,nx:2,ny:2,dx:50,dy:30};
  for(const [key,value] of Object.entries(values))node('cycle-'+key).value=String(value);
  node('gcode-source').value='(Existing draft)';
  let table=null,locked=false;
  const context=createContext({window:{PipNcTools:{snapshot:()=>table,selection:()=>table?.tools.find(t=>t.number===table.selected_tool)}},document:{hidden:false,createElementNS:(_,tag)=>new Element(tag)},TextEncoder,
    setTimeout:callback=>callback(),requestAnimationFrame:callback=>{frames.push(callback);return frames.length;},byId:node,
    generation:0,compilation:0,cycleBusy:false,cycleOperation:0,sketchFrame:0,documentCentres:null,previewOperation:0,
    codeBusy:false,detailBusy:false,detailDraft:null,detailOperation:0,fileImportOperation:0,demoPending:false,codeOrigin:'Draft',
    documentToolContext:{},documentToolContextExact:false,codeRevalidationPending:false,codeCompileOperation:0,compiled:null,
    executionConnection:1,controllerEpoch:'epoch-one',currentPage:'programs',programDetailsReady:true,executionOnline:true,executionP4:false,executionPermissions:null,
    programToolNumber:null,toolSelectionTouched:false,toolRevision:null,modes:{mode:'contour'},recipeIds:Object.keys(values),
    executionLocksCode:()=>locked,executionControls(){node('cycle-generate').disabled=context.cycleBusy||locked;},
    clearPreview(prefix){assert.equal(prefix,'gcode');},updateCodeIdentity(){},highlightSource(){},updateCodeSelection(){},lineEditorControls(){},
    renderPreview:(...args)=>renders.push(args),
    request:(action,data)=>{requests.push({action,data});return Promise.resolve({source:data.source,preview:{document_key:'native-key'}});},
    onNavigate(page){events.push(page);context.programDetailsReady=false;context.viewChanged(page);},
  });
  runInContext(generatorSource,context);
  for(const [from,to] of [
    ['  const numeric=','  function clearPreview('],
    ['  function invalidateCycle(','  function syncHighlightScroll('],
    ['  function revalidateVisibleCode(','  async function readProgram('],
    ['  async function generate(','  function syncProgramTools('],
    ['  function cancelBrowserPreview(','  return {init,connected,updateState'],
  ])runInContext(source.slice(source.indexOf(from),source.indexOf(to)),context);
  return {c:context,node,frames,requests,renders,events,set table(value){table=value;},get table(){return table;},set locked(value){locked=value;},
    flushSketch(){const pending=frames.splice(0);for(const callback of pending)callback();},generate:()=>context.generate({preventDefault(){}})};
}
test('GEN transfers local source and exact tool revision to CODE; only visible CODE compiles once',async()=>{
  const h=harness();h.table={revision:'tools-one',selected_tool:7,tools:[{number:7,diameter:4,diameter_correction:.2}]};h.c.programToolNumber=7;
  await h.generate();assert.deepEqual(h.requests,[],'No generation/compile/motion RPC from GEN');assert.deepEqual(h.events,['gcode']);
  assert.match(h.node('gcode-source').value,/^T7 M6\n/);assert.equal(h.c.documentToolContextExact,true);
  assert.deepEqual(plain(h.c.previewToolContext()),{tool_number:7,tool_revision:'tools-one'});
  h.table={...h.table,revision:'tools-two'};assert.equal(h.c.previewToolContext().tool_revision,'tools-one','Generated geometry never silently adopts a new tool revision');
  h.c.programDetailsReady=true;h.c.revalidateVisibleCode();await new Promise(resolve=>setImmediate(resolve));
  assert.deepEqual(h.requests.map(r=>r.action),['program_compile']);assert.equal(h.requests[0].data.tool_revision,'tools-one');
  assert.equal(h.c.compiled.preview.document_key,'native-key');assert.deepEqual(plain(h.c.compiled.preview.centres),[[0,0],[50,0],[0,30],[50,30]]);
  h.c.viewChanged('gcode');h.c.revalidateVisibleCode();assert.equal(h.requests.length,1);assert.equal(h.renders[0][0],'gcode');
});
test('manual diameter remains explicit even when the stored tool table has a selected tool',async()=>{
  const h=harness();h.table={revision:'tools-one',selected_tool:7,tools:[{number:7,diameter:8,diameter_correction:0}]};
  await h.generate();assert.deepEqual(plain(h.c.previewToolContext()),{preview_tool_diameter:4});assert.doesNotMatch(h.node('gcode-source').value,/T7/);
  assert.equal(h.c.compiled,null);assert.equal(h.requests.length,0);
});
test('in-flight local work never overwrites changed code, epoch, tool snapshot, inputs or a newly locked run',async()=>{
  for(const change of ['code','epoch','connection','tool','input','lock','draft']){
    const h=harness();h.table={revision:'one',tools:[{number:7,diameter:4,diameter_correction:0}]};h.c.programToolNumber=7;
    let finish;h.c.window.PipNcGenerator.generate=()=>new Promise(resolve=>{finish=resolve;});const pending=h.generate();
    if(change==='code')h.node('gcode-source').value='new draft';
    if(change==='epoch')h.c.controllerEpoch='epoch-two';
    if(change==='connection')h.c.executionConnection++;
    if(change==='tool')h.table={...h.table,revision:'two'};
    if(change==='input')h.c.invalidateCycle();
    if(change==='lock')h.locked=true;
    if(change==='draft')h.c.detailDraft={dirty:true};
    finish({source:'stale generated source',centres:[[0,0]],tool_diameter:4});await pending;
    assert.equal(h.node('gcode-source').value,change==='code'?'new draft':'(Existing draft)',change);
    assert.deepEqual(h.requests,[]);assert.deepEqual(h.events,[]);assert.equal(h.c.cycleBusy,false);
    if(change==='tool')assert.match(h.node('cycle-notice').textContent,/Werkzeugtabelle wurde geändert/);
    if(change==='draft')assert.equal(h.c.detailDraft.dirty,true);
  }
  const h=harness();h.locked=true;let called=false;h.c.window.PipNcGenerator.generate=()=>{called=true;};await h.generate();assert.equal(called,false);
  const dirty=harness();dirty.c.detailDraft={dirty:true};await dirty.generate();assert.deepEqual(dirty.events,[]);assert.equal(dirty.c.detailDraft.dirty,true);
  const current=harness();current.table={revision:'new-revision',tools:[{number:7,diameter:4,diameter_correction:.1}]};current.c.programToolNumber=7;
  await current.generate();assert.equal(current.c.previewToolContext().tool_revision,'new-revision','A deliberate new generation uses the new snapshot');
});
test('live nominal sketch coalesces inputs, numbers 2x2 contours in C call order, and never sends requests',()=>{
  const h=harness();h.c.modes.mode='clear';h.c.invalidateCycle();h.c.invalidateCycle();h.c.invalidateCycle();assert.equal(h.frames.length,1);
  h.node('cycle-angle').value='45';h.flushSketch();const svg=h.node('cycle-sketch').children[0];
  const groups=svg.children.filter(n=>n.tagName==='g'),labels=svg.children.filter(n=>n.tagName==='text');
  assert.equal(groups.length,4);assert.deepEqual(labels.map(n=>n.textContent),['1','2','3','4']);
  for(const [index,group] of groups.entries()){
    assert.match(group.attributes.transform,/rotate\(-45\)/);assert.equal(group.children[0].attributes.width,'40');assert.equal(group.children[0].attributes.rx,'3');
    assert.equal(group.children[0].attributes.class,'cycle-area');
    const [,x,y]=/translate\(([^ ]+) ([^)]+)\)/.exec(group.attributes.transform);assert.equal(labels[index].attributes.x,x);assert.equal(labels[index].attributes.y,y);
  }
  assert.ok(Number(labels[1].attributes.x)>Number(labels[0].attributes.x));assert.equal(labels[1].attributes.y,labels[0].attributes.y);
  assert.ok(Number(labels[2].attributes.y)<Number(labels[0].attributes.y));assert.equal(labels[2].attributes.x,labels[0].attributes.x);
  const before=JSON.stringify(svg);h.node('cycle-tool').value='999';h.node('cycle-feed').value='';h.c.invalidateCycle();h.flushSketch();assert.equal(JSON.stringify(h.node('cycle-sketch').children[0]),before);
  h.node('cycle-length').value='';h.c.invalidateCycle();h.flushSketch();assert.equal(h.node('cycle-sketch').children.length,0);
  h.node('cycle-length').value='40';h.node('cycle-nx').value=h.node('cycle-ny').value='1';h.c.invalidateCycle();h.flushSketch();
  assert.equal(h.node('cycle-sketch').children[0].children.filter(n=>n.tagName==='text').length,0,'Single contours need no sequence number');
  assert.deepEqual(h.requests,[]);assert.deepEqual(h.events,[]);
});
test('inside-contour sketch uses the tool-width frame while preserving the nominal outside dimensions',()=>{
  const h=harness();h.c.renderSketch();const svg=h.node('cycle-sketch').children[0],group=svg.children[0],rect=group.children[0];
  const scale=Number(/scale\(([^)]+)\)/.exec(group.attributes.transform)[1]);
  assert.equal(rect.attributes.class,'cycle-rim');assert.equal(rect.attributes.width,'36');assert.equal(rect.attributes.height,'16');assert.equal(rect.attributes.rx,'1');
  assert.equal(Number(rect.attributes['stroke-width']),4*scale);
  assert.equal(Number(rect.attributes.width)+4,40);assert.equal(Number(rect.attributes.height)+4,20);
  assert.equal(Number(rect.attributes.x)-2,-20);assert.equal(Number(rect.attributes.y)-2,-10);
  h.c.modes.mode='clear';h.c.renderSketch();const clear=h.node('cycle-sketch').children[0].children[0].children[0];
  assert.equal(clear.attributes.class,'cycle-area');assert.equal(clear.attributes.width,'40');assert.equal(clear.attributes.rx,'3');
  assert.match(styles,/#cycle-sketch \.cycle-area \{fill:var\(--green\)/);
});
test('actual GEN markup contains only its three form blocks, nominal sketch and local generate action',()=>{
  const context=createContext({head:text=>`<h2>${text}</h2>`,field:(id)=>`<input id="${id}">`});
  const from=source.indexOf("byId('programs-view').innerHTML=")+"byId('programs-view').innerHTML=".length,to=source.indexOf(";\n    byId('gcode-view').innerHTML",from);
  const markup=runInContext(source.slice(from,to),context);assert.equal((markup.match(/<section>/g)||[]).length,3);
  assert.match(markup,/Kontur/);assert.match(markup,/id="cycle-sketch"/);assert.match(markup,/G-Code erzeugen/);
  assert.ok(markup.indexOf('cycle-sketch')>markup.indexOf('Wiederholung'),'Sketch is in the rightmost third block, after left-to-right inputs');
  assert.doesNotMatch(markup,/cycle-transfer|cycle-preview|cycle-runtime|Werkzeugbahn/);assert.doesNotMatch(source,/request\('program_generate'/);
  assert.match(source,/addEventListener\('input',editCycle\)/);
  assert.match(styles,/\.cycle-fields\s*\{[^}]*grid-template-columns:repeat\(3,minmax\(0,1fr\)\)/);
  assert.match(styles,/@media\(max-width:600px\).*?\.cycle-fields\s*\{grid-template-columns:minmax\(0,1fr\)/s);
  assert.match(styles,/\.cycle-fields \.program-fields input[^}]*min-height:44px/);assert.match(styles,/#cycle-sketch \{height:160px/);
  assert.doesNotMatch(styles,/position:\s*fixed/,'GEN layout remains in normal flow');
});
test('SD/local file adoption shares the original import context, never compiles automatically and respects pending edits',()=>{
  const h=harness();h.table={selected_tool:7,revision:'tool-r',tools:[{number:7,diameter:4,diameter_correction:0}]};h.c.codeRevalidationPending=true;
  h.c.loadFile({name:'air-cut.nc',source:'\uFEFFG1 X1 F100\n'});
  assert.equal(h.node('gcode-source').value,'\uFEFFG1 X1 F100\n');assert.equal(h.c.codeOrigin,'air-cut.nc');
  assert.deepEqual(plain(h.c.documentToolContext),{tool_number:7});assert.equal(h.c.documentToolContextExact,false);
  assert.equal(h.c.compiled,null);assert.equal(h.c.codeRevalidationPending,false);assert.equal(h.c.fileImportOperation,1);assert.deepEqual(h.requests,[]);assert.deepEqual(h.events,[]);
  for(const gate of ['lock','dirty','stale','busy']){
    const f=harness();if(gate==='lock')f.locked=true;if(gate==='busy')f.c.detailBusy=true;
    if(gate==='dirty')f.c.detailDraft={dirty:true};if(gate==='stale')f.c.detailDraft={stale:true};
    assert.equal(f.c.canLoadFile(),false);assert.throws(()=>f.c.loadFile({name:'new.nc',source:'G1 X1'}));assert.equal(f.node('gcode-source').value,'(Existing draft)');
  }
  const tooLarge=harness();assert.throws(()=>tooLarge.c.loadFile({name:'large.nc',source:'ä'.repeat(262145)}),/512 KiB/);
  const fileButtons=source.match(/<div class="gcode-file-tools">(.*?)<\/div>/)?.[1];
  assert.deepEqual([...fileButtons.matchAll(/<button id="([^"]+)"/g)].map(match=>match[1]),['gcode-import','gcode-download']);
  assert.match(source,/<button id="gcode-compile">Bahn prüfen<\/button>/);
});
