import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {collect,pageHarness,snapshot,value} from './helpers/diagnostic-dom.mjs';
const css=name=>readFileSync(new URL('../../src/frontend/'+name,import.meta.url),'utf8');
const rules=(text,selector)=>Array.from(text.matchAll(/([^{}]+)\{([^{}]*)\}/g)).filter(match=>match[1].split(',').map(s=>s.trim()).includes(selector)).map(match=>match[2]).join(';');
// These are source/DOM contracts. Actual browser rectangle comparison is separate QA.
test('global run strip and CAT summary reserve constant surfaces instead of hiding on ambient status',()=>{
 const panel=css('panel.js'),html=css('panel.html'),pages=css('pages.css'),cat=css('pages/ethercat/style.css');
 assert.match(rules(pages,'#program-global'),/height:36px/);assert.match(rules(pages,'#program-global'),/overflow:hidden/);
 assert.doesNotMatch(panel,/run\.hidden\s*=/);assert.match(html,/<button[^>]+id="program-global"[^>]+disabled[^>]*>/);
 assert.match(rules(cat,'.cat-summary'),/block-size:3em/);assert.match(rules(cat,'.cat-summary'),/overflow:auto/);
});
test('CORE hosts/events and maintenance feedback reserve scrollable surfaces independent of counts or text',()=>{
 const text=css('pages/core/style.css');
 for(const selector of ['.core-event-list','.core-connection-list','.core-event','.core-connection','#maintenance-status','#maintenance-feedback']){
  const declarations=rules(text,selector);assert.match(declarations,/block-size:[\d.]+(?:rem|em)/,selector);assert.match(declarations,/overflow:(?:auto|hidden)/,selector);
 }
 const code=css('pages/core/page.js'),{root,context}=pageHarness(code,'core-view'),api=context.window.PipNcCore,state=snapshot();
 state.core.events=[{id:1,kind:'boot',code:1,pending:true,requires_ack:false,can_ack:false}];api.update(state);const button=root.querySelector('.core-event-ack');assert.equal(button.style.visibility,'hidden');assert.notEqual(button.hidden,true,'non-ACK space remains reserved');
 state.core.events[0].requires_ack=true;api.update(state);assert.equal(button.style.visibility,'visible');assert.equal(button.disabled,true);
});
test('CORE axis rows reserve their height and columns even when fresh machine values become null',()=>{
 const text=css('pages/core/style.css');for(const selector of ['.core-columns .cat-row','.core-overview .cat-row']){
  const declarations=rules(text,selector);assert.match(declarations,/block-size:3\.5em/);assert.match(declarations,/max-block-size:3\.5em/);assert.match(declarations,/grid-template-columns:minmax\(0,1fr\) minmax\(0,1fr\)/);assert.match(declarations,/overflow:hidden/);
 }
 const {root,context}=pageHarness(css('pages/core/page.js'),'core-view'),api=context.window.PipNcCore,state=snapshot();api.update(state);const tree=collect(root);
 for(const axis of Object.values(state.core.axes))for(const key of Object.keys(axis))axis[key]=null;api.update(state);
 assert.deepEqual(collect(root),tree);assert.equal(value(root,'Maschinenposition · aus Schrittzähler'),'—');assert.equal(value(root,'Geladene MAN-Beschleunigung'),'—');
});
