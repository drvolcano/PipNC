import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {createContext,runInContext} from 'node:vm';

const source=readFileSync(new URL('../../src/frontend/pages/settings/page.js',import.meta.url),'utf8');
const axes=['X','Y','Z'];
const xyz=value=>Object.fromEntries(axes.map(axis=>[axis,structuredClone(value)]));
class Element{
  constructor(tag='div'){
    this.tag=tag;this.children=[];this.dataset={};this.handlers=new Map();this.value='';this.textContent='';this.disabled=false;this.attributes={};
    const classes=new Set();this.classList={add:x=>classes.add(x),remove:x=>classes.delete(x),contains:x=>classes.has(x),toggle:(x,on)=>on?classes.add(x):classes.delete(x)};
  }
  append(...nodes){this.children.push(...nodes);}
  add(node){this.append(node);}
  replaceChildren(...nodes){this.children=[...nodes];}
  setAttribute(name,value){this.attributes[name]=value;}
  removeAttribute(name){delete this.attributes[name];}
  addEventListener(type,fn){this.handlers.set(type,fn);}
  focus(){this.focused=true;}
  querySelectorAll(selector){
    const match=node=>selector.split(',').some(s=>{
      if(s===node.tag)return true;
      const m=s.match(/^\[data-([a-z]+)(?:="(.*)")?\]$/);
      return m&&m[1] in node.dataset&&(m[2]===undefined||node.dataset[m[1]]===m[2]);
    });
    return this.children.flatMap(node=>[...(match(node)?[node]:[]),...node.querySelectorAll(selector)]);
  }
  querySelector(selector){return this.querySelectorAll(selector)[0]??null;}
}
function record(esp=false){
  const values={pulses_per_revolution:xyz(12800),mm_per_revolution:xyz(10),limits:{X:[0,400],Y:[0,650],Z:[0,125]},home_position:{X:400,Y:0,Z:125},
    homing:{order:['Z','Y','X'],seek_speed:xyz(5),release_speed:xyz(2)}};
  const result={revision:'synthetic-revision',values,active_values:structuredClone(values),restart_required:false};
  if(esp){
    Object.assign(values,{axis_max_speed:{X:100,Y:100,Z:30},axis_acceleration:xyz(20),axis_deceleration:xyz(20)});
    result.supported_paths=Object.keys(values).flatMap(key=>key==='homing'?['homing.order',...axes.flatMap(a=>['homing.seek_speed.'+a,'homing.release_speed.'+a])]:axes.flatMap(a=>key==='limits'?[`limits.${a}.0`,`limits.${a}.1`]:[key+'.'+a]));
    result.readonly_paths=['homing.order',...axes.map(a=>'pulses_per_revolution.'+a)];
  }else Object.assign(values,{max_speed:100,acceleration:20,touch:{filter_ms:10,acceleration:100,deceleration:100,coast_seconds:1.5},probing:{rapid_speed:5,contact_speed:1,release_speed:2},positions:{probe:{X:1,Y:2,rapid_approach_z:3},park:{X:200,Y:300,Z:125},tool_change:{X:300,Y:400,Z:125}}});
  return result;
}
const settle=async()=>{for(let i=0;i<4;i++)await Promise.resolve();};
async function harness(data,handler,connection={connected:true,canSave:true,controllerId:'ethercat'}){
  const ids=Object.fromEntries(['settings-fields','settings-feedback','settings-save','settings-revert','settings-reload','settings-status','settings-form','settings-navigation-layout','settings-detail-title','settings-back','settings-machine-toolbar','settings-group-network','settings-network-tab','network-fields','network-hostname','network-mode','network-ssid','network-password','network-replace-password','network-password-row','network-load','network-save','network-status'].map(id=>[id,new Element()]));
  ids['settings-navigation-layout'].dataset.detailOpen='false';
  ids['settings-group-appearance']=new Element();ids['settings-group-appearance'].hidden=true;
  const tabs=['axes','homing','probing','positions','touch','network','appearance'].map((tab,i)=>{const node=new Element('button');node.dataset.settingsTab=tab;const label=new Element('strong');label.textContent=['Achsen','Referenz','Antasten','Positionen','Touch','Netzwerk','Oberfläche'][i];node.append(label);return node;});
  ids['settings-appearance-tab']=tabs.at(-1);
  const calls=[],groups=[];
  const context=createContext({window:{},document:{getElementById:id=>ids[id],createElement:tag=>new Element(tag),querySelectorAll:()=>tabs},Option:function(text,value){const o=new Element('option');o.textContent=text;o.value=value;return o;}});
  runInContext(source,context);const ui=context.window.PipNcSettings;
  ui.init({onGroupChange:group=>groups.push(group),request:async(action,fields)=>{calls.push({action,fields:fields&&JSON.parse(JSON.stringify(fields))});return handler?handler(action,fields):structuredClone(data);}});
  ui.update(connection);ui.open();await settle();
  const input=path=>ids['settings-fields'].querySelector(`[data-path="${path}"]`);
  return {ui,ids,calls,groups,input,tabs,edit(path,value){const node=input(path);assert.ok(node,path);node.value=value;node.handlers.get('input')();},save:()=>ids['settings-form'].onsubmit({preventDefault(){}})};
}

