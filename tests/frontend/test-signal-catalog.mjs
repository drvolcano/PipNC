import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext} from 'node:vm';
import {test} from 'node:test';

const source=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');
class Element{
  constructor(){this.children=[];this.dataset={};this.textContent='';this.classes=new Set();this.classList={toggle:(name,on)=>on?this.classes.add(name):this.classes.delete(name)};}
  append(...nodes){this.children.push(...nodes);}
  setAttribute(name,value){this[name]=value;}
}
test('static signal descriptions preserve each live boolean/null and never cache old-epoch I/O',()=>{
  const inputs=['X','Y','Z'].map(axis=>{const node=new Element();node.dataset.inputFunction='Ref'+axis;return node;});
  const signalNodes=new Map(),signalGroups=new Map(),raw=new Element();let now=0;
  const context=createContext({all:()=>inputs,$:()=>raw,signalNodes,signalGroups,performance:{now:()=>now},document:{createElement:()=>new Element()},
    createSignalGroup(name){const group=new Element();signalGroups.set(name,group);return group;},signalLevel(node){const level=new Element();node.append(level);return level;}});
  runInContext(source.slice(source.indexOf('const ethercatSignalCatalog='),source.indexOf('function render(next) {')),context);
  const monitor=values=>({simulated:false,io_hex:'—',status_hex:'—',signals:values.map((value,i)=>({id:'ethercat-ref-'+['X','Y','Z'][i],value}))});
  const first=monitor([false,true,null]),before=structuredClone(first);context.renderSignals(first);assert.deepEqual(first,before);
  assert.deepEqual([...signalNodes.values()].map(entry=>entry.level.textContent),['0','1','—']);
  assert.deepEqual([...signalNodes.values()].map(entry=>entry.text.textContent),['RefX','RefY','RefZ']);
  assert.equal(signalGroups.size,1);assert.ok(signalGroups.has('Eingänge · EtherCAT'));
  assert.equal(inputs[0].title,'EL7041 X Input 1 · Statusbit 11 · aktiv high');assert.equal(inputs[1]['aria-label'],'RefY: betätigt');
  now=100;context.renderSignals(monitor([null,null,null]));assert.ok(inputs.every(node=>node.classes.has('unknown')&&!node.classes.has('on')));
  assert.deepEqual([...signalNodes.values()].map(entry=>entry.level.textContent),['—','—','—']);
  now=200;context.renderSignals(monitor([true,false,false]));assert.deepEqual([...signalNodes.values()].map(entry=>entry.level.textContent),['1','0','0']);
  assert.equal(signalNodes.size,3);assert.equal(inputs[0]['aria-label'],'RefX: betätigt');
  let projected;
  Object.assign(raw,{clientWidth:400,clientHeight:600});
  Object.assign(context,{graphicKey:'',stateDisplay:{syncing:()=>false},isFresh:()=>true,offset:()=>0,
    state:{controller:{epoch:'new'},hardware_connected:true,referenced:{X:true,Y:true,Z:true},absolute:{X:100,Y:200,Z:125},monitor:monitor([false,true,null])},
    machinePlan(view){projected=view.inputs;return '<svg/>';}});
  runInContext(source.slice(source.indexOf('function renderMachine() {'),source.indexOf('new ResizeObserver(')),context);
  context.renderMachine();assert.deepEqual(JSON.parse(JSON.stringify(projected)),{refX:false,refY:true,refZ:null,probe:null});
  context.state.monitor=monitor([null,null,null]);context.renderMachine();assert.deepEqual(JSON.parse(JSON.stringify(projected)),{refX:null,refY:null,refZ:null,probe:null});
});
