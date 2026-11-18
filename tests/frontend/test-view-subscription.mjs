import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext} from 'node:vm';
import {test} from 'node:test';
const source=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');
function harness(){
  const context=createContext({});runInContext(source.slice(source.indexOf('function createConnectionNotice('),source.indexOf('const connectionNotice=')),context);
  let now=0,serial=0,hidden=false,shown=false;const timers=new Map(),sends=[],pictures=[];
  const toast=context.createConnectionNotice({timer(fn,ms){const id=++serial;timers.set(id,{fn,at:now+ms});return id;},clearTimer:id=>timers.delete(id),visible:()=>!hidden,paint(value){shown=value;pictures.push(value);}});
  const views=context.createDiagnosticViews({send:(attempt,message)=>sends.push({attempt,message:JSON.parse(JSON.stringify(message))})});
  const attempt={name:'current'},epoch='A';
  const echo=(page,id)=>({controller:{epoch,view:page,view_id:id},ethercat:{slaves:[]},core:{fresh:true}});
  return {context,toast,views,sends,timers,pictures,attempt,epoch,echo,shown:()=>shown,
    hidden(value){hidden=value;toast.refresh();},
    tick(ms){const end=now+ms;for(;;){const next=[...timers.entries()].sort((a,b)=>a[1].at-b[1].at)[0];if(!next||next[1].at>end)break;timers.delete(next[0]);now=next[1].at;next[1].fn();}now=end;}};
}
test('a page change can wait for data without posting a machine status',()=>{
  const h=harness();h.views.select('cat',h.attempt,h.epoch,true);
  assert.deepEqual(h.sends[0].message,{type:'view',page:'cat',view_id:1,controller_epoch:'A'});
  h.tick(1000);
  assert.equal(h.views.matches('cat',h.echo('cat',0),h.attempt),false);
  assert.equal(h.views.matches('cat',h.echo('cat',1),h.attempt),true);
  assert.equal(h.toast.text(),'');assert.equal(h.toast.transportFresh(),true);assert.deepEqual(h.pictures,[]);
});
test('CAT→CORE→CAT rejects an older same-page payload and does not replay queued selections',()=>{
  const h=harness();for(const page of ['cat','core','cat'])h.views.select(page,h.attempt,h.epoch,true);
  assert.deepEqual(h.sends.map(s=>s.message.view_id),[1,2,3]);
  assert.equal(h.views.matches('cat',h.echo('cat',1),h.attempt),false);
  assert.equal(h.views.matches('cat',h.echo('cat',3),h.attempt),true);
  h.views.select('cat',h.attempt,h.epoch,true);assert.equal(h.sends.length,3);
});
test('loading and cancelling a view leaves the real connection notice independent',()=>{
  const h=harness();h.views.select('code',h.attempt,h.epoch,true);h.views.select('none',h.attempt,h.epoch,true);
  h.tick(500);assert.equal(h.shown(),false);
  h.toast.set(true);h.tick(99);assert.equal(h.shown(),false);h.tick(1);assert.equal(h.toast.text(),'Verbinde …');
  h.views.select('par',h.attempt,h.epoch,true);h.views.reset();h.tick(500);assert.equal(h.toast.text(),'Verbinde …');
  h.hidden(true);assert.equal(h.shown(),false);h.hidden(false);h.tick(100);assert.equal(h.shown(),true);
  h.toast.set(false);h.tick(500);assert.equal(h.shown(),false);
  for(let i=0;i<50;i++){h.tick(50);h.toast.set(false);}assert.equal(h.shown(),false);
});
test('a new connection and controller epoch cannot adopt an obsolete display context',()=>{
  const h=harness();h.views.select('core',h.attempt,h.epoch,true);
  h.views.reset();assert.equal(h.views.matches('core',h.echo('core',1),h.attempt),false);
  const next={name:'reconnected'};h.views.select('core',next,'B',true);
  assert.equal(h.views.matches('core',h.echo('core',1),h.attempt),false);
  assert.equal(h.views.matches('core',{...h.echo('core',2),controller:{epoch:'B',view:'core',view_id:2}},next),true);
  assert.ok(h.sends.every(s=>s.message.type==='view'));assert.equal(h.sends.length,2);
});
test('jitter cannot dismiss the toast or restore the Online label before continuous500ms recovery',()=>{
  const h=harness();h.toast.set(true);h.tick(100);assert.equal(h.shown(),true);assert.equal(h.toast.transportFresh(),false);
  h.toast.set(false);const old=[...h.timers.values()].map(t=>t.fn);h.tick(499);
  assert.equal(h.shown(),true);assert.equal(h.toast.transportFresh(),false);
  h.toast.set(true);for(const callback of old)callback();assert.equal(h.toast.transportFresh(),false);assert.equal(h.shown(),true);
  for(let i=0;i<5;i++){h.toast.set(false);h.tick(240);h.toast.set(true);h.tick(40);assert.equal(h.shown(),true);assert.equal(h.toast.transportFresh(),false);}
  h.toast.set(false);h.tick(499);assert.equal(h.shown(),true);h.tick(1);assert.equal(h.shown(),false);assert.equal(h.toast.transportFresh(),true);
  assert.deepEqual(h.pictures,[true,false],'single fresh frames never hide and reshow the toast');
});
test('reset invalidates pending connection notices and recovery callbacks',()=>{
  const h=harness();h.toast.set(true);
  const started=[...h.timers.values()].map(t=>t.fn);h.toast.reset();
  for(const callback of started)callback();h.tick(1000);assert.equal(h.toast.text(),'');
  h.toast.set(true);h.tick(100);h.toast.set(false);
  const recovery=[...h.timers.values()].map(t=>t.fn);h.toast.reset();
  for(const callback of recovery)callback();h.tick(1000);assert.equal(h.toast.text(),'');assert.equal(h.toast.transportFresh(),false);
});
test('the actual page mapping gives every page the base, and orders current view selection before CODE activation',()=>{
  const sent=[],context=createContext({document:{hidden:false},activePage:'manual',socket:{},controllerEpoch:'A',state:{mode:'live',controller:{runtime:'esp32-p4',ui_version:7}},readyMode:'live:A:7',isConnected:()=>true,
    diagnosticViews:{select:(...args)=>sent.push(args)}});
  runInContext(source.slice(source.indexOf('function syncDiagnosticView('),source.indexOf('function diagnosticViewMatches(')),context);
  for(const version of [7,8,9,10,11,12])for(const [page,expected] of [['manual','none'],['touch','none'],['help','none'],['programs','none'],['memory','pos'],['gcode','code'],['tools','tools'],['settings','par'],['diagnostic','cat'],['core','core']]){
    context.state.controller.ui_version=version;context.readyMode='live:A:'+version;
    context.activePage=page;context.syncDiagnosticView();assert.equal(sent.at(-1)[0],expected);assert.equal(sent.at(-1)[3],true);
  }
  context.state.controller.ui_version=13;context.readyMode='live:A:13';context.syncDiagnosticView();assert.equal(sent.at(-1)[3],false,'unknown future versions cannot subscribe');
  context.state.controller.ui_version=8;context.readyMode='live:A:8';
  context.document.hidden=true;context.syncDiagnosticView();assert.equal(sent.at(-1)[0],'none');
  const change=source.slice(source.indexOf('function setView('),source.indexOf('const navigationItems='));
  assert.ok(change.indexOf('syncDiagnosticView()')<change.indexOf('PipNcPrograms?.updateState'));
  assert.ok(change.indexOf('PipNcPrograms?.updateState')<change.indexOf('PipNcPrograms?.viewChanged'));
  const html=readFileSync(new URL('../../src/frontend/panel.html',import.meta.url),'utf8');
  assert.doesNotMatch(html,/connection-toast/);
  assert.match(source,/paint:\(\)=>renderStatus\(\)/);
});