test('first PAR read waits for the confirmed current page without consuming its single attempt',async()=>{
  const waiting={connected:true,canSave:false,controllerId:'ethercat',page:'settings',readReady:false};
  const h=await harness(record(true),null,waiting);assert.equal(h.calls.length,0);assert.equal(h.ids['settings-reload'].disabled,true);
  for(let i=0;i<10;i++)h.ui.update(waiting);h.ui.open();await settle();assert.equal(h.calls.length,0);
  h.ui.update({...waiting,readReady:true});await settle();assert.equal(h.calls.length,1);assert.equal(h.calls[0].action,'settings_read');assert.equal(h.input('axis_max_speed.Z').value,'30');
  for(let i=0;i<10;i++)h.ui.update({...waiting,readReady:true});await settle();assert.equal(h.calls.length,1);
  const html=readFileSync(new URL('../../src/frontend/panel.html',import.meta.url),'utf8');assert.doesNotMatch(html,/Danach neu referenzieren|Änderungen gelten nach Übernahme/);
});
test('a genuine PAR read rejection is factual and is not retried by readiness or state ticks',async()=>{
  const waiting={connected:true,canSave:false,controllerId:'ethercat',page:'settings',readReady:false};
  const h=await harness(record(true),()=>{throw Error('Dateikanal belegt.');},waiting);
  h.ui.update({...waiting,readReady:true});await settle();assert.equal(h.calls.length,1);assert.match(h.ids['settings-feedback'].textContent,/belegt/);
  for(let i=0;i<10;i++)h.ui.update({...waiting,readReady:!!(i%2)});await settle();assert.equal(h.calls.length,1);
});
test('Pi records keep the original scalar fields and fixed EtherCAT geometry',async()=>{
  const h=await harness(record());
  assert.equal(h.input('max_speed').value,'100');assert.equal(h.input('acceleration').value,'20');
  assert.equal(h.input('mm_per_revolution.X').disabled,true);assert.equal(h.input('homing.seek_speed.Z').disabled,true);
  assert.ok(h.input('probing.contact_speed'));assert.ok(h.input('positions.park.Y'));assert.ok(h.input('touch.coast_seconds'));
  assert.equal(h.input('axis_max_speed.Z'),null);
});
test('ESP displays exact per-axis values and only actual Machine.ini fields',async()=>{
  const h=await harness(record(true));
  assert.deepEqual(axes.map(a=>h.input('axis_max_speed.'+a).value),['100','100','30']);
  assert.equal(h.input('max_speed'),null);assert.equal(h.input('acceleration'),null);
  for(const path of ['probing.rapid_speed','positions.park.X','touch.coast_seconds'])assert.equal(h.input(path),null);
  for(const group of ['probing','positions','touch']){
    const node=h.ids['settings-fields'].querySelector(`[data-group="${group}"]`);
    assert.match(node.children[0].textContent,/nicht vorhanden.*nicht gespeichert/);assert.equal(node.querySelectorAll('input').length,0);
  }
  assert.equal(h.input('pulses_per_revolution.X').disabled,true);assert.equal(h.input('homing.order').disabled,true);
  assert.equal(h.input('mm_per_revolution.X').disabled,false);assert.equal(h.input('homing.seek_speed.Z').disabled,false);
});
test('ESP save preserves other axes and sends the exact revision, without inventing unsupported fields',async()=>{
  const original=record(true);const h=await harness(original,async(action,data)=>action==='settings_read'?structuredClone(original):{...structuredClone(original),values:JSON.parse(JSON.stringify(data.values)),active_values:null,pending:true});
  h.edit('axis_max_speed.Z','20,12345');h.edit('axis_deceleration.Y','25.25');await h.save();
  const sent=h.calls.find(call=>call.action==='settings_save').fields;
  assert.deepEqual(sent.values.axis_max_speed,{X:100,Y:100,Z:20.12345});assert.deepEqual(sent.values.axis_deceleration,{X:20,Y:25.25,Z:20});
  assert.equal(sent.revision,'synthetic-revision');assert.equal(sent.values.touch,undefined);assert.equal(sent.values.max_speed,undefined);
  assert.match(h.ids['settings-status'].textContent,/noch nicht übernommen/);assert.doesNotMatch(h.ids['settings-status'].textContent,/entsprechen dem laufenden/);
});
test('permission loss disables save immediately and preserves a dirty ESP draft',async()=>{
  const h=await harness(record(true));h.edit('axis_max_speed.Z','21.12345');
  h.ui.update({connected:true,canSave:false,controllerId:'ethercat'});await h.save();
  assert.equal(h.ids['settings-save'].disabled,true);assert.equal(h.input('axis_max_speed.Z').value,'21.12345');assert.equal(h.ui.hasChanges(),true);
  assert.equal(h.calls.filter(call=>call.action==='settings_save').length,0);
});
test('fresh owned PAR edits survive service-busy save gating without a write or implicit retry',async()=>{
  const original=record(true),connection={connected:true,canEdit:true,canSave:false,controllerId:'ethercat',page:'settings'};
  const h=await harness(original,(action,data)=>action==='settings_read'?structuredClone(original):{...structuredClone(original),values:structuredClone(data.values)},connection);
  const node=h.input('axis_max_speed.Z');assert.equal(node.disabled,false);assert.equal(h.input('pulses_per_revolution.Z').disabled,true);assert.equal(h.input('homing.order').disabled,true);
  assert.doesNotMatch(h.ids['settings-feedback'].textContent,/Nur Anzeige/);
  h.edit('axis_max_speed.Z','21,1234500');
  for(const canSave of [false,true,false,true,false]){
    h.ui.update({...connection,canSave});assert.equal(node.disabled,false);assert.equal(node.value,'21,1234500');
    assert.equal(h.ids['settings-save'].disabled,!canSave);assert.equal(h.calls.length,1);
  }
  await h.save();assert.equal(h.calls.length,1,'a blocked form submission never becomes a queued save');
  h.ui.update({...connection,canSave:true});await settle();assert.equal(h.calls.length,1,'permission recovery does not replay a blocked submit');
  await h.save();assert.equal(h.calls.length,2);assert.equal(h.calls[1].fields.revision,original.revision);assert.equal(h.calls[1].fields.values.axis_max_speed.Z,21.12345);
  assert.equal(h.ui.hasChanges(),false);
});
test('PAR edit permission never overrides disconnect, current-owner loss or an invalidated controller draft',async()=>{
  const connection={connected:true,canEdit:true,canSave:false,controllerId:'ethercat',page:'settings'};
  const h=await harness(record(true),null,connection);h.edit('axis_max_speed.Z','21,1234500');
  for(const changes of [{canEdit:false},{connected:false},{canEdit:false,connected:true}]){
    h.ui.update({...connection,...changes});assert.equal(h.input('axis_max_speed.Z').disabled,true);assert.equal(h.ids['settings-save'].disabled,true);
    assert.equal(h.input('axis_max_speed.Z').value,'21,1234500');await h.save();assert.equal(h.calls.length,1);
  }
  h.ui.update(connection);assert.equal(h.input('axis_max_speed.Z').disabled,false);
  h.ui.invalidateController();h.ui.update({...connection,canSave:true});await h.save();await settle();
  assert.equal(h.input('axis_max_speed.Z').disabled,true);assert.equal(h.input('axis_max_speed.Z').value,'21,1234500');assert.equal(h.ui.hasChanges(),true);assert.equal(h.calls.length,1);
});
test('a rejected parameter mutation keeps the operator draft and concrete error',async()=>{
  const h=await harness(record(true),(action)=>{if(action==='settings_read')return record(true);throw new Error('Master zuerst schließen.');});
  h.edit('axis_max_speed.Z','22.12345');await h.save();
  assert.equal(h.input('axis_max_speed.Z').value,'22.12345');assert.equal(h.ui.hasChanges(),true);assert.match(h.ids['settings-feedback'].textContent,/Master zuerst/);
  for(const canSave of [false,true])h.ui.update({connected:true,canSave,controllerId:'ethercat',page:'manual'});
  assert.match(h.ids['settings-feedback'].textContent,/Master zuerst/);
});
test('failed reload retains the old record as unconfirmed and preserves its exact error across live updates',async()=>{
  let reads=0,recover=false;
  const h=await harness(record(true),()=>{
    if(++reads===1||recover)return record(true);
    throw Error('SD-Lesefehler beim Parameter-Neuladen.');
  });
  const original=h.input('axis_max_speed.Z');h.ids['settings-reload'].onclick();await settle();
  assert.equal(h.input('axis_max_speed.Z'),original);assert.equal(original.value,'30');
  for(const canSave of [true,false,true])h.ui.update({connected:true,canSave,controllerId:'ethercat',page:'manual'});
  assert.equal(h.ids['settings-feedback'].textContent,'SD-Lesefehler beim Parameter-Neuladen.');
  assert.match(h.ids['settings-status'].textContent,/Neuladen fehlgeschlagen.*nicht bestätigt/);
  assert.doesNotMatch(h.ids['settings-status'].textContent,/entsprechen dem laufenden/);
  assert.equal(h.ui.hasChanges(),false);assert.equal(h.ids['settings-save'].disabled,true);assert.equal(reads,2);
  h.edit('axis_max_speed.Z','22,12345');assert.match(h.ids['settings-feedback'].textContent,/Ungespeicherte Änderungen/);
  assert.match(h.ids['settings-status'].textContent,/Ungespeicherte Änderungen.*nicht bestätigt/);
  h.ids['settings-revert'].onclick();assert.match(h.ids['settings-status'].textContent,/nicht bestätigt/);
  recover=true;h.ids['settings-reload'].onclick();assert.match(h.ids['settings-status'].textContent,/werden geladen/);await settle();
  assert.equal(h.ids['settings-feedback'].textContent,'');assert.match(h.ids['settings-status'].textContent,/entsprechen dem laufenden/);
});
test('initial read failure remains visible without fabricating loaded parameters',async()=>{
  const h=await harness(record(true),()=>{throw Error('SD nicht verfügbar.');});
  h.ui.update({connected:true,canSave:true,controllerId:'ethercat',page:'manual'});
  assert.equal(h.ids['settings-feedback'].textContent,'SD nicht verfügbar.');
  assert.equal(h.ids['settings-status'].textContent,'Parameter konnten nicht geladen werden');
  assert.equal(h.input('axis_max_speed.Z'),null);assert.equal(h.ids['settings-save'].disabled,true);
});
test('an old settings reply cannot populate a replaced controller context',async()=>{
  let resolve;const delayed=new Promise(done=>{resolve=done;});const h=await harness(record(true),()=>delayed);
  h.ui.invalidateController();resolve(record(true));await settle();
  assert.equal(h.ids['settings-fields'].children.length,0);assert.equal(h.input('axis_max_speed.X'),null);
});
test('a controller restart preserves the exact dirty draft until explicit discard loads current settings',async()=>{
  const current=record(true);const h=await harness(current);
  h.edit('axis_max_speed.Z','21,1234500');h.ui.invalidateController();
  h.ui.update({connected:true,canSave:true,controllerId:'ethercat'});await h.save();await settle();
  assert.equal(h.input('axis_max_speed.Z').value,'21,1234500');assert.equal(h.input('axis_max_speed.Z').disabled,true);
  assert.equal(h.ids['settings-save'].disabled,true);assert.equal(h.ui.hasChanges(),true);assert.equal(h.calls.length,1);
  assert.match(h.ids['settings-status'].textContent,/Steuerung neu verbunden.*verwerfen/);
  assert.match(h.ids['settings-feedback'].textContent,/vorherigen Steuerungsstand/);
  current.values.axis_max_speed.Z=19.5;
  h.ids['settings-revert'].onclick();await settle();
  assert.equal(h.calls.length,2);assert.equal(h.calls[1].action,'settings_read');assert.equal(h.ui.hasChanges(),false);
  assert.equal(h.input('axis_max_speed.Z').value,'19.5');assert.equal(h.input('axis_max_speed.Z').disabled,false);
});
test('a late save result after a real disconnect cannot replace or mark the old draft saved',async()=>{
  let finishSave;const h=await harness(record(true),action=>action==='settings_read'?record(true):new Promise(resolve=>{finishSave=resolve;}));
  h.edit('axis_max_speed.Z','22.12345');const saved=h.save();h.ui.update({connected:false,canSave:false,controllerId:'ethercat'});h.ui.invalidateController();
  const late=record(true);late.values.axis_max_speed.Z=22.12345;finishSave(late);await saved;
  assert.equal(h.input('axis_max_speed.Z').value,'22.12345');assert.equal(h.ui.hasChanges(),true);
  assert.equal(h.ids['settings-save'].disabled,true);assert.equal(h.input('axis_max_speed.Z').disabled,true);
  assert.match(h.ids['settings-feedback'].textContent,/Verbindungswechsel/);
});
test('same-epoch disconnect leaves the prior active record unconfirmed until explicit discard/read',async()=>{
  let finishSave;const h=await harness(record(true),(action,data)=>action==='settings_read'?record(true):new Promise(resolve=>{finishSave=()=>resolve({...record(true),values:structuredClone(data.values)});}));
  h.edit('axis_max_speed.Z','22.12345');const pending=h.save();h.ui.update({connected:false,canSave:false,controllerId:'ethercat'});finishSave();await pending;
  h.ui.update({connected:true,canSave:true,controllerId:'ethercat',page:'settings'});await settle();
  assert.equal(h.ui.hasChanges(),true);assert.equal(h.input('axis_max_speed.Z').value,'22.12345');assert.equal(h.input('axis_max_speed.Z').disabled,true);
  assert.doesNotMatch(h.ids['settings-status'].textContent,/entsprechen dem laufenden/);assert.equal(h.calls.length,2);
  h.ids['settings-revert'].onclick();await settle();assert.equal(h.calls.filter(c=>c.action==='settings_read').length,2);
  assert.equal(h.ui.hasChanges(),false);assert.equal(h.input('axis_max_speed.Z').value,'30');
});
test('matched coordinate-save receipt survives epoch invalidation without importing stale active values or owner authority',async()=>{
  let finishSave;let stored=record(true);
  const h=await harness(stored,(action,data)=>action==='settings_read'?structuredClone(stored):new Promise(resolve=>{finishSave=()=>{stored={...record(true),revision:'saved-coordinate',values:structuredClone(data.values),active_values:structuredClone(data.values),pending:false,kind:'configuration'};resolve(structuredClone(stored));};}));
  h.edit('mm_per_revolution.Y','12.125');const pending=h.save();h.ui.invalidateController();
  h.ui.update({connected:true,canSave:false,controllerId:'ethercat',controllerEpoch:'new',page:'settings'});
  assert.equal(h.calls.length,2,'No read or write is queued while the save receipt is outstanding');
  finishSave();await pending;assert.equal(h.ui.hasChanges(),false);assert.match(h.ids['settings-feedback'].textContent,/Gespeichert/);
  assert.match(h.ids['settings-status'].textContent,/noch nicht übernommen/);assert.equal(h.input('mm_per_revolution.Y').disabled,true);
  assert.doesNotMatch(h.ids['settings-feedback'].textContent,/referenzieren|Neustart/);
  h.ui.update({connected:true,canSave:false,controllerId:'ethercat',controllerEpoch:'new',page:'settings'});await settle();
  assert.equal(h.calls.filter(c=>c.action==='settings_save').length,1);assert.equal(h.calls.filter(c=>c.action==='settings_read').length,2);
  assert.equal(h.input('mm_per_revolution.Y').value,'12.125');assert.equal(h.input('mm_per_revolution.Y').disabled,true);
  assert.match(h.ids['settings-feedback'].textContent,/Parameter gespeichert/);assert.match(h.ids['settings-status'].textContent,/entsprechen dem laufenden/);
});
test('a real save receipt remains visible after owner loss and never overwrites a newer draft',async()=>{
  for(const newer of [false,true]){
    let finishSave;const h=await harness(record(true),(action,data)=>action==='settings_read'?record(true):new Promise(resolve=>{finishSave=()=>resolve({...record(true),revision:'saved',values:structuredClone(data.values)});}));
    h.edit('axis_max_speed.Z','22.12345');const pending=h.save();
    if(newer){h.ui.invalidateController();h.edit('axis_max_speed.Z','23,00001');}
    h.ui.update({connected:true,canSave:false,controllerId:'ethercat',page:'settings'});finishSave();await pending;
    assert.equal(h.input('axis_max_speed.Z').value,newer?'23,00001':'22.12345');assert.equal(h.ui.hasChanges(),newer);
    assert.match(h.ids['settings-feedback'].textContent,/gespeichert/i);if(newer)assert.match(h.ids['settings-feedback'].textContent,/neuere lokale Änderungen/);
    h.ui.update({connected:true,canSave:false,controllerId:'ethercat',page:'settings'});await settle();
    assert.equal(h.calls.filter(c=>c.action==='settings_save').length,1);assert.equal(h.calls.filter(c=>c.action==='settings_read').length,1);
    assert.equal(h.input('axis_max_speed.Z').disabled,true);
  }
});
test('save receipt rejects mismatched stored data and an in-flight refresh cannot replace newly edited values',async()=>{
  const bad=await harness(record(true),(action)=>{const next=record(true);if(action==='settings_save')next.values.axis_max_speed.Z=1;return next;});
  bad.edit('axis_max_speed.Z','22.5');await bad.save();assert.equal(bad.ui.hasChanges(),true);assert.equal(bad.input('axis_max_speed.Z').value,'22.5');assert.match(bad.ids['settings-feedback'].textContent,/nicht zu den gesendeten/);
  let finishRead,reads=0;const h=await harness(record(true),()=>++reads===1?record(true):new Promise(resolve=>{finishRead=resolve;}));
  h.ui.update({connected:true,canSave:true,controllerId:'ethercat',page:'settings',changeToken:'one'});
  h.ui.update({connected:true,canSave:true,controllerId:'ethercat',page:'settings',changeToken:'two'});
  h.edit('axis_max_speed.Z','29.12345');finishRead(record(true));await settle();
  assert.equal(h.input('axis_max_speed.Z').value,'29.12345');assert.equal(h.ui.hasChanges(),true);assert.equal(h.calls.filter(c=>c.action==='settings_save').length,0);
  assert.doesNotMatch(source,/Änderungen erfordern einen geschlossenen Master|Danach neu referenzieren|danach neu referenzieren/);
});
test('PAR reads full values on entry and genuine change, without rereading identical view tokens',async()=>{
  const current=record(true),h=await harness(current);
  const update=token=>h.ui.update({connected:true,canSave:true,controllerId:'ethercat',page:'settings',changeToken:token});
  update('one');for(let i=0;i<100;i++)update('one');await settle();assert.equal(h.calls.length,1);
  current.values.axis_max_speed.Z=19;update('two');await settle();assert.equal(h.calls.length,2);assert.equal(h.input('axis_max_speed.Z').value,'19');
  h.ui.update({connected:true,canSave:true,controllerId:'ethercat',page:'manual'});h.ui.open();await settle();assert.equal(h.calls.length,3);
});
test('foreign PAR change preserves dirty values until explicit discard and never reads in the background',async()=>{
  const current=record(true),h=await harness(current);
  h.ui.update({connected:true,canSave:true,controllerId:'ethercat',page:'settings',changeToken:'one'});h.edit('axis_max_speed.Z','21,1234500');
  h.ui.update({connected:true,canSave:true,controllerId:'ethercat',page:'settings',changeToken:'two'});await settle();
  assert.equal(h.calls.length,1);assert.equal(h.input('axis_max_speed.Z').value,'21,1234500');assert.equal(h.ids['settings-save'].disabled,true);assert.match(h.ids['settings-feedback'].textContent,/anderweitig geändert/);
  current.values.axis_max_speed.Z=18;h.ids['settings-revert'].onclick();await settle();assert.equal(h.calls.length,2);assert.equal(h.input('axis_max_speed.Z').value,'18');
  h.ui.invalidateController();h.ui.update({connected:true,canSave:true,controllerId:'ethercat',page:'manual',changeToken:undefined});await settle();assert.equal(h.calls.length,2,'epoch/reconnect does not load hidden PAR');
});
test('PAR navigation selects one detail and retains exact drafts across mobile Back and other groups without RPC',async()=>{
  const original=record(true),h=await harness(original,async(action,data)=>action==='settings_read'?structuredClone(original):{...structuredClone(original),values:JSON.parse(JSON.stringify(data.values))});
  const node=h.input('axis_max_speed.Z');h.edit('axis_max_speed.Z','21,1234500');
  const select=name=>h.tabs.find(button=>button.dataset.settingsTab===name).onclick();
  select('homing');
  assert.equal(h.ids['settings-navigation-layout'].dataset.detailOpen,'true');
  assert.equal(h.ids['settings-detail-title'].textContent,'Referenz');
  assert.equal(h.ids['settings-fields'].querySelector('[data-group="axes"]').hidden,true);
  assert.equal(h.ids['settings-fields'].querySelector('[data-group="homing"]').hidden,false);
  assert.deepEqual(h.tabs.filter(button=>button.attributes['aria-current']==='true').map(button=>button.dataset.settingsTab),['homing']);
  h.ids['settings-back'].onclick();assert.equal(h.ids['settings-navigation-layout'].dataset.detailOpen,'false');assert.equal(h.tabs[1].focused,true);
  select('probing');select('axes');
  assert.equal(h.input('axis_max_speed.Z'),node,'navigation must keep the original input node, not re-render its draft');
  assert.equal(node.value,'21,1234500');assert.equal(h.ui.hasChanges(),true);assert.equal(h.calls.length,1,'navigation performs no read/save/control requests');
  assert.match(h.ids['settings-status'].textContent,/Ungespeicherte Änderungen/);
  select('homing');await h.save();
  assert.equal(h.calls.length,2);assert.equal(h.calls[1].action,'settings_save');assert.equal(h.calls[1].fields.values.axis_max_speed.Z,21.12345);
  assert.equal(h.calls[1].fields.revision,original.revision);assert.equal(h.input('axis_max_speed.Z').value,'21.12345');
});
test('the appearance detail opens offline and needs no machine read after reconnect',async()=>{
  const h=await harness(record(true),null,{connected:false,canSave:false,page:'settings'});
  h.ui.open('appearance');
  assert.equal(h.groups.at(-1),'appearance');
  assert.equal(h.ids['settings-detail-title'].textContent,'Oberfläche');
  assert.equal(h.ids['settings-group-appearance'].hidden,false);
  assert.equal(h.ids['settings-form'].hidden,true);
  assert.equal(h.ids['settings-group-network'].hidden,true);
  assert.equal(h.ids['settings-machine-toolbar'].hidden,true);
  h.ui.update({connected:true,canSave:true,page:'settings',readReady:true});
  await settle();assert.equal(h.calls.length,0);
  h.tabs[0].onclick();
  await settle();assert.deepEqual(h.calls.map(call=>call.action),['settings_read']);
  h.edit('axis_max_speed.X','21,1250');
  h.ids['settings-appearance-tab'].onclick();h.tabs[0].onclick();
  assert.equal(h.input('axis_max_speed.X').value,'21,1250');
  assert.equal(h.ui.hasChanges(),true);
});
test('PAR navigation and Back preserve read-only and stale-revision save guards',async()=>{
  const h=await harness(record(true));h.ui.update({connected:true,canSave:false,controllerId:'ethercat',page:'settings',changeToken:'one'});
  h.tabs[1].onclick();h.ids['settings-back'].onclick();h.tabs[0].onclick();
  assert.equal(h.input('axis_max_speed.X').disabled,true);assert.equal(h.input('pulses_per_revolution.X').disabled,true);
  assert.equal(h.ids['settings-save'].disabled,true);assert.equal(h.calls.length,1);
  h.ui.update({connected:true,canSave:true,controllerId:'ethercat',page:'settings',changeToken:'one'});h.edit('axis_max_speed.X','88.00001');
  h.ui.update({connected:true,canSave:true,controllerId:'ethercat',page:'settings',changeToken:'two'});
  h.tabs[4].onclick();h.ids['settings-back'].onclick();h.tabs[0].onclick();await h.save();
  assert.equal(h.input('axis_max_speed.X').value,'88.00001');assert.equal(h.input('axis_max_speed.X').disabled,true);assert.equal(h.ui.hasChanges(),true);
  assert.equal(h.ids['settings-save'].disabled,true);assert.equal(h.calls.length,1);
});
test('UI12 commit receipts preserve actual save success/cleanup without duplicating the global notice or marking an uncommitted draft saved',async()=>{
 for(const committed of [true,false]){
  const initial=record(true),h=await harness(initial,(action,data)=>action==='settings_read'?structuredClone(initial):({...record(true),revision:'saved',values:structuredClone(data.values),pending:true,commit:{committed,cleanup_required:committed,message:committed?{id:9010,params:{}}:null}}),{connected:true,canEdit:true,canSave:true,nativePolicy:true,controllerId:'ethercat'});
  h.edit('axis_max_speed.Z','22');await h.save();assert.equal(h.ui.hasChanges(),!committed);assert.equal(h.calls.filter(call=>call.action==='settings_save').length,1);
  if(committed)assert.equal(h.ids['settings-feedback'].textContent,'');else assert.match(h.ids['settings-feedback'].textContent,/nicht bestätigt/);
 }
});


