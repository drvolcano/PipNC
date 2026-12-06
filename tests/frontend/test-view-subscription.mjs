import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext} from 'node:vm';
import {test} from 'node:test';
const source=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');
function harness(){
  const context=createContext({});runInContext(source.slice(source.indexOf('function createDiagnosticViews('),source.indexOf('const diagnosticViews=')),context);
  const sends=[];
  const views=context.createDiagnosticViews({send:(attempt,message)=>sends.push(JSON.parse(JSON.stringify(message)))});
  const attempt={name:'current'},epoch='A';
  const echo=(page,id)=>({controller:{epoch,view:page,view_id:id},ethercat:{slaves:[]},core:{fresh:true}});
  return {views,sends,attempt,epoch,echo};
}
test('only an exact subscription echo exposes the requested view',()=>{
  const h=harness();h.views.select('cat',h.attempt,h.epoch,true);
  assert.deepEqual(h.sends[0],{type:'view',page:'cat',view_id:1,controller_epoch:'A'});
  assert.equal(h.views.matches('cat',h.echo('cat',0),h.attempt),false);
  assert.equal(h.views.matches('cat',h.echo('cat',1),h.attempt),true);
});
test('CAT→CORE→CAT rejects an older same-page payload and does not replay queued selections',()=>{
  const h=harness();for(const page of ['cat','core','cat'])h.views.select(page,h.attempt,h.epoch,true);
  assert.deepEqual(h.sends.map(s=>s.view_id),[1,2,3]);
  assert.equal(h.views.matches('cat',h.echo('cat',1),h.attempt),false);
  assert.equal(h.views.matches('cat',h.echo('cat',3),h.attempt),true);
  h.views.select('cat',h.attempt,h.epoch,true);assert.equal(h.sends.length,3);
});
test('a new connection and controller epoch cannot adopt an obsolete display context',()=>{
  const h=harness();h.views.select('core',h.attempt,h.epoch,true);
  h.views.reset();assert.equal(h.views.matches('core',h.echo('core',1),h.attempt),false);
  const next={name:'reconnected'};h.views.select('core',next,'B',true);
  assert.equal(h.views.matches('core',h.echo('core',1),h.attempt),false);
  assert.equal(h.views.matches('core',{...h.echo('core',2),controller:{epoch:'B',view:'core',view_id:2}},next),true);
  assert.ok(h.sends.every(s=>s.type==='view'));assert.equal(h.sends.length,2);
});
test('the actual page mapping gives every page the base, and orders current view selection before CODE activation',()=>{
  const sent=[],context=createContext({document:{hidden:false},activePage:'manual',socket:{},controllerEpoch:'A',state:{mode:'live',controller:{runtime:'esp32-p4',ui_version:7}},readyMode:'live:A:7',isConnected:()=>true,
    diagnosticViews:{select:(...args)=>sent.push(args)}});
  runInContext(source.slice(source.indexOf('function syncDiagnosticView('),source.indexOf('function diagnosticViewMatches(')),context);
  for(const version of [7,8,9,10,11,12])for(const [page,expected] of [['manual','none'],['touch','none'],['help','none'],['programs','none'],['memory','pos'],['gcode','code'],['files','none'],['tools','tools'],['settings','par'],['diagnostic','cat'],['core','core']]){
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
  assert.doesNotMatch(source,/Ansicht wird geladen/);
});
