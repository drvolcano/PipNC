// Actual preview/point renderers with a minimal offline DOM; no transport.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext} from 'node:vm';
import {test} from 'node:test';
const projectionSource=readFileSync(new URL('../../src/frontend/pages/programs/preview.js',import.meta.url),'utf8');
const source=readFileSync(new URL('../../src/frontend/pages/programs/page.js',import.meta.url),'utf8');
class Element{
  constructor(){this.children=[];this.attributes={};this.style={setProperty(){}};this.dataset={};this.checked=false;this.disabled=false;this.textContent='';this.innerHTML='';this.classList={add(){},remove(){},toggle(){}};}
  setAttribute(k,v){this.attributes[k]=String(v);}
  append(...v){this.children.push(...v);}
  prepend(v){this.children.unshift(v);}
  replaceChildren(...v){this.children=v;this.innerHTML='';}
}
function harness(drawing){
  let now=0,follow=0,footprints=0;const nodes=new Map(),views={},runtime=[];
  const byId=id=>{if(!nodes.has(id))nodes.set(id,new Element());return nodes.get(id);};
  byId('gcode-source').value='G1 X1 F60';byId('gcode-show-width').checked=!drawing;
  const preview={document_key:'bound-key',bounds:{low:[0,0,0],high:[1,0,0]},start:[0,0,0],end:[1,0,0],move_count:1,length_mm:1,
    segments:drawing?[[0,0,0,1,0,0,false,1,[]]]:[],segment_tool_diameters:drawing?[2]:[],segment_instruction_indices:drawing?[1]:[],tool_diameter:2,
    ...(!drawing?{drawing_available:false,drawing_simplified:false}:{})};
  const c=createContext({window:{},document:{createElementNS:()=>new Element(),createElement:()=>new Element()},performance:{now:()=>now},byId,
    compiled:{source:byId('gcode-source').value,preview},execution:{run_id:'run',document_key:'bound-key',status:'running',position:[.25,-.5,1],instruction_index:1,source_line:1},
    programDetailsReady:true,executionRetainDisplay:false,executionPositionInvalid:false,executionDetailIdentity:'',
    executionOnline:true,executionDisplayFresh:true,executionConnection:1,executionSourceLine:0,executionPaintKey:'',executionPaintAt:-Infinity,executionPaintPreview:null,executionViews:views,
    projectedSegments:{xy:['OLD'],xz:['OLD'],yz:['OLD']},selectedPaths:{},selectionPaths:new Map([[99,[99]]]),selectionMoves:new Map([[99,[99]]]),lineBlocks:new Map([[99,[]]]),
    renderRuntime:(prefix,value)=>runtime.push(value),hintNumber:String,executionControls(){},updateCodeSelection(){},followActiveLine(){follow++;return false;},renderGutter(){}});
  runInContext(projectionSource,c);
  runInContext(source.slice(0,source.indexOf('// Geometry stays independent')),c);c.programModel=c.window.PipNcProgramModel;
  const real=c.window.PipNcPreviewFootprint.prepare;c.window.PipNcPreviewFootprint.prepare=(...args)=>{footprints++;return real(...args);};
  runInContext(source.split('\n').find(line=>line.includes('const executionMatches=')),c);
  runInContext(source.slice(source.indexOf('  function buildExecutionGeometry('),source.indexOf('\n  const numeric=')),c);
  runInContext(source.slice(source.indexOf('  function renderRuntime('),source.indexOf('  function previewMarkup(')),c);
  const renderRuntime=c.renderRuntime;
  c.renderRuntime=(...args)=>{runtime.push(args[1]);return renderRuntime(...args);};
  c.renderPreview('gcode',c.compiled);
  return {c,preview,views,byId,runtime,paint(time){now=time;c.renderProgram();},get follow(){return follow;},get footprints(){return footprints;}};
}
test('compact IR is labelled without claiming a drawing, footprint or ETA; stale geometry is replaced',()=>{
  const h=harness(false);assert.match(h.byId('gcode-summary').textContent,/^Geometrie geprüft · keine Bahnzeichnung/);
  assert.doesNotMatch(h.byId('gcode-summary').textContent,/Gesamtbahn|Vereinfachte Darstellung/);
  assert.equal(h.byId('gcode-show-width').disabled,true);assert.equal(h.byId('gcode-show-width').checked,true,'Operator width preference is retained');
  assert.equal(h.byId('gcode-width-note').textContent,'Keine Bahnzeichnung vorhanden');assert.deepEqual(h.runtime,[undefined]);assert.equal(h.footprints,0);
  assert.equal(h.c.selectionPaths.size,0);assert.equal(h.c.lineBlocks.size,0);
  for(const side of ['xy','xz','yz']){
    assert.equal(h.c.projectedSegments[side].length,0);assert.equal(h.views[side].instructions.size,0);
    assert.equal(h.views[side].active,false);assert.match(h.views[side].svg.attributes['aria-label'],/keine Bahnzeichnung/);
    assert.equal(h.byId('gcode-preview-'+side).children[0],h.views[side].svg);
  }
});
test('actual compact runtime renderer leaves total time open without requesting another geometry check',()=>{
  const text=element=>[element.textContent,...element.children.map(text)].join(' ');
  const compact=harness(false),runtime=text(compact.byId('gcode-runtime'));
  assert.match(runtime,/Fahrzeit offen/);
  assert.match(runtime,/Gesamtzeit noch nicht vollständig berechnet/);
  assert.doesNotMatch(runtime,/neu prüfen|nicht verfügbar/);
  const legacy=harness(true);
  assert.match(text(legacy.byId('gcode-runtime')),/Bahn mit aktuellem Server neu prüfen/,'Missing legacy estimates retain the old explanation');
});
test('actual compact selection renderer describes missing drawing for motion and calls while legacy hints stay unchanged',()=>{
  for(const kind of ['line','call'])for(const drawing of [false,true]){
    const h=harness(drawing),editor=h.byId('gcode-source');
    editor.selectionStart=editor.selectionEnd=0;
    h.c.lineAt=()=>1;h.c.lineStarts=[0];h.c.lineInfo=()=>({kind,description:'',blocks:[]});
    h.c.symbol=()=>new Element();h.c.refreshLineEditor=()=>{};
    h.c.selectionMoves.clear();h.c.selectionPaths.clear();
    runInContext(source.slice(source.indexOf('  function updateCodeSelection('),source.indexOf('  function selectedSourceLine(')),h.c);
    h.c.updateCodeSelection();
    const text=h.byId('gcode-line-hint').children.at(-1).textContent;
    if(!drawing){assert.match(text,/Keine Bahnzeichnung vorhanden/);assert.doesNotMatch(text,/Keine Bewegung|aktuellen Server/);}
    else assert.match(text,kind==='call'?/Aufrufzuordnung benötigt einen aktuellen Server/:/Keine Bewegung in dieser Auswahl/);
  }
});
test('compact view uses current measured position independently of editor cadence and hides on identity/staleness',()=>{
  const h=harness(false);h.paint(0);const dot=h.views.xy.dot;
  assert.equal(dot.attributes.visibility,'visible');const previous=dot.attributes.cx;
  h.c.execution.position=[.75,-.5,1];h.c.execution.source_line=2;h.paint(1);
  assert.notEqual(dot.attributes.cx,previous);assert.equal(h.follow,1,'Only editor decoration is throttled');
  h.c.execution.document_key='foreign';h.paint(2);assert.equal(dot.attributes.visibility,'hidden');
  h.c.execution.document_key='bound-key';h.c.executionDisplayFresh=false;h.paint(3);assert.equal(dot.attributes.visibility,'hidden');
  h.c.executionDisplayFresh=true;h.byId('gcode-source').value='different draft';h.paint(4);assert.equal(dot.attributes.visibility,'hidden');
});
test('legacy preview without the optional flag retains its paths, summary and enabled width control',()=>{
  const h=harness(true);assert.equal(h.byId('gcode-show-width').disabled,false);
  assert.match(h.byId('gcode-summary').textContent,/^Gesamtbahn · 1 Fahrblöcke · 1\.0 mm Bahn/);
  assert.doesNotMatch(h.byId('gcode-summary').textContent,/keine Bahnzeichnung/);
  assert.match(h.views.xy.svg.innerHTML,/preview-feed/);assert.equal(h.views.xy.instructions.size,1);
});
test('prepared Worker display performs no main-thread segment projection/cache rebuild and keeps the measured point live',()=>{
  const h=harness(true),p=h.preview,q=h.c.window.PipNcPreviewProjection.prepare(p,false);
  p.draw_projection=q;p.drawing_browser=true;p.segment_instruction_indices=q.indices;
  p.segments=new Proxy([],{get(){throw Error('Raw segments must remain in the Worker');}});
  p.blocks=new Proxy([],{get(){throw Error('Raw block list must not be rescanned');}});
  h.c.window.PipNcPreviewProjection.prepare=()=>{throw Error('Projection must already be prepared');};
  h.c.buildExecutionGeometry=()=>{throw Error('Instruction cache must already be prepared');};
  h.c.renderPreview('gcode',h.c.compiled);h.paint(1000);
  assert.equal(h.c.selectionPaths,q.selectionPaths);assert.equal(h.c.lineBlocks,q.lineBlocks);
  for(const side of ['xy','xz','yz']){assert.equal(h.views[side].instructions,q.views[side].instructions);assert.equal(h.views[side].dot.attributes.visibility,'visible');}
});
test('pending page extras and transport-retain keep decoration without adopting another point; real invalidation hides it',()=>{
  for(const drawing of [false,true]){
    const h=harness(drawing);h.paint(0);const dot=h.views.xy.dot,position=[dot.attributes.cx,dot.attributes.cy];
    h.c.programDetailsReady=false;h.c.execution.position=[999,999,999];h.paint(10);
    assert.deepEqual([dot.attributes.cx,dot.attributes.cy],position);assert.equal(dot.attributes.visibility,'visible');
    h.c.executionDisplayFresh=false;h.c.executionRetainDisplay=true;h.paint(20);assert.equal(dot.attributes.visibility,'visible');
    h.c.executionPositionInvalid=true;h.paint(30);assert.equal(dot.attributes.visibility,'hidden');
    h.c.programDetailsReady=true;h.c.executionPositionInvalid=false;h.c.executionDisplayFresh=true;h.c.executionRetainDisplay=false;
    h.c.execution.position=null;h.paint(40);assert.equal(dot.attributes.visibility,'hidden','An explicit current null is never filled from the retained point');
  }
});