test('PAR has a Netzwerk group that saves through the normal session with motion disabled',async()=>{
  const settings=record(true),next={hostname:'pipnc',mode:'station',ssid:'Test',revision:2,editable:true};
  const h=await harness(settings,(action,data)=>{
    if(action==='settings_read')return settings;
    if(action==='network_read')return {...next};
    assert.equal(action,'network_save');
    assert.deepEqual(JSON.parse(JSON.stringify(data)),{hostname:'pipnc-test',mode:'station',ssid:'Test',revision:2});
    next.hostname=data.hostname;next.revision++;next.restart_required=true;
    return {commit:{committed:true,cleanup_required:false}};
  },{connected:true,nativePolicy:true,canEdit:false,canSave:false,canSaveNetwork:true,readReady:true,page:'settings'});
  h.tabs[5].onclick();await settle();
  assert.equal(h.ids['settings-detail-title'].textContent,'Netzwerk');
  assert.equal(h.ids['settings-form'].hidden,true);
  assert.equal(h.ids['settings-group-network'].hidden,false);
  assert.equal(h.ids['network-fields'].disabled,false);
  assert.equal(h.ids['network-hostname'].value,'pipnc');
  h.ids['network-hostname'].value='pipnc-test';h.ids['network-hostname'].oninput();
  assert.equal(h.ids['network-save'].disabled,false);
  await h.ids['settings-group-network'].onsubmit({preventDefault(){}});
  assert.match(h.ids['network-status'].textContent,/Aktiv nach Neustart/);
  assert.deepEqual(h.calls.map(call=>call.action),['settings_read','network_read','network_save','network_read']);
  h.tabs[0].onclick();assert.equal(h.ids['settings-group-network'].hidden,true);
  const markup=readFileSync(new URL('../../src/frontend/panel.html',import.meta.url),'utf8');
  assert.match(markup,/data-settings-tab="network"/);
  assert.doesNotMatch(markup,/network-key|Admin-Schlüssel/);
});
