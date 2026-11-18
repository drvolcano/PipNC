import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {collect,pageHarness,snapshot,value} from './helpers/diagnostic-dom.mjs';
const css=name=>readFileSync(new URL('../../src/frontend/'+name,import.meta.url),'utf8');
const rules=(text,selector)=>Array.from(text.matchAll(/([^{}]+)\{([^{}]*)\}/g)).filter(match=>match[1].split(',').map(s=>s.trim()).includes(selector)).map(match=>match[2]).join(';');
// These are source/DOM contracts. Actual browser rectangle comparison is separate QA.
test('program and connection status use the one existing header field',()=>{
 const panel=css('panel.js'),html=css('panel.html'),pages=css('pages.css'),code=css('pages/programs/page.js');
 assert.doesNotMatch(html+pages,/program-global|connection-toast/);
 assert.doesNotMatch(code,/id="program-(?:status|time|notice)"/);
 assert.match(html,/<span id="message" role="status"/);
 assert.match(panel,/Kein Ablauf aktiv/);
});
test('CORE hosts/events and maintenance feedback reserve scrollable surfaces independent of counts or text',()=>{
 const text=css('pages/core/style.css');
 for(const selector of ['.core-connection-list','.core-connection','#maintenance-status','#maintenance-feedback']){
  const declarations=rules(text,selector);assert.match(declarations,/block-size:[\d.]+(?:rem|em)/,selector);assert.match(declarations,/overflow:(?:auto|hidden)/,selector);
 }
 const code=css('pages/core/page.js'),{root,context}=pageHarness(code,'core-view'),api=context.window.PipNcCore,state=snapshot();
 api.update(state);const table=root.querySelector('.core-conditions');const tree=collect(table);
 state.controller.core_status_bits=0x33;api.update(state);
 assert.deepEqual(collect(table),tree);assert.equal(tree.filter(node=>node.tagName==='tr').length,5);
});
test('CORE axis rows reserve their height and columns even when fresh machine values become null',()=>{
 const text=css('pages/core/style.css');for(const selector of ['.core-columns .cat-row','.core-overview .cat-row']){
  const declarations=rules(text,selector);assert.match(declarations,/block-size:3\.5em/);assert.match(declarations,/max-block-size:3\.5em/);assert.match(declarations,/grid-template-columns:minmax\(0,1fr\) minmax\(0,1fr\)/);assert.match(declarations,/overflow:hidden/);
 }
 const {root,context}=pageHarness(css('pages/core/page.js'),'core-view'),api=context.window.PipNcCore,state=snapshot();api.update(state);const tree=collect(root);
 for(const axis of Object.values(state.core.axes))for(const key of Object.keys(axis))axis[key]=null;api.update(state);
 assert.deepEqual(collect(root),tree);assert.equal(value(root,'Maschinenposition · aus Schrittzähler'),'—');assert.equal(value(root,'Geladene MAN-Beschleunigung'),'—');
});
