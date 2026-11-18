// Pure duration presentation; no DOM, network, packages or machine commands.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {runInNewContext,Script} from 'node:vm';
import {createContext} from 'node:vm';
import {installStatusText} from './helpers/status-text.mjs';
const source=readFileSync(new URL('../../src/frontend/pages/programs/page.js',import.meta.url),'utf8');
const sandbox={window:{}};
new Script(source);
runInNewContext(source.slice(0,source.indexOf('// Geometry stays independent')),sandbox);
const {format,describe}=sandbox.window.PipNcRuntime;
const plain=value=>JSON.parse(JSON.stringify(value));
const full={total_seconds:765,known_seconds:765,feed_seconds:720,rapid_seconds:40,dwell_seconds:5,
  unknown_motion_count:0,manual_tool_changes:0,model:'constant_speed',notes:[]};
let count=0;
const test=(name,run)=>{try{run();count++;}catch(error){error.message=name+': '+error.message;throw error;}};

test('short positive moves do not misleadingly round to zero',()=>assert.equal(format(.01),'< 1 s'));
test('rounding carries seconds into the next minute',()=>assert.equal(format(59.6),'1 min 00 s'));
test('rounding carries minutes into hours',()=>assert.equal(format(3599.6),'1 h 00 min'));
test('long programs remain readable without days or fractional seconds',()=>assert.equal(format(26*3600+7*60),'26 h 07 min'));
test('zero is a real zero only when provided',()=>assert.equal(format(0),'0 s'));
test('unknown and malformed seconds never become zero',()=>{
  for(const value of [null,undefined,NaN,Infinity,-1,'60'])assert.equal(format(value),'offen');
});
test('nominal runtime is prominent and decomposed consistently',()=>{
  const result=describe(full);
  assert.equal(result.label,'Fahrzeit ca.');assert.equal(result.value,'12 min 45 s');
  assert.deepEqual(plain(result.breakdown),['Vorschub 12 min 00 s','Eilgang 40 s','Verweilen 5 s']);
  assert.equal(result.incomplete,false);assert.match(result.assumptions,/Ohne Rampen und Bedienpausen/);
});
test('missing rapid speed shows only an explicitly partial time',()=>{
  const result=describe({...full,total_seconds:null,known_seconds:725,rapid_seconds:null,unknown_motion_count:3});
  assert.equal(result.label,'Teilzeit ca.');assert.equal(result.value,'12 min 05 s');assert.equal(result.incomplete,true);
  assert.deepEqual(plain(result.notes),['Eilgangzeit offen']);
});
test('all movement time unknown stays open rather than claiming zero',()=>{
  assert.equal(describe({...full,total_seconds:null,known_seconds:0,feed_seconds:0,rapid_seconds:null,dwell_seconds:0,unknown_motion_count:1}).value,'offen');
});
test('manual tool changes keep known drive time and expose unknown human duration',()=>{
  const result=describe({...full,manual_tool_changes:2});
  assert.equal(result.value,'12 min 45 s');assert.deepEqual(plain(result.notes),['+ 2 Werkzeugwechsel · Dauer offen']);
});
test('M0 stops keep known drive time and show unknown operator duration separately',()=>{
  for(const count of [1,3]){
    const result=describe({...full,manual_stops:count});
    assert.equal(result.value,'12 min 45 s');assert.deepEqual(plain(result.notes),[`+ ${count} Programmhalt${count===1?'':'e'} · Dauer offen`]);
  }
});
test('feed limiting is disclosed without inventing extra time in the UI',()=>{
  const result=describe({...full,feed_limited_count:4});
  assert.equal(result.value,'12 min 45 s');assert.match(result.notes.join(' '),/Maschinenlimit/);
});
test('old server response does not invent a runtime from path length',()=>{
  const result=describe(undefined);
  assert.equal(result.value,'nicht verfügbar');assert.equal(result.incomplete,true);assert.match(result.notes[0],/neu prüfen/);
});
test('unknown movement defeats an inconsistent complete total',()=>{
  const result=describe({...full,unknown_motion_count:1});
  assert.equal(result.label,'Teilzeit ca.');assert.equal(result.incomplete,true);
});
test('backend notes remain plain explanatory text in the tooltip',()=>{
  assert.equal(describe({...full,notes:['Nur nominal.',null,42]}).tooltip,'Ohne Rampen und Bedienpausen\nNur nominal.');
});
test('formatting never changes the backend estimate',()=>{
  const estimate={...full,notes:['A']},before=JSON.stringify(estimate);describe(estimate);assert.equal(JSON.stringify(estimate),before);
});
export {count};
test('typed duration notes use the central catalog while legacy strings and all numeric estimates remain unchanged',()=>{
 const c=createContext({window:{}});installStatusText(c);runInNewContext(source.slice(0,source.indexOf('// Geometry stays independent')),c);
 const estimate={...full,note_codes:[{id:30300,params:{}},{id:30304,params:{}}],notes:['must not render a backend prose fallback']},before=structuredClone(estimate);
 const described=c.window.PipNcRuntime.describe(estimate);assert.match(described.tooltip,/Nominelle Zeit ohne Rampen und Bedienpausen; nicht gemessen/);assert.match(described.tooltip,/Dauer manueller Werkzeugwechsel unbekannt/);assert.doesNotMatch(described.tooltip,/backend prose/);assert.equal(described.value,'12 min 45 s');assert.deepEqual(estimate,before);
 assert.ok(describe({...full,notes:['Legacy exact text']}).tooltip.includes('Legacy exact text'));
});
console.log(`${count} runtime presentation tests passed.`);
