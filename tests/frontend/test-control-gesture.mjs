import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {runInNewContext} from 'node:vm';
const source=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');
const c={};runInNewContext(source.slice(source.indexOf('function controlGestureGuard('),source.indexOf('window.PipNcControlGate=')),c);
function harness(){
 let generation=1;const handlers=new Map();
 const root={contains:node=>node?.inside!==false,addEventListener:(name,fn,capture)=>{assert.equal(capture,true);handlers.set(name,fn);}};
 const node=id=>({id,disabled:false,hidden:false,closest(){return this;}});
 c.controlGestureGuard(root,()=>generation);
 function emit(type,target,options={}){let blocked=false;handlers.get(type)({target,pointerId:1,detail:1,pointerType:'touch',preventDefault(){blocked=true;},stopImmediatePropagation(){blocked=true;},...options});return blocked;}
 return{node,emit,change:()=>generation++};
}
let count=0;function test(name,run){try{run();count++;}catch(e){e.message=name+': '+e.message;throw e;}}
test('a fresh press/release on the same enabled button is allowed',()=>{const h=harness(),b=h.node('recover');h.emit('pointerdown',b);h.emit('pointerup',b);assert.equal(h.emit('click',b),false);});
test('a slider release cannot fall through onto recovery',()=>{const h=harness(),slider={closest:()=>null},b=h.node('recover');h.emit('pointerdown',slider);h.change();h.emit('pointerup',b);assert.equal(h.emit('click',b),true);});
test('a recovery release cannot become a program Start click',()=>{const h=harness(),a=h.node('recover'),b=h.node('program-start');h.emit('pointerdown',a);h.change();h.emit('pointerup',b);assert.equal(h.emit('click',b),true);});
test('a state swap after pointerup invalidates a delayed click',()=>{const h=harness(),b=h.node('recover');h.emit('pointerdown',b);h.emit('pointerup',b);h.change();assert.equal(h.emit('click',b),true);});
test('cancelled contacts never activate a button',()=>{const h=harness(),b=h.node('recover');h.emit('pointerdown',b);h.emit('pointercancel',b);h.emit('pointerup',b);assert.equal(h.emit('click',b),true);});
test('a press that began while disabled cannot fire when reenabled',()=>{const h=harness(),b=h.node('recover');b.disabled=true;h.emit('pointerdown',b);b.disabled=false;h.emit('pointerup',b);assert.equal(h.emit('click',b),true);});
test('one contact cannot trigger two click commands',()=>{const h=harness(),b=h.node('recover');h.emit('pointerdown',b);h.emit('pointerup',b);assert.equal(h.emit('click',b),false);assert.equal(h.emit('click',b),true);});
test('Stop keeps a valid direct press through a presentation change',()=>{const h=harness(),b=h.node('stop');h.emit('pointerdown',b);h.change();h.emit('pointerup',b);assert.equal(h.emit('click',b),false);});
test('dragging from another button onto Stop does not create a click',()=>{const h=harness(),a=h.node('recover'),b=h.node('stop');h.emit('pointerdown',a);h.emit('pointerup',b);assert.equal(h.emit('click',b),true);});
test('old mouse click events without pointerType remain protected',()=>{const h=harness(),b=h.node('recover');assert.equal(h.emit('click',b,{pointerType:undefined}),true);h.emit('pointerdown',b);h.emit('pointerup',b);assert.equal(h.emit('click',b,{pointerType:undefined}),false);});
test('keyboard and assistive activation remain available',()=>{const h=harness(),b=h.node('recover');assert.equal(h.emit('click',b,{detail:0,pointerType:''}),false);});
test('a different pointer cannot consume an earlier contact',()=>{const h=harness(),b=h.node('recover');h.emit('pointerdown',b,{pointerId:1});h.emit('pointerup',b,{pointerId:1});assert.equal(h.emit('click',b,{pointerId:2}),true);});
test('the shared Quittieren button only acknowledges an explicit native CORE event',()=>{
 const button={},commands=[];
 const context={state:{controller:{id:'ethercat'}},statusError:{text:'Old rejected HOME'},$:()=>button,command:(...args)=>commands.push(args),controls(){},
   PipNcPermissions:{native:view=>view.controller.ui_version===12}};
 const ack=source.slice(source.indexOf('function coreAcknowledgement('),source.indexOf('window.PipNcControlGate='));
 runInNewContext(ack+source.slice(source.indexOf('$("recover").onclick ='),source.indexOf('all("[data-action]")')),context);
 button.onclick();assert.deepEqual(commands,[['recover']]);assert.equal(context.statusError,null);
 context.state.controller.ui_version=12;button.onclick();assert.equal(commands.length,1);
 context.state.controller.core_ack_id=42;button.onclick();
 assert.equal(commands[1][0],'event_ack');assert.equal(commands[1][1].event_id,42);
 button.disabled=true;button.onclick();assert.equal(commands.length,2);
 button.disabled=false;button.hidden=true;button.onclick();assert.equal(commands.length,2);
});
console.log(`${count} control gesture fall-through tests passed.`);
