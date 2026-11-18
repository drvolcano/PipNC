// Pure execution UI contracts; no DOM, sockets, packages or machine.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {runInNewContext,Script} from 'node:vm';
const source=readFileSync(new URL('../../src/frontend/pages/programs/page.js',import.meta.url),'utf8');
new Script(source);
const sandbox={window:{}};
runInNewContext(source.slice(0,source.indexOf('// Geometry stays independent')),sandbox);
const model=sandbox.window.PipNcProgramModel;
let count=0;
function test(name,run){try{run();count++;}catch(error){error.message=name+': '+error.message;throw error;}}
const ranges=(indices,state)=>JSON.parse(JSON.stringify(model.ranges(indices,state)));
test('wide override is explicit execution scale',()=>{
  for(const value of [1,25,100,1000,10000])assert.equal(model.override(String(value)),value);
  assert.equal(model.override(' 12,5 '),12.5);
});
test('override honours the selected controller range',()=>{
  assert.equal(model.override('150',50,200),150);
  for(const value of [25,250])assert.throws(()=>model.override(value,50,200),/50 bis 200/);
});
for(const value of ['',0,-1,10001,NaN,Infinity,'bad'])test('reject invalid override '+value,()=>assert.throws(()=>model.override(value),/1 bis 10000/));
test('active run includes paused and tool barrier',()=>{
  for(const state of ['running','paused','waiting_tool'])assert.equal(model.active(state),true);
  for(const state of ['idle','completed','aborted','error'])assert.equal(model.active(state),false);
});
test('native preload cannot offer pause before motion starts',()=>{
  const options={online:true,supported:true,canStart:true,canControl:true,readOnly:false,switching:false,pending:false,page:'gcode',status:'running',prepared:true,matches:true,editing:false,manualBusy:false};
  assert.equal(model.permissions({...options,canPause:false}).pause,false);
  assert.equal(model.permissions({...options,canPause:true}).pause,true);
  assert.equal(model.permissions({...options,canPause:false}).start,false);
});
test('unconfirmed native limits block start and resume while keeping a running pause available',()=>{
  const options={online:true,supported:true,canStart:true,canControl:true,page:'gcode',prepared:true,matches:true,limitsReady:false};
  assert.equal(model.permissions({...options,status:'idle'}).start,false);
  assert.equal(model.permissions({...options,status:'paused'}).start,false);
  assert.equal(model.permissions({...options,status:'running'}).pause,true);
  assert.equal(model.permissions({...options,status:'idle',limitsReady:true}).start,true);
});
test('document key includes context, not only source',()=>{
  assert.equal(model.matches({document_key:'context-a'},{run_id:'run',document_key:'context-a'}),true);
  assert.equal(model.matches({document_key:'context-a'},{run_id:'run',document_key:'context-b'}),false);
  assert.equal(model.matches({document_key:'context-a'},{document_key:'context-a'}),false);
  assert.equal(model.matches({},{}),false);
});
test('repeated same source uses execution index',()=>{
  const map=[1,1,3,3,3,5,5];
  assert.deepEqual(ranges(map,{instruction_index:3,motion_fraction:.5,status:'running'}),{start:2,end:5,whole:1,partial:.5});
  assert.deepEqual(ranges(map,{instruction_index:5,motion_fraction:.5,status:'paused'}),{start:5,end:7,whole:1,partial:0});
});
test('nonmoving event dims only prior instructions',()=>assert.deepEqual(ranges([1,1,3,3,5],{instruction_index:4,motion_fraction:0,status:'waiting_tool'}),{start:4,end:4,whole:0,partial:0}));
test('completed includes final geometry',()=>assert.deepEqual(ranges([2,2,4],{instruction_index:4,motion_fraction:0,status:'completed'}),{start:3,end:3,whole:0,partial:0}));
test('aborted retains fractional position, not full completion',()=>assert.deepEqual(ranges([2,2,2,4],{instruction_index:2,motion_fraction:.5,status:'aborted'}),{start:0,end:3,whole:1,partial:.5}));
test('invalid fractions are bounded, never NaN SVG progress',()=>{
  assert.deepEqual(ranges([2,2],{instruction_index:2,motion_fraction:Infinity,status:'running'}),{start:0,end:2,whole:0,partial:0});
  assert.deepEqual(ranges([2,2],{instruction_index:2,motion_fraction:3,status:'running'}),{start:0,end:2,whole:2,partial:0});
  assert.deepEqual(ranges([2,2],{instruction_index:0,motion_fraction:1,status:'idle'}),{start:0,end:0,whole:0,partial:0});
});
test('BOM is normalized consistently with the reader, other source changes are not',()=>{
  assert.equal(model.sameSource('\uFEFFG1 X1','G1 X1'),true);
  assert.equal(model.sameSource('G1 X1','G1 X2'),false);
  assert.equal(model.sameSource('G1 X1','G1 X1 '),false);
  assert.equal(model.sameSource(null,'G1 X1'),false);
});
test('active tessellated instruction stays one continuous dashable path',()=>{
  assert.equal(model.contiguous(['M1,2L3,4','M3,4L5,6','M5,6L7,8']),'M1,2L3,4L5,6L7,8');
  assert.equal(model.contiguous([]),'');
});
test('execution labels are explicit',()=>{
  assert.equal(model.status('waiting_tool'),'Werkzeugwechsel');
  assert.equal(model.status('unsupported'),'Nicht verfügbar');
});
test('generic start requires checked code on CODE',()=>{
  const base={online:true,supported:true,canStart:true,canControl:false,page:'gcode',status:'idle',prepared:true};
  assert.equal(model.permissions(base).start,true);
  for(const page of ['manual','programs','tools','diagnostic','settings','help'])assert.equal(model.permissions({...base,page}).start,false);
  assert.equal(model.permissions({...base,prepared:false}).start,false);
});
test('unsupported hardware and observers cannot execute programs',()=>{
  const base={online:true,supported:true,canStart:true,canControl:false,page:'gcode',status:'idle',prepared:true};
  for(const changes of [{online:false},{supported:false},{canStart:false},{readOnly:true},{switching:true},{pending:true},{editing:true},{manualBusy:true}])assert.equal(model.permissions({...base,...changes}).start,false);
});
test('pause is global while resume remains on CODE',()=>{
  const base={online:true,supported:true,canStart:false,canControl:true,page:'manual',status:'running',matches:true};
  assert.equal(model.permissions(base).pause,true);assert.equal(model.permissions(base).start,false);
  assert.equal(model.permissions({...base,canControl:false}).pause,false);
  for(const status of ['paused','waiting_tool']){
    assert.equal(model.permissions({...base,status}).start,false);
    assert.equal(model.permissions({...base,status,page:'gcode'}).start,true);
    assert.equal(model.permissions({...base,status,page:'gcode',canControl:false}).start,false);
    assert.equal(model.permissions({...base,status,page:'gcode',matches:false}).start,false);
    assert.equal(model.permissions({...base,status}).pause,false);
  }
});
test('job control survives a different manual owner but requires confirmed private binding',()=>{
  const active={online:true,supported:true,canStart:false,canControl:true,page:'gcode',status:'paused',matches:true,prepared:true};
  assert.equal(model.permissions(active).start,true);
  assert.equal(model.permissions({...active,status:'running',page:'manual'}).pause,true);
  assert.equal(model.permissions({...active,status:'idle'}).start,false);
  assert.equal(model.permissions({...active,canStart:true,canControl:false}).start,false);
  assert.equal(model.permissions({...active,canStart:true,canControl:false,status:'running'}).pause,false);
});
test('read-only reload cannot reuse an old private job binding',()=>{
  const base={online:true,supported:true,canStart:true,canControl:true,readOnly:true,page:'gcode',matches:true,prepared:true};
  for(const status of ['idle','running','paused','waiting_tool']){
    const permission=model.permissions({...base,status});assert.equal(permission.start,false);assert.equal(permission.pause,false);
  }
});
console.log(`${count} execution UI model tests passed.`);
export {count};
