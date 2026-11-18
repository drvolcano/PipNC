import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {createContext,runInContext} from 'node:vm';
import {test} from 'node:test';
const source=readFileSync(new URL('../../src/frontend/pages/tools/page.js',import.meta.url),'utf8');
const settle=async()=>{for(let i=0;i<4;i++)await Promise.resolve();};
function harness(reject=false,initial={revision:'real-revision',selected_tool:null,tools:[]},saveReply=null){
  const nodes=new Map(),calls=[],writes=[];
  const node=()=>{const classes=new Set();return {children:[],dataset:{},value:'',textContent:'',handlers:new Map(),classList:{toggle(name,on){on?classes.add(name):classes.delete(name);},contains:name=>classes.has(name)},setAttribute(){},addEventListener(name,fn){this.handlers.set(name,fn);},
    append(...items){this.children.push(...items);},replaceChildren(...items){this.children=items;},querySelectorAll(){return [];},focus(){},select(){}};};
  const get=id=>{if(!nodes.has(id))nodes.set(id,node());return nodes.get(id);};
  const context=createContext({window:{dispatchEvent(){}},document:{getElementById:get,createElement:node},CustomEvent:class{}});
  runInContext(source,context);const ui=context.window.PipNcTools;
  get('tools-form').querySelectorAll=selector=>selector==='input'?['number','name','diameter','diameter_correction'].map(name=>get('tool-'+name)):[];
  ui.init({request:async(action,data)=>{calls.push(action);if(reject)throw Error('Dateikanal belegt.');if(data){writes.push(JSON.parse(JSON.stringify(data)));return saveReply?saveReply(data):{...JSON.parse(JSON.stringify(data)),revision:'saved-revision'};}return structuredClone(initial);}});
  return {ui,calls,writes,get};
}
test('first TOOL read requires its confirmed view, then loads exactly once without a timer retry',async()=>{
  const h=harness(),waiting={connected:true,canSave:false,readReady:false};
  for(let i=0;i<10;i++){h.ui.update(waiting);h.ui.open();}await settle();assert.equal(h.calls.length,0);assert.equal(h.get('tools-reload').disabled,true);
  h.ui.update({...waiting,readReady:true});await settle();assert.deepEqual(h.calls,['tools_read']);assert.equal(h.ui.snapshot().revision,'real-revision');
  for(let i=0;i<10;i++){h.ui.update({...waiting,readReady:true});h.ui.open();}await settle();assert.equal(h.calls.length,1);
});
test('a real TOOL read failure remains visible and readiness changes do not retry it',async()=>{
  const h=harness(true),waiting={connected:true,canSave:false,readReady:false};
  h.ui.update(waiting);h.ui.open();assert.equal(h.calls.length,0);h.ui.update({...waiting,readReady:true});await settle();
  for(let i=0;i<10;i++)h.ui.update({...waiting,readReady:!!(i%2)});await settle();
  assert.deepEqual(h.calls,['tools_read']);assert.match(h.get('tools-feedback').textContent,/belegt/);assert.equal(h.ui.snapshot(),null);
});
test('TOOL exposes dirty state only to the shared status line and preserves the saved selection/diameter context',async()=>{
  const original={revision:'tool-r1',selected_tool:7,tools:[{number:7,name:'Fräser',diameter:3.5,diameter_correction:.25,effective_diameter:3.75}]};
  const h=harness(false,original);h.ui.update({connected:true,canSave:true,readReady:true});await settle();
  assert.equal(h.get('tools-status').textContent,'');
  assert.match(h.get('tools-view').innerHTML,/<div class="button-row"><button id="tools-reload" type="button">Neu laden<\/button><button id="tools-revert"[^>]*>Verwerfen<\/button><button id="tools-save"[^>]*>Speichern<\/button><\/div>/);
  assert.doesNotMatch(source,/tools-selection|Für Programme:/);assert.equal(h.get('tools-list').children[0].children[3].textContent,'●');assert.deepEqual(JSON.parse(JSON.stringify(h.ui.snapshot())),original);
  h.get('tool-diameter_correction').value='0.5';h.get('tool-diameter_correction').handlers.get('input')({target:h.get('tool-diameter_correction')});
  assert.equal(h.get('tools-status').textContent,'');assert.equal(h.get('tools-status').classList.contains('unsaved-warning'),false);
  assert.equal(h.get('tools-feedback').textContent,'');assert.equal(h.get('tools-feedback').classList.contains('unsaved-warning'),false);
  assert.equal(h.get('tools-list').children[0].children[3].textContent,'●');assert.equal(h.get('tool-effective').textContent,'Ø 4 mm');
  assert.equal(h.ui.hasChanges(),true);assert.deepEqual(JSON.parse(JSON.stringify(h.ui.snapshot())),original,'an unsaved diameter cannot replace the saved compile snapshot/revision');
  await h.get('tools-form').onsubmit({preventDefault(){}});assert.equal(h.writes[0].revision,'tool-r1');assert.equal(h.writes[0].selected_tool,7);assert.equal(h.writes[0].tools[0].diameter_correction,.5);
  assert.equal(h.ui.hasChanges(),false);assert.equal(h.get('tools-status').classList.contains('unsaved-warning'),false);
  h.get('tool-free').onclick();assert.equal(h.get('tools-list').children[0].children[3].textContent,'');assert.equal(h.get('tools-feedback').textContent,'');assert.equal(h.ui.snapshot().selected_tool,7,'a pending selection edit does not silently change native compile identity');
});
test('TOOL fields, additions and selection remain local drafts while native service work blocks saving',async()=>{
  const original={revision:'tool-r1',selected_tool:7,tools:[{number:7,name:'Fräser',diameter:3.5,diameter_correction:.25,effective_diameter:3.75}]};
  const h=harness(false,original),connection={connected:true,canEdit:true,canSave:false,readReady:true};
  h.ui.update(connection);await settle();assert.equal(h.get('tool-diameter').disabled,false);assert.equal(h.get('tools-add').disabled,false);assert.equal(h.get('tools-readonly').hidden,true);
  h.get('tool-diameter_correction').value='0.50000';h.get('tool-diameter_correction').handlers.get('input')({target:h.get('tool-diameter_correction')});
  h.get('tools-add').onclick();assert.equal(h.get('tools-list').children.length,2);assert.equal(h.get('tool-remove').disabled,false);h.get('tool-remove').onclick();assert.equal(h.get('tools-list').children.length,1);
  h.get('tool-free').onclick();assert.equal(h.get('tool-use').disabled,false);assert.equal(h.get('tools-list').children[0].children[3].textContent,'');
  for(const canSave of [false,true,false,true,false]){
    h.ui.update({...connection,canSave});assert.equal(h.get('tool-diameter_correction').disabled,false);assert.equal(h.get('tool-diameter_correction').value,'0.50000');
    assert.equal(h.get('tools-save').disabled,!canSave);assert.deepEqual(h.calls,['tools_read']);
  }
  assert.deepEqual(JSON.parse(JSON.stringify(h.ui.snapshot())),original,'draft selection and diameter cannot replace the saved compiler context');
  await h.get('tools-form').onsubmit({preventDefault(){}});assert.equal(h.writes.length,0);
  h.ui.update({...connection,canSave:true});await settle();assert.equal(h.writes.length,0,'there is no saved-write replay on permission recovery');
  await h.get('tools-form').onsubmit({preventDefault(){}});assert.equal(h.writes.length,1);assert.equal(h.writes[0].revision,original.revision);assert.equal(h.writes[0].selected_tool,null);assert.equal(h.writes[0].tools[0].diameter_correction,.5);
});
test('TOOL edit admission preserves owner/disconnect/epoch guards and the legacy canSave fallback',async()=>{
  const original={revision:'tool-r1',selected_tool:7,tools:[{number:7,name:'Fräser',diameter:3.5,diameter_correction:.25,effective_diameter:3.75}]};
  const h=harness(false,original),connection={connected:true,canEdit:true,canSave:false,readReady:true};h.ui.update(connection);await settle();
  h.get('tool-diameter').value='4.00000';h.get('tool-diameter').handlers.get('input')({target:h.get('tool-diameter')});
  for(const changes of [{canEdit:false},{connected:false},{canEdit:undefined}]){
    h.ui.update({...connection,...changes});assert.equal(h.get('tool-diameter').disabled,true);assert.equal(h.get('tools-add').disabled,true);assert.equal(h.get('tool-remove').disabled,true);assert.equal(h.get('tool-use').disabled,true);
    assert.equal(h.get('tools-save').disabled,true);assert.equal(h.get('tool-diameter').value,'4.00000');await h.get('tools-form').onsubmit({preventDefault(){}});assert.equal(h.writes.length,0);
  }
  h.ui.update(connection);assert.equal(h.get('tool-diameter').disabled,false);
  h.ui.invalidateController();h.ui.update({...connection,canSave:true});await settle();await h.get('tools-form').onsubmit({preventDefault(){}});
  assert.equal(h.get('tool-diameter').value,'4.00000');assert.equal(h.get('tool-diameter').disabled,true);assert.equal(h.ui.hasChanges(),true);assert.equal(h.calls.length,1);assert.equal(h.writes.length,0);assert.equal(h.ui.snapshot(),null);
});
const toolRecord={revision:'r1',selected_tool:7,tools:[{number:7,name:'Fräser',diameter:3.5,diameter_correction:.25,effective_diameter:3.75}]};
function editTool(h,value){h.get('tool-diameter').value=value;h.get('tool-diameter').handlers.get('input')({target:h.get('tool-diameter')});}
test('exact dispatched TOOL save receipts survive coordinate epoch invalidation without adopting an old table or losing newer drafts',async()=>{
  for(const newerDraft of [false,true]){
    let resolve;const pending=new Promise(done=>resolve=done);const h=harness(false,toolRecord,()=>pending),view={connected:true,canSave:true,canEdit:true,nativePolicy:true,readReady:true};
    h.ui.update(view);await settle();editTool(h,'4');const saving=h.get('tools-form').onsubmit({preventDefault(){}});const sent=h.writes[0];
    h.ui.invalidateController();h.ui.update({...view,canSave:false,readReady:false});if(newerDraft)editTool(h,'5');
    resolve({...sent,revision:'r2',commit:{committed:true,cleanup_required:false,message:null}});await saving;
    assert.equal(h.ui.snapshot(),null,'no table from the old epoch becomes a compiler snapshot');assert.equal(h.ui.hasChanges(),newerDraft);
    assert.equal(h.get('tools-feedback').classList.contains('tool-error'),false);assert.equal(h.calls.filter(a=>a==='tools_save').length,1);
    assert.equal(h.get('tool-diameter').value,newerDraft?'5':'4');assert.equal(h.get('tools-save').disabled,true);
  }
});
test('a real TOOL disconnect still invalidates the reply and cannot restore a saved table or trigger a retry',async()=>{
  let resolve;const pending=new Promise(done=>resolve=done),h=harness(false,toolRecord,()=>pending),view={connected:true,canSave:true,canEdit:true,readReady:true};
  h.ui.update(view);await settle();editTool(h,'4');const saving=h.get('tools-form').onsubmit({preventDefault(){}}),sent=h.writes[0];
  h.ui.update({...view,connected:false});h.ui.invalidateController();resolve({...sent,revision:'r2',commit:{committed:true,cleanup_required:false,message:null}});await saving;
  assert.equal(h.ui.snapshot(),null);assert.equal(h.ui.hasChanges(),true);assert.match(h.get('tools-feedback').textContent,/Verbindungswechsel/);assert.equal(h.calls.filter(a=>a==='tools_save').length,1);
});
test('TOOL compile snapshots never contain commit metadata and cleanup commits remain factual success',async()=>{
  const h=harness(false,toolRecord,data=>({...data,revision:'r2',commit:{committed:true,cleanup_required:true,message:{id:9010,params:{}}}}));
  h.ui.update({connected:true,canSave:true,canEdit:true,nativePolicy:true,readReady:true});await settle();editTool(h,'4');await h.get('tools-form').onsubmit({preventDefault(){}});
  assert.equal(h.ui.hasChanges(),false);assert.equal(h.get('tools-feedback').textContent,'');assert.equal(Object.hasOwn(h.ui.snapshot(),'commit'),false);
});
test('the actual native canonical T-number ordering is accepted without treating a committed table as a failed save',async()=>{
 const initial={revision:'r1',selected_tool:7,tools:[{number:7,name:'Sieben',diameter:4,diameter_correction:0},{number:1,name:'Eins',diameter:2,diameter_correction:0}]};
 const h=harness(false,initial,data=>({...data,tools:[...data.tools].sort((a,b)=>a.number-b.number),revision:'r2',commit:{committed:true,cleanup_required:false,message:null}}));
 h.ui.update({connected:true,canEdit:true,canSave:true,nativePolicy:true,readReady:true});await settle();editTool(h,'5');await h.get('tools-form').onsubmit({preventDefault(){}});
 assert.equal(h.ui.hasChanges(),false);assert.equal(h.get('tools-feedback').textContent,'');assert.deepEqual(Array.from(h.ui.snapshot().tools,row=>row.number),[1,7]);assert.equal(h.writes[0].tools[0].number,7,'comparison does not mutate submitted draft order');
});
