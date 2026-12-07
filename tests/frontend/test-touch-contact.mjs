// Production sphere/Z DOM, command admission and private finite-coast lifecycle.
// Stubbed server snapshots and clock only; no sockets, USB or machine movement.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {runInNewContext,Script} from 'node:vm';
const source=readFileSync(new URL('../../src/frontend/pages/touch/page.js',import.meta.url),'utf8');
const panelSource=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');
new Script(source);
const close=(a,b)=>assert.ok(Math.abs(a-b)<1e-8,`${a} != ${b}`);
function create({autoPublish=true,missingFields=false,reentrantChanges=false,native=false,wheel=false,dual=false,storage=new Map()}={}){
 let published=null,publishedContext=null;
 let now=0,nextPublish=50,nextTimer=0,seq=0,ticketId=0,random=0,commandId=0,buffered=false,connected=true,owner=true,epoch='a',page='touch',markup='',frameCallback,admission=true;
 const nodes=new Map(),multipliers=[],zeros=[],timers=new Map(),docEvents=new Map(),windowEvents=new Map(),commands=[],errors=[],notices=[];
 const server={active:false,input_active:false,axis:null,stationary:true,drive_mode:'velocity',inertia_enabled:wheel,coast_seconds:1.5,coasting:false,coast_progress:0,coast_remaining_seconds:0,coast_initial_velocity_mm_s:0,velocity_mm_s:0,filter_ms:10,acceleration:100,deceleration:100};
 const idle={active:false,input_active:false,coasting:false,stationary:true,velocity_mm_s:0,axis:null};
 const serverPads={xy:{...server},z:{...server}},tokenPads=new Map();
 class Element{
  constructor(){this.dataset={};this.attributes={};this.children=[];this.listeners=new Map();this.captured=new Set();const classes=new Set();this.classList={add:(...a)=>a.forEach(v=>classes.add(v)),remove:(...a)=>a.forEach(v=>classes.delete(v)),contains:v=>classes.has(v),toggle(v,force){const b=force===undefined?!classes.has(v):!!force;b?classes.add(v):classes.delete(v);return b;}};this.style={values:new Map(),setProperty(k,v){this.values.set(k,String(v));},getPropertyValue(k){return this.values.get(k)||'';},removeProperty(k){this.values.delete(k);}};}
  setAttribute(k,v){this.attributes[k]=String(v);}append(v){this.children.push(v);}after(v){if(v.id)nodes.set(v.id,v);}
  addEventListener(k,fn){if(!this.listeners.has(k))this.listeners.set(k,[]);this.listeners.get(k).push(fn);}
  setPointerCapture(id){this.captured.add(id);}hasPointerCapture(id){return this.captured.has(id);}
  releasePointerCapture(id){this.captured.delete(id);dispatch(this,'lostpointercapture',{pointerId:id});}
  getBoundingClientRect(){return this.id==='touch-z'?{left:420,top:0,width:160,height:400}:{left:0,top:0,width:400,height:400};}
  closest(s){if(s==='#stop')return this.id==='stop'?this:null;if(s==='.coord')return this.coord??null;return null;}
  blur(){document.activeElement=null;}
  set innerHTML(value){markup=value;for(const match of value.matchAll(/<([\w]+)\b([^>]*)>/g)){const a=match[2],id=a.match(/\bid="([^"]+)"/)?.[1],multi=a.match(/data-touch-multiplier="([^"]+)"/)?.[1];if(!id&&!multi)continue;const node=new Element();node.id=id;if(id)nodes.set(id,node);if(multi){node.dataset.touchMultiplier=multi;multipliers.push(node);}node.value=a.match(/\bvalue="([^"]*)"/)?.[1]??'';node.disabled=/\bdisabled\b/.test(a);}}
 }
 const get=id=>{if(!nodes.has(id)){const n=new Element();n.id=id;nodes.set(id,n);}return nodes.get(id);};
 for(const axis of ['X','Y','Z']){const b=get('axis-'+axis);b.dataset.readoutAxis=axis;b.coord=new Element();zeros.push(b);}
 const document={activeElement:null,getElementById:get,createElement:()=>new Element(),createElementNS:()=>new Element(),querySelector:s=>s==='[data-page="manual"]'?get('manual-tab'):null,querySelectorAll:s=>s==='[data-touch-multiplier]'?multipliers:s==='[data-readout-axis]'?zeros:[],addEventListener(k,fn){if(!docEvents.has(k))docEvents.set(k,[]);docEvents.get(k).push(fn);}};
 const window={addEventListener(k,fn){if(!windowEvents.has(k))windowEvents.set(k,[]);windowEvents.get(k).push(fn);}};
 const sandbox={window,document,localStorage:{getItem:key=>storage.get(key),setItem:(key,value)=>storage.set(key,value)},Uint8Array,activeJogs:new Map(),performance:{now:()=>now},crypto:{getRandomValues(a){a.fill(++random);}},setInterval(fn,interval){const id=++nextTimer;timers.set(id,{fn,interval,next:now+interval});return id;},clearInterval:id=>timers.delete(id),ResizeObserver:class{observe(){}},requestAnimationFrame:fn=>{frameCallback=fn;},endJog(){}};
 runInNewContext(panelSource.slice(0,panelSource.indexOf('const $ =')),sandbox);
 runInNewContext(source,sandbox);const api=window.PipNcTouch;
 api.init({command(action,data={}){
  commands.push({id:++commandId,action,at:now,data:JSON.parse(JSON.stringify(data))});api.commandSent(commandId,action,data);
  if(dual&&action==='touch_begin')tokenPads.set(data.token,data.axis==='Z'?'z':'xy');
  const target=dual&&data.token?serverPads[tokenPads.get(data.token)]:server;
  if(action==='touch_begin')Object.assign(target,{active:true,input_active:true,axis:data.axis,stationary:true,coasting:false,coast_remaining_seconds:0});
  if(action==='touch_delta'){target.velocity_mm_s=data.velocity_mm_s??Math.hypot(data.velocity_x_mm_s,data.velocity_y_mm_s);target.stationary=target.velocity_mm_s===0;}
  if(action==='touch_release'){target.input_active=false;target.stationary=false;if(data.coast){const seed=Math.sign(target.velocity_mm_s)*Math.min(2,Math.abs(target.velocity_mm_s));Object.assign(target,{coasting:true,coast_initial_velocity_mm_s:seed,velocity_mm_s:seed,coast_remaining_seconds:target.coast_seconds,coast_progress:0});}}
  if(action==='touch_brake')Object.assign(target,{input_active:false,coast_progress:1,coast_remaining_seconds:0,stationary:false});
  if(action==='touch_inertia')server.inertia_enabled=data.enabled;if(action==='touch_coast_time')server.coast_seconds=data.seconds;if(action==='touch_filter')server.filter_ms=data.filter_ms;if(action==='touch_acceleration')server.acceleration=data.acceleration;if(action==='touch_deceleration')server.deceleration=data.deceleration;return true;
 },endJog(){},changed(){if(reentrantChanges&&published)api.update(published,publishedContext);},status:notice=>notices.push(notice),error:e=>errors.push(e),connectionFresh:()=>connected,transportReady:()=>connected&&!buffered});
 api.mount();
 const globalUp=panelSource.match(/^window\.addEventListener\("pointerup",.*$/m)?.[0];assert.ok(globalUp);
 runInNewContext(panelSource.slice(panelSource.indexOf('function endPointerJog('),panelSource.indexOf('function stopAll('))+globalUp,sandbox);
 get('nav-manual').onclick=()=>commands.push({action:'navigate',data:{}});
 get('stop').onclick=()=>{api.end(false);commands.push({action:'stop',data:{}});};
 function event(node,type,values={}){return{currentTarget:node,target:node,type,pointerId:1,button:0,isPrimary:true,clientX:200,clientY:200,timeStamp:now,stopped:false,preventDefault(){this.prevented=true;},stopImmediatePropagation(){this.stopped=true;},...values};}
 function dispatch(node,type,values={}){const e=event(node,type,values);for(const fn of docEvents.get(type)??[]){fn(e);if(e.stopped)break;}if(!e.stopped){for(const fn of node.listeners.get(type)??[])fn(e);if(type==='click')node.onclick?.(e);}if(type==='pointerup')for(const fn of windowEvents.get(type)??[])fn(e);return e;}
 function publish(overrides={}){
  const touch={...server,...overrides.touch};
  if(dual){
   touch.active=Object.values(serverPads).some(pad=>pad.active);
   touch.stationary=Object.values(serverPads).every(pad=>pad.stationary);
   touch.pads=overrides.touch?.pads??Object.fromEntries(Object.entries(serverPads).filter(([,pad])=>pad.active).map(([kind,pad])=>[kind,{...pad}]));
  }
  if(missingFields){delete touch.stationary;delete touch.inertia_enabled;}
  published={seq:++seq,controller:{epoch,touch_distance:true,...(native?{runtime:'esp32-p4',ui_version:12,permissions:{touch:{allowed:admission}}}:{})},can_control:owner,hardware_connected:true,referenced:{X:true,Y:true,Z:true},capabilities:{axes:['X','Y','Z']},program:{status:'idle'},busy:touch.active,operation:touch.active?'touch':null,manual_input:{ticket:'ticket-'+(++ticketId)},...overrides,touch};
  publishedContext={fresh:connected,page};api.update(published,publishedContext);
 }

 publish();let pad=get('touch-xy'),x=200,y=200;
 return{api,server,serverPads,commands,errors,notices,get,markup:()=>markup,publish,admission(value){admission=value;publish();},
  finger(type,id,px,py,kind='xy'){return dispatch(get('touch-'+kind),type,{pointerId:id,pointerType:'touch',isPrimary:id===1,clientX:px,clientY:py});},
  down(kind='xy',px=kind==='xy'?200:500,py=200){pad=get(kind==='xy'?'touch-xy':'touch-z');x=px;y=py;dispatch(pad,'pointerdown',{clientX:x,clientY:y});},
  move(px,py,age=0){x=px;y=py;dispatch(pad,'pointermove',{clientX:x,clientY:y,timeStamp:now-age});},
  up(age=0){dispatch(pad,'pointerup',{clientX:x,clientY:y,timeStamp:now-age});},
  cancel(type='pointercancel'){dispatch(pad,type,{clientX:x,clientY:y});},
  click(id){const n=get(id);dispatch(n,'pointerdown',{pointerId:2});dispatch(n,'click',{pointerId:2});publish();},
  input(id,value){const n=get(id);n.value=value;n.oninput();publish();},
  parallel(enabled=true){const n=get('touch-parallel-xy');n.checked=enabled;dispatch(n,'change');},
  change(id,value){const n=get(id);n.value=value;n.onchange();publish();},
  inertia(value=true){server.inertia_enabled=value;publish();},buffer(value){buffered=value;},
  owner(value){owner=value;publish();},epoch(value){epoch=value;publish();},connection(value){connected=value;publish();},page(value){page=value;publish();},
  finish(kind){if(kind)Object.assign(serverPads[kind],idle);else Object.assign(server,idle);publish();},
  at(time){now=time;},
  advance(ms){const end=now+ms;while(now<end){const t=Math.min(Infinity,...[...timers.values()].map(t=>t.next));now=Math.min(end,t,autoPublish?nextPublish:Infinity);if(autoPublish&&now>=nextPublish){nextPublish+=50;publish();}for(const[id,item]of[...timers])if(timers.has(id)&&item.next<=now){item.next+=item.interval;item.fn();}}},
  frame(time=now){now=time;const cb=frameCallback;frameCallback=null;cb?.(time);},
  ackRelease(){api.acknowledged(commands.filter(c=>c.action==='touch_release').at(-1).id,true);},
  count:action=>commands.filter(c=>c.action===action).length,last:action=>commands.filter(c=>c.action===action).at(-1),
  flush(){for(const item of [...timers.values()])item.fn();},
  paths:axis=>get('touch-globe-'+axis).children.map(p=>p.attributes.d),
 };
}
let count=0;const test=(name,fn)=>{try{fn();count++;}catch(e){e.message=name+': '+e.message;throw e;}};
function moving(options){const h=create(options);h.inertia();h.down();h.advance(20);h.move(220,200);h.advance(5);if(options?.autoPublish!==false)h.publish();return h;}

test('UI12 native touch admission owns new starts while a bound contact continues and releases without a new-start grant',()=>{
 const h=create({autoPublish:false,native:true});h.publish({hardware_connected:false,referenced:{X:false,Y:false,Z:false},motion_limits_ready:false,busy:false});
 h.down();h.at(20);h.move(220,200);h.flush();assert.equal(h.count('touch_begin'),1);const token=h.api.token();assert.ok(token);
 h.admission(false);h.at(40);h.move(225,200);h.flush();assert.equal(h.api.token(),token);assert.equal(h.count('touch_release'),0);assert.equal(h.last('touch_delta').data.token,token);
 h.up();assert.equal(h.count('touch_release'),1);assert.equal(h.last('touch_release').data.token,token);h.finish();h.down();h.at(60);h.move(230,200);h.flush();assert.equal(h.count('touch_begin'),1,'denial never authorizes a new contact');
});
test('UI12 native touch continuation retains exact owner/epoch/freshness invalidation and lock ends a manual contact',()=>{
 for(const fail of [h=>h.owner(false),h=>h.epoch('b'),h=>h.connection(false),h=>h.publish({controller:{runtime:'esp32-p4',ui_version:12,epoch:'a',touch_distance:true,motion_locked:true,permissions:{touch:{allowed:false}}}})]){
  const h=create({autoPublish:false,native:true});h.down();h.at(20);h.move(220,200);h.flush();assert.ok(h.api.token());fail(h);assert.equal(h.api.token(),null);assert.equal(h.api.active(),false);
 }
});
test('UI12 touch never reinterprets absent motion configuration as an obsolete page or duplicates native limits diagnosis',()=>{
 const h=create({autoPublish:false,native:true});h.publish({controller:{runtime:'esp32-p4',ui_version:12,epoch:'a',touch_distance:false,permissions:{touch:{allowed:false}}},motion_limits_ready:false});assert.equal(h.notices.at(-1),null);assert.equal(h.get('touch-xy').attributes['aria-disabled'],'true');
 h.publish({motion_limits_ready:false});assert.equal(h.notices.at(-1),null);h.publish({touch:{limited:true}});assert.equal(h.notices.at(-1).text,'Tempo begrenzt.','specific accepted manual-intent feedback remains distinct');
 const legacy=create({autoPublish:false,missingFields:true});assert.match(legacy.notices.at(-1).text,/neu laden/);
});
test('an invalid owned snapshot discards coast state before synchronous controls update',()=>{const h=moving({reentrantChanges:true});h.up();h.publish();assert.ok(h.api.token());assert.doesNotThrow(()=>h.publish({controller:{epoch:'a',touch_distance:true,diagnostics:{state:'fault'}}}));assert.equal(h.api.token(),null);assert.equal(h.api.active(),false);assert.equal(h.count('touch_brake'),1);assert.equal(h.count('release_control'),0);});
test('held and released gestures invalidate without recursive control updates or duplicate braking',()=>{for(const release of [false,true])for(const failure of [{hardware_connected:false},{capabilities:{axes:['X','Y','Z'],recover:true}}]){const h=moving({reentrantChanges:true});if(release){h.up();h.publish();}const before=h.count('touch_release')+h.count('touch_brake');assert.doesNotThrow(()=>h.publish(failure));assert.equal(h.api.token(),null);assert.equal(h.api.active(),false);const after=h.count('touch_release')+h.count('touch_brake');assert.equal(after-before,1);h.publish(failure);assert.equal(h.count('touch_release')+h.count('touch_brake'),after);assert.equal(h.count('release_control'),0);}});
test('epoch changes and lost ownership discard a gesture without addressing another owner',()=>{for(const release of [false,true])for(const change of [h=>h.epoch('b'),h=>h.owner(false)]){const h=moving({reentrantChanges:true});if(release){h.up();h.publish();}const before=h.commands.length;assert.doesNotThrow(()=>change(h));assert.equal(h.api.token(),null);assert.equal(h.api.active(),false);assert.equal(h.commands.length,before);}});
test('production touch page has only one XY sphere, one Z rail and a gesture factor',()=>{const h=create();for(const key of ['touch-xy','touch-z','touch-gain-value'])assert.ok(h.markup().includes('id="'+key+'"'));for(const key of ['data-touch-axis','touch-inertia','touch-coast-seconds','data-touch-multiplier','touch-regulator'])assert.ok(!h.markup().includes(key));});
test('factor presets are local and cannot change a held or coasting XY stroke',()=>{
 const h=create({native:true,dual:true,wheel:true}),value=h.get('touch-gain-value');
 assert.equal(h.api.setGain(5),true);assert.equal(value.textContent,'×5');assert.equal(h.commands.length,0);
 assert.equal(h.api.setGain(101),false);assert.equal(value.textContent,'×5');
 h.down();h.advance(20);h.move(225,200);h.publish();
 assert.ok(h.api.token());assert.equal(h.api.setGain(20),false);assert.equal(value.textContent,'×5');
 h.up();h.publish();assert.equal(h.api.setGain(10),false);
 const token=h.api.token();h.finish('xy');h.api.contactEnded(token);h.frame(1600);
 assert.equal(h.api.setGain(10),true);assert.equal(value.textContent,'×10');
 h.page('manual');assert.equal(h.api.setGain(20),false);
});
test('a running program animates only the axes that move, including in an observer session',()=>{
 const h=create({native:true,autoPublish:false});
 const program={run_id:'p4-1',status:'running',native_phase:24};
 const sample=(X,Y,Z)=>{h.publish({program,absolute:{X,Y,Z},can_control:false});h.frame();};
 const visual=()=>[h.paths('X'),h.paths('Y'),h.get('touch-ticks-Z').attributes.transform];
 h.frame();const initial=visual();
 sample(80,100,20);assert.deepEqual(visual(),initial,'first position seeds the display');
 sample(82,100,20);const afterX=visual();
 assert.notDeepEqual(afterX[0],initial[0]);assert.deepEqual(afterX.slice(1),initial.slice(1));
 sample(82,99,20);const afterY=visual();
 assert.notDeepEqual(afterY[1],afterX[1]);assert.equal(afterY[2],afterX[2]);assert.deepEqual(afterY[0],afterX[0]);
 sample(82,99,21);const afterZ=visual();
 assert.notEqual(afterZ[2],afterY[2]);assert.deepEqual(afterZ.slice(0,2),afterY.slice(0,2));
 sample(82,99,21);h.frame(100);assert.deepEqual(visual(),afterZ,'identical samples and extra frames do not move');
 assert.equal(h.get('touch-xy').attributes['aria-disabled'],'true');
 assert.equal(h.get('touch-z').attributes['aria-disabled'],'true');
 assert.equal(h.api.active(),false);assert.equal(h.commands.length,0);
});
test('program motion rebases after a pause, missing position, run change or stale link',()=>{
 const h=create({native:true,autoPublish:false});
 const sample=(X,status='running',run_id='p4-1')=>{
  h.publish({program:{run_id,status},absolute:{X,Y:0,Z:0},can_control:false});h.frame();
 };
 sample(0);sample(1,'pausing');const paused=h.paths('X');
 sample(2,'paused');sample(20);assert.deepEqual(h.paths('X'),paused);
 sample(null);sample(40);assert.deepEqual(h.paths('X'),paused);
 sample(60,'running','p4-2');assert.deepEqual(h.paths('X'),paused);
 h.connection(false);sample(70,'running','p4-2');assert.deepEqual(h.paths('X'),paused);
 h.connection(true);sample(80,'running','p4-2');assert.deepEqual(h.paths('X'),paused);
 sample(81,'running','p4-2');assert.notDeepEqual(h.paths('X'),paused);
 assert.equal(h.commands.length,0);
});
test('parallel XY is opt-in and its preference survives navigation and reload without changing Z',()=>{
 const storage=new Map(),h=create({native:true,storage}),option=h.get('touch-parallel-xy');
 assert.match(h.markup(),/XY gleichzeitig/);assert.equal(option.checked,false);
 h.down();h.advance(20);h.move(225,183);assert.equal(h.last('touch_begin').data.axis,'X');h.publish();h.up();h.finish();
 h.parallel();assert.equal(option.checked,true);h.page('manual');h.page('touch');assert.equal(option.checked,true);
 const reloaded=create({native:true,storage});assert.equal(reloaded.get('touch-parallel-xy').checked,true);
 reloaded.down('z');reloaded.advance(20);reloaded.move(500,177);
 assert.equal(reloaded.last('touch_begin').data.axis,'Z');assert.ok(reloaded.last('touch_delta').data.velocity_mm_s>0);
 const legacy=create({storage});assert.equal(legacy.get('touch-parallel-xy').checked,false);
 assert.equal(legacy.get('touch-parallel-xy').disabled,true);
});
test('parallel XY sends independent signed velocities using one contact and highlights both coordinates',()=>{
 const h=create({native:true});h.parallel();h.down();h.advance(20);h.move(220,190);
 const token=h.last('touch_begin').data.token;
 assert.equal(h.last('touch_begin').data.axis,'XY');
 assert.equal(h.last('touch_begin').data.drive_mode,'velocity');
 const first=h.last('touch_delta').data;
 assert.deepEqual(Object.keys(first).sort(),['age_ms','sequence','ticket','token','velocity_x_mm_s','velocity_y_mm_s']);
 close(first.velocity_x_mm_s,10);close(first.velocity_y_mm_s,5);
 for(const axis of ['X','Y'])assert.equal(h.get('axis-'+axis).classList.contains('touch-current'),true);
 assert.equal(h.get('axis-Z').classList.contains('touch-current'),false);
 const option=h.get('touch-parallel-xy');assert.equal(option.disabled,true);
 h.parallel(false);assert.equal(option.checked,true);
 h.advance(25);h.move(215,182);
 const next=h.last('touch_delta').data;
 close(next.velocity_x_mm_s,-2);close(next.velocity_y_mm_s,3.2);
 assert.equal(next.token,token);assert.equal(next.sequence,first.sequence+1);assert.equal(h.count('touch_begin'),1);
 h.publish();h.up();assert.equal(h.last('touch_release').data.token,token);h.finish();assert.equal(option.disabled,false);
});
test('an XY direction limit freezes only its component and allows immediate reversal with the other axis still moving',()=>{
 const h=create({native:true});h.parallel();h.publish({direction_block_mask:2});
 h.frame();const x=h.paths('X'),y=h.paths('Y');
 h.down();h.advance(25);h.move(220,190);h.frame();
 let delta=h.last('touch_delta').data;
 assert.equal(delta.velocity_x_mm_s,0);close(delta.velocity_y_mm_s,4);
 assert.deepEqual(h.paths('X'),x);assert.notDeepEqual(h.paths('Y'),y);
 h.advance(25);h.move(219,180);h.frame();
 delta=h.last('touch_delta').data;
 close(delta.velocity_x_mm_s,-.4);close(delta.velocity_y_mm_s,4);
 assert.notDeepEqual(h.paths('X'),x);assert.equal(h.count('touch_begin'),1);assert.equal(h.count('touch_release'),0);
});
test('parallel XY coasts both components within the original release, with independent mandatory limit braking',()=>{
 const h=create({native:true,wheel:true,autoPublish:false});
 h.parallel();h.down();h.advance(20);h.move(220,190);h.frame();
 h.up();const release=h.last('touch_release');
 assert.equal(release.data.coast,true);assert.ok(release.data.coast_ms>0&&release.data.coast_ms<=1500);
 h.advance(30);h.frame();
 const first=h.last('touch_delta').data;
 assert.equal(first.age_ms,0);assert.ok(first.velocity_x_mm_s>0&&first.velocity_y_mm_s>0);
 assert.equal(h.get('touch-parallel-xy').disabled,true);
 const x=h.paths('X'),y=h.paths('Y');
 h.publish({direction_block_mask:2});h.advance(25);h.frame();
 const limited=h.last('touch_delta').data;
 assert.equal(limited.velocity_x_mm_s,0);assert.ok(limited.velocity_y_mm_s>0);
 assert.equal(h.count('touch_brake'),0);assert.deepEqual(h.paths('X'),x);assert.notDeepEqual(h.paths('Y'),y);
 h.publish();h.advance(25);
 assert.equal(h.last('touch_delta').data.velocity_x_mm_s,0,'a stopped coast component cannot restart when the mask clears');
 for(let i=0;i<18;i++){h.publish();h.advance(25);}assert.equal(h.count('touch_brake'),1);
 assert.ok(h.last('touch_delta').at<release.at+release.data.coast_ms);
});
test('a second finger stops both XY components before turning the multiplier',()=>{
 const h=create({native:true,wheel:true});h.parallel();
 h.finger('pointerdown',1,180,200);h.advance(20);h.finger('pointermove',1,200,190);
 assert.equal(h.last('touch_begin').data.axis,'XY');const deltas=h.count('touch_delta');
 h.finger('pointerdown',2,235,190);h.finger('pointermove',2,200,260);h.advance(50);
 assert.equal(h.count('touch_release'),1);assert.equal(h.last('touch_release').data.coast,undefined);
 assert.equal(h.count('touch_delta'),deltas);assert.equal(h.get('touch-gain-value').textContent,'×100');
});
test('sphere and nonprimary Z contacts steer together without dimming either surface',()=>{
 const h=create({native:true,dual:true});h.parallel();
 h.finger('pointerdown',1,180,200);h.advance(20);h.finger('pointermove',1,200,190);h.publish();
 const xy=h.last('touch_begin').data.token;
 assert.equal(h.get('touch-z').attributes['aria-disabled'],'false');
 assert.equal(h.get('touch-z').classList.contains('unavailable'),false);
 h.finger('pointerdown',2,500,200,'z');h.advance(10);h.finger('pointermove',2,500,195,'z');
 const z=h.last('touch_begin').data.token;
 assert.deepEqual(Array.from(h.api.tokens()),[xy,z]);
 assert.deepEqual(h.commands.filter(e=>e.action==='touch_begin').map(e=>e.data.axis),['XY','Z']);
 assert.equal(h.last('touch_delta').data.token,z);
 for(let i=0;i<5;i++){
  h.publish({busy:true});
  for(const kind of ['xy','z']){
   assert.equal(h.get('touch-'+kind).attributes['aria-disabled'],'false');
   assert.equal(h.get('touch-'+kind).classList.contains('unavailable'),false);
  }
 }
 for(const axis of ['X','Y','Z'])assert.equal(h.get('axis-'+axis).classList.contains('touch-current'),true);
 h.advance(25);h.finger('pointermove',1,205,192);
 assert.equal(h.last('touch_delta').data.token,xy);
 h.finger('pointercancel',2,500,195,'z');
 assert.equal(h.last('touch_release').data.token,z);
 assert.equal(h.last('touch_release').data.coast,undefined);
 assert.equal(h.get('touch-xy').captured.has(1),true);
 h.finish('z');assert.deepEqual(Array.from(h.api.tokens()),[xy,null]);
 h.advance(25);h.finger('pointermove',1,210,195);
 assert.equal(h.last('touch_delta').data.token,xy);
});
test('twisting at the sphere leaves the unrelated Z contact and its factor intact',()=>{
 const h=create({native:true,dual:true,wheel:true});
 h.finger('pointerdown',1,500,200,'z');h.advance(20);h.finger('pointermove',1,500,196,'z');
 const z=h.last('touch_begin').data.token;
 assert.equal(h.get('touch-parallel-xy').disabled,false);
 h.click('touch-parallel-xy');h.parallel();
 assert.equal(h.get('touch-z').captured.has(1),true);
 assert.equal(h.count('touch_release'),0);
 h.finger('pointerdown',2,170,200);h.advance(25);h.finger('pointermove',2,185,200);
 const xy=h.last('touch_begin').data.token;h.publish();
 h.finger('pointerdown',3,235,200);h.finger('pointermove',3,185,260);
 assert.equal(h.last('touch_release').data.token,xy);
 assert.equal(h.last('touch_release').data.coast,undefined);
 assert.notEqual(h.get('touch-gain-value').textContent,'×10');
 h.advance(25);h.finger('pointermove',1,500,189,'z');
 const packet=h.last('touch_delta').data;
 assert.equal(packet.token,z);close(packet.velocity_mm_s,1.4);
 assert.equal(h.get('touch-z').captured.has(1),true);
});
test('acknowledging a stopped coast or losing a contact only clears the matching pad',()=>{
 const h=create({native:true,dual:true,wheel:true});
 h.finger('pointerdown',1,180,200);h.advance(20);h.finger('pointermove',1,200,200);
 const xy=h.last('touch_begin').data.token;h.publish();
 h.finger('pointerup',1,200,200);assert.equal(h.last('touch_release').data.coast,true);
 h.finger('pointerdown',2,500,200,'z');h.advance(25);h.finger('pointermove',2,500,195,'z');
 const z=h.last('touch_begin').data.token;h.publish();
 assert.deepEqual(Array.from(h.api.tokens()),[xy,z]);
 assert.equal(h.api.contactEnded(xy),true);
 assert.deepEqual(Array.from(h.api.tokens()),[null,z]);
 assert.equal(h.get('touch-z').captured.has(2),true);
 const before=h.commands.length;
 assert.equal(h.api.cancelToken(z,false),true);
 assert.deepEqual(Array.from(h.api.tokens()),[null,null]);assert.equal(h.commands.length,before);
});
test('ownership invalidates both native channel contacts once, even with synchronous updates',()=>{
 const h=create({native:true,dual:true,reentrantChanges:true});
 h.finger('pointerdown',1,180,200);h.advance(20);h.finger('pointermove',1,200,200);
 h.finger('pointerdown',2,500,200,'z');h.advance(20);h.finger('pointermove',2,500,195,'z');h.publish();
 const tokens=Array.from(h.api.tokens());assert.ok(tokens.every(Boolean));
 const controller={runtime:'esp32-p4',ui_version:12,epoch:'a',touch_distance:true,motion_locked:true,permissions:{touch:{allowed:false}}};
 h.publish({controller});h.publish({controller});
 assert.deepEqual(h.commands.filter(e=>e.action==='touch_release').map(e=>e.data.token),tokens);
 assert.deepEqual(Array.from(h.api.tokens()),[null,null]);
 assert.equal(h.get('touch-xy').captured.size,0);assert.equal(h.get('touch-z').captured.size,0);
});
test('legacy missing authoritative fields leaves all new controls disabled',()=>{const h=create({missingFields:true});h.down();assert.equal(h.count('touch_begin'),0);});
test('initial selection debounces cumulatively then applies the full accepted travel',()=>{const h=create();h.down();h.advance(10);h.move(202,202);assert.equal(h.count('touch_begin'),0);h.advance(10);h.move(220,201);assert.equal(h.last('touch_begin').data.axis,'X');h.advance(5);close(h.last('touch_delta').data.delta_mm,.2);});
test('tiny orthogonal jitter cannot release or reselect a held axis',()=>{const h=moving();h.frame();const before=h.paths('Y');h.advance(5);h.move(221,203);h.frame();assert.equal(h.count('touch_release'),0);assert.equal(h.count('touch_begin'),1);assert.deepEqual(h.paths('Y'),before);});
test('normal pointerup may arm finite server coast without the global bubbling handler cancelling it',()=>{const h=moving();const token=h.api.token();h.up();assert.equal(h.last('touch_release').data.coast,true);assert.equal(h.count('touch_brake'),0);assert.equal(h.api.token(),token);assert.ok(h.api.active());h.publish();assert.equal(h.server.coasting,true);});
test('inertia off release requests ordinary braking',()=>{const h=moving();h.inertia(false);h.up();assert.equal(h.last('touch_release').data.coast,undefined);});
test('cancel, capture loss and leaving never arm coast',()=>{for(const kind of ['pointercancel','lostpointercapture','pointerleave']){const h=moving();h.cancel(kind);assert.equal(h.last('touch_release').data.coast,undefined);}});
test('zero intent cannot arm coast even when its zero packet is dropped',()=>{const h=moving();h.advance(5);h.move(220,200);h.buffer(true);h.advance(20);h.buffer(false);h.up();assert.equal(h.last('touch_release').data.coast,undefined);});
test('rim clamp zero cannot coast stale motion, and reversal has no outward dead travel',()=>{const h=moving();h.advance(5);h.move(353,200);h.advance(20);h.move(390,200);h.frame();const paths=h.paths('X');h.buffer(true);h.advance(25);h.buffer(false);h.up();assert.equal(h.last('touch_release').data.coast,undefined);assert.deepEqual(h.paths('X'),paths);const k=create();k.down();k.advance(20);k.move(353,200);k.advance(5);k.move(390,200);k.frame();const edge=k.paths('X');k.advance(5);k.move(387,200);k.frame();assert.notDeepEqual(k.paths('X'),edge);});
test('a stale native release cannot authorize coast',()=>{const h=moving();h.up(81);assert.equal(h.last('touch_release').data.coast,undefined);});
test('regrabbing XY takes finger velocity immediately without a brake action or consumed gesture',()=>{const h=moving();h.up();h.publish();const old=h.api.token();h.down();assert.equal(h.count('touch_begin'),2);assert.notEqual(h.api.token(),old);assert.equal(h.count('touch_brake'),0);assert.equal(h.last('touch_delta').data.velocity_mm_s,0);h.advance(10);h.move(212,200);h.advance(15);assert.ok(h.last('touch_delta').data.velocity_mm_s>0);assert.equal(h.count('touch_brake'),0);h.up();assert.equal(h.last('touch_release').data.coast,true);});
test('a still regrabbed finger simply keeps sending zero velocity',()=>{const h=moving();h.up();h.publish();h.down();h.advance(60);assert.equal(h.count('touch_begin'),2);assert.equal(h.count('touch_brake'),0);assert.equal(h.last('touch_delta').data.velocity_mm_s,0);h.up();assert.equal(h.last('touch_release').data.coast,undefined);});
test('Z coast can be regrabbed with the same velocity-input path',()=>{const h=create();h.inertia();h.down('z');h.advance(20);h.move(500,180);h.advance(5);h.publish();h.up();h.publish();h.down('z');assert.equal(h.count('touch_begin'),2);assert.equal(h.last('touch_begin').data.axis,'Z');assert.equal(h.count('touch_brake'),0);h.advance(10);h.move(500,190);h.advance(15);assert.ok(h.last('touch_delta').data.velocity_mm_s>0);});
test('another axis still waits for actual idle instead of taking over a moving coast',()=>{const h=moving();h.up();h.publish();h.down('z');h.move(500,170);h.up();assert.equal(h.count('touch_brake'),1);assert.equal(h.count('touch_begin'),1);h.publish({touch:{velocity_mm_s:0,stationary:false}});h.down('z');assert.equal(h.count('touch_begin'),1);h.finish();h.down('z');h.advance(20);h.move(500,180);assert.equal(h.count('touch_begin'),2);});
test('coast tap consumes a navigation click but never intercepts global STOP',()=>{const h=moving();h.up();h.publish();h.click('nav-manual');assert.equal(h.count('navigate'),0);assert.equal(h.count('touch_brake'),1);h.click('stop');assert.equal(h.count('stop'),1);assert.equal(h.api.token(),null);});
test('a fresh post-idle control tap is not hidden behind a timed click blackout',()=>{const h=moving();h.up();h.publish();h.click('nav-manual');h.finish();h.click('nav-manual');assert.equal(h.count('navigate'),1);});
test('generic end brakes an already released coast and repeated end is idempotent',()=>{const h=moving();h.up();h.publish();h.api.end();h.api.end();assert.equal(h.count('touch_brake'),1);});
test('epoch and disconnect discard the private coast token without addressing another controller',()=>{for(const action of [h=>h.epoch('b'),h=>h.connection(false)]){const h=moving();h.up();h.publish();action(h);assert.equal(h.api.token(),null);}});
test('in-flight pre-begin idle state does not erase an unconfirmed released coast token',()=>{const h=moving({autoPublish:false});const token=h.api.token();h.up();h.publish({busy:false,operation:null,touch:{active:false,input_active:false,stationary:true,axis:null,coasting:false}});assert.equal(h.api.token(),token);h.publish();assert.equal(h.api.token(),token);});
test('release ACK plus a subsequent authoritative idle state clears an unobserved quick flick',()=>{const h=create({autoPublish:false});h.down();h.advance(20);h.move(220,200);h.advance(5);h.up();const token=h.api.token();h.publish({busy:false,operation:null,touch:{active:false,input_active:false,stationary:true,axis:null,coasting:false}});assert.equal(h.api.token(),token);h.ackRelease();assert.equal(h.api.token(),token);h.finish();assert.equal(h.api.token(),null);});
test('axis handoff waits for stationary and old contact clearance and rebases ignored motion',()=>{const h=moving();h.advance(5);h.move(220,250);h.advance(20);h.publish({touch:{stationary:false,velocity_mm_s:0}});h.move(220,240);assert.equal(h.count('touch_release'),0);h.publish({touch:{stationary:true,velocity_mm_s:0}});h.advance(5);h.move(220,234);assert.equal(h.count('touch_release'),1);h.move(220,180);h.publish({touch:{stationary:true,active:true}});h.move(220,160);assert.equal(h.count('touch_begin'),1);h.finish();h.advance(20);h.move(220,154);assert.equal(h.last('touch_begin').data.axis,'Y');h.advance(25);close(h.last('touch_delta').data.delta_mm,.06);});
test('a timeout zero permits the first new perpendicular direction after authoritative stop',()=>{const h=moving();h.advance(100);h.publish();assert.equal(h.last('touch_delta').data.velocity_mm_s,0);h.move(220,196);assert.equal(h.count('touch_release'),1);assert.equal(h.count('touch_begin'),1);});
test('Z remains one accepted CSS pixel per finger pixel with shared visual scale',()=>{const h=create();h.down('z');h.advance(20);h.move(500,195);h.frame();const scale=Number(h.get('touch-view').style.getPropertyValue('--surface-scale'));const shift=Number(h.get('touch-ticks-Z').attributes.transform.match(/translate\(0 ([^)]+)\)/)[1]);close(shift*scale,-5);h.advance(5);close(h.last('touch_delta').data.delta_mm,.05);});
test('visual coast starts only after the backend confirms the admitted job',()=>{const h=moving();h.frame();const before=h.paths('X');h.up();h.frame(30);h.frame(40);assert.deepEqual(h.paths('X'),before);h.publish();h.frame(50);h.frame(60);assert.notDeepEqual(h.paths('X'),before);});
test('read-only and nonstationary backend states cannot begin new motion',()=>{for(const action of [h=>h.owner(false),h=>h.publish({touch:{stationary:false}})]){const h=create();action(h);h.down();h.advance(20);h.move(220,200);assert.equal(h.count('touch_begin'),0);}});
test('coast pending keeps native controls locked and the selected DRO highlighted',()=>{const h=moving();h.up();h.publish();assert.ok(h.api.active());assert.equal(h.get('axis-X').classList.contains('touch-current'),true);assert.equal(h.get('touch-xy').classList.contains('x-chosen'),true);assert.ok(h.get('touch-globe-X').children.every(p=>p.attributes.class==='ring'));});
test('sphere freezes into a real boundary and reverses immediately without queued grab distance',()=>{const h=create({autoPublish:false});const bounds={absolute:{X:400,Y:325,Z:125},limits:{X:[0,400],Y:[0,650],Z:[23.5,125]},native_limits:{X:[0,400],Y:[0,650],Z:[0,125]}};h.publish(bounds);h.down();h.at(20);h.frame();const before=h.paths('X');h.move(220,200);h.frame();assert.deepEqual(h.paths('X'),before);h.at(25);h.publish(bounds);h.move(260,200);h.frame();assert.deepEqual(h.paths('X'),before);h.at(30);h.move(259,200);h.frame();assert.notDeepEqual(h.paths('X'),before);h.advance(25);assert.ok(h.last('touch_delta').data.velocity_mm_s<0);});
test('Z ribs freeze into the top limit but one reverse pixel responds',()=>{const h=create({autoPublish:false});h.publish({absolute:{Z:125},limits:{Z:[23.5,125]},native_limits:{Z:[0,125]}});h.down('z');h.at(20);h.frame();const before=h.get('touch-ticks-Z').attributes.transform;h.move(500,180);h.frame();assert.equal(h.get('touch-ticks-Z').attributes.transform,before);h.at(25);h.move(500,181);h.frame();assert.notEqual(h.get('touch-ticks-Z').attributes.transform,before);});
test('second touch finger releases the axis and rotates gain without any new motion commands',()=>{const h=create();h.inertia(true);h.finger('pointerdown',1,160,200);h.advance(20);h.finger('pointermove',1,170,200);h.advance(5);assert.equal(h.count('touch_begin'),1);h.finger('pointerdown',2,230,200);assert.equal(h.count('touch_release'),1);assert.equal(h.last('touch_release').data.coast,undefined);const deltas=h.count('touch_delta');h.finger('pointermove',2,170,260);assert.equal(h.get('touch-gain-value').textContent,'×100');h.advance(100);assert.equal(h.count('touch_begin'),1);assert.equal(h.count('touch_delta'),deltas);});
test('after twisting, a remaining finger cannot become a new drive gesture',()=>{const h=create();h.finger('pointerdown',1,160,200);h.finger('pointerdown',2,240,200);h.finger('pointermove',2,160,280);h.finger('pointerup',2,160,280);h.finger('pointermove',1,250,200);h.advance(50);assert.equal(h.count('touch_begin'),0);assert.equal(h.api.active(),true);h.finger('pointerup',1,250,200);assert.equal(h.api.active(),false);h.finish();h.finger('pointerdown',1,200,200);h.advance(20);h.finger('pointermove',1,210,200);h.advance(5);assert.equal(h.count('touch_begin'),1);close(h.last('touch_delta').data.delta_mm,1);});
test('third finger cancels rotation without starting a move',()=>{const h=create();h.finger('pointerdown',1,150,200);h.finger('pointerdown',2,250,200);h.finger('pointerdown',3,200,250);assert.equal(h.api.active(),false);assert.equal(h.count('touch_begin'),0);});
test('STOP is never consumed by a two-finger gesture',()=>{const h=create();h.finger('pointerdown',1,150,200);h.finger('pointerdown',2,250,200);h.click('stop');assert.equal(h.count('stop'),1);assert.equal(h.api.active(),false);});
test('page changes cancel gain gestures and cannot generate a drive command',()=>{const h=create();h.finger('pointerdown',1,150,200);h.finger('pointerdown',2,250,200);h.api.end();assert.equal(h.api.active(),false);assert.equal(h.count('touch_begin'),0);});
test('ordinary one-finger touch release can still admit coast',()=>{const h=create();h.inertia(true);h.finger('pointerdown',1,180,200);h.advance(20);h.finger('pointermove',1,200,200);h.advance(5);h.finger('pointerup',1,200,200);assert.equal(h.last('touch_release').data.coast,true);assert.equal(h.count('touch_brake'),0);});
test('fresh raw motion uses the current grant after delayed delivery of an older ticket',()=>{const h=create({autoPublish:false});h.at(80);h.publish({manual_input:{ticket:'issued-0'}});h.at(120);h.down();h.at(145);h.move(220,200);assert.equal(h.last('touch_begin').data.ticket,'issued-0');h.at(150);h.publish({manual_input:{ticket:'issued-100'}});h.at(160);h.flush();const packet=h.last('touch_delta').data;assert.equal(packet.age_ms,15);assert.ok(packet.velocity_mm_s>0);assert.equal(packet.ticket,'issued-100');assert.ok(160-Number(packet.ticket.split('-')[1])<150);});
test('a delayed native pointer sample or a brief ticket gap brakes without ending the held finger',()=>{
 const h=moving({native:true});const token=h.api.token();
 h.advance(20);h.move(245,200,81);h.advance(5);
 assert.equal(h.api.token(),token);assert.equal(h.last('touch_delta').data.velocity_mm_s,0);assert.equal(h.count('touch_release'),0);
 h.publish({manual_input:{}});h.move(260,200);
 h.advance(55);h.move(265,200);h.advance(20);
 assert.equal(h.api.token(),token);assert.equal(h.count('touch_begin'),1);
 close(h.last('touch_delta').data.velocity_mm_s,.05/.055);
 for(let i=0;i<45;i++){h.move(i%2?260:265,200);h.advance(50);}
 assert.equal(h.api.token(),token);assert.equal(h.count('touch_release'),0);
 h.up();assert.equal(h.last('touch_release').data.token,token);
});
test('native pauses shorter than the 100 ms raw deadline do not manufacture zero velocity',()=>{
 const h=create({native:true});h.down('z');h.advance(26);h.move(500,195);
 for(let i=1;i<=40;i++){h.advance(85);h.move(500,195-8.5*i);}
 const deltas=h.commands.filter(c=>c.action==='touch_delta');
 let brakeAt=Infinity,lastRaw=null;
 for(const [i,command] of deltas.entries()){
  assert.ok(command.at<brakeAt,`CORE would already have braked at ${brakeAt} ms before packet at ${command.at} ms`);
  assert.ok(command.data.velocity_mm_s>0);
  brakeAt=command.at+100-command.data.age_ms;
  const raw=command.at-command.data.age_ms;
  if(i&&raw!==lastRaw)close(command.data.velocity_mm_s,1);
  lastRaw=raw;
 }
 assert.equal(deltas.length,41);
 h.advance(125);assert.equal(h.count('touch_delta'),41,'the independent CORE deadline owns a missing sample');
 h.up();assert.equal(h.count('touch_release'),1);
});
test('native cross-axis jitter cannot supply a zero or refresh the last real sample',()=>{
 const h=create({native:true});h.down();h.advance(26);h.move(205,200);
 h.advance(28);h.move(205,201);h.advance(22);h.move(210,200);
 const deltas=h.commands.filter(c=>c.action==='touch_delta');
 assert.deepEqual(deltas.map(c=>c.at),[26,76]);
 close(deltas[1].data.velocity_mm_s,1);
});
test('native touch drops an unsent sample while the transport is busy',()=>{
 const h=create({native:true});h.down('z');h.advance(26);h.move(500,195);
 h.buffer(true);h.advance(50);h.move(500,190);
 h.buffer(false);h.advance(25);
 assert.equal(h.count('touch_delta'),1);
 h.advance(25);h.move(500,185);
 close(h.last('touch_delta').data.velocity_mm_s,1);
});
test('a handwheel resumes after an expired unsent batch without replaying its distance',()=>{
 const h=create({native:true,wheel:true});h.down('z');h.advance(26);h.move(500,195);
 assert.ok(h.last('touch_delta').data.velocity_mm_s>0);
 h.buffer(true);h.advance(49);h.move(500,185);h.advance(90);
 assert.equal(h.count('touch_delta'),1);
 h.buffer(false);h.move(500,180);
 const sample=h.last('touch_delta').data;
 close(sample.velocity_mm_s,.05/.09);
 assert.deepEqual(Object.keys(sample).sort(),['age_ms','sequence','ticket','token','velocity_mm_s']);
});
test('release during buffered handwheel input sends no late sample or coast',()=>{
 const h=create({native:true,wheel:true});h.down('z');h.advance(26);h.move(500,195);
 h.buffer(true);h.advance(49);h.move(500,185);h.up();
 assert.equal(h.count('touch_delta'),1);
 assert.equal(h.last('touch_release').data.coast,undefined);
});
test('multiple sphere input events are sent on time and painted only on the next animation frame',()=>{
 const h=create({native:true,wheel:true});h.frame();const before=h.paths('X');
 h.down();h.advance(26);h.move(220,200);h.advance(25);h.move(224,200);
 assert.equal(h.count('touch_delta'),2);
 assert.deepEqual(h.paths('X'),before);
 h.frame();assert.notDeepEqual(h.paths('X'),before);
});
test('the first native sample can follow touch_begin at the next timer tick',()=>{
 const h=create({native:true});h.down('z');h.advance(26);
 h.buffer(true);h.move(500,195);
 assert.equal(h.count('touch_begin'),1);assert.equal(h.count('touch_delta'),0);
 h.buffer(false);h.advance(24);
 assert.equal(h.count('touch_delta'),1);assert.equal(h.last('touch_delta').data.age_ms,24);
 close(h.last('touch_delta').data.velocity_mm_s,.05/.026);
});
test('native touch has no tuning dials and sends signed velocity only',()=>{
 const h=create({autoPublish:false,native:true,wheel:true});
 assert.ok(!h.markup().includes('touch-dial')&&!h.markup().includes('touch-regulator'));
 h.down('z');h.at(20);h.move(500,198);
 const begin=h.last('touch_begin').data;
 assert.deepEqual(Object.keys(begin).sort(),['axis','drive_mode','ticket','token']);
 assert.equal(begin.drive_mode,'velocity');
 const sample=h.last('touch_delta').data;
 assert.deepEqual(Object.keys(sample).sort(),['age_ms','sequence','ticket','token','velocity_mm_s']);
 close(sample.velocity_mm_s,1);
 h.at(50);h.move(500,190);close(h.last('touch_delta').data.velocity_mm_s,.08/.030);
 h.at(80);h.move(500,200);close(h.last('touch_delta').data.velocity_mm_s,-.1/.030);
 const before=h.count('touch_delta');h.advance(100);
 assert.equal(h.count('touch_delta'),before,'holding still adds no stale velocity messages');
 h.up();assert.equal(h.last('touch_release').data.token,begin.token);
});
test('native handwheel waits for the real direction bit and reverses without queued travel',()=>{
 const h=create({autoPublish:false,native:true,wheel:true});
 h.publish({absolute:{X:100},limits:{X:[0,100.1]},direction_block_mask:0});
 h.down();h.at(20);h.move(220,200);close(h.last('touch_delta').data.velocity_mm_s,10);
 h.at(50);h.move(233,200);close(h.last('touch_delta').data.velocity_mm_s,.13/.030);
 h.frame();const before=h.paths('X');
 h.publish({absolute:{X:100.1},direction_block_mask:2});
 h.at(80);h.move(260,200);close(h.last('touch_delta').data.velocity_mm_s,0);
 h.frame();assert.deepEqual(h.paths('X'),before,'at the real positive limit the wheel does not rotate or rewind');
 h.at(110);h.move(259,200);close(h.last('touch_delta').data.velocity_mm_s,-.01/.030);
 h.frame();assert.notDeepEqual(h.paths('X'),before,'the first inward pixel rotates it again');
 assert.equal(h.count('touch_begin'),1,'the held contact stays active');
});
test('a native limit clears a pending outward sample even if the finger stops moving',()=>{
 const h=create({autoPublish:false,native:true,wheel:true});
 h.down();h.at(20);h.move(210,200);
 h.at(25);h.move(215,200);
 assert.equal(h.count('touch_delta'),1,'a second outward sample is waiting for the normal send interval');
 h.publish({direction_block_mask:2});
 h.at(45);h.flush();
 assert.equal(h.count('touch_delta'),2);
 assert.equal(h.last('touch_delta').data.velocity_mm_s,0);
});
test('a native limit drops buffered outward travel after a stationary rim sample',()=>{
 const h=create({autoPublish:false,native:true,wheel:true});
 h.down();h.at(20);h.move(210,200);
 h.at(25);h.move(390,200);h.at(30);h.move(395,200);
 assert.equal(h.count('touch_delta'),1,'the outward delta is still pending');
 h.publish({direction_block_mask:2});
 h.at(45);h.move(394,200);
 close(h.last('touch_delta').data.velocity_mm_s,-.01/.015);
});
test('a native direction bit stops matching local coast and leaves the other direction alone',()=>{
 const h=moving({native:true});h.up();h.frame(40);const first=h.paths('X');
 h.publish({direction_block_mask:1});h.frame(60);
 assert.notDeepEqual(h.paths('X'),first,'an opposite limit does not stop the local coast');
 assert.equal(h.count('touch_brake'),0);
 const atLimit=h.paths('X'),sent=h.count('touch_delta');
 h.publish({direction_block_mask:2});
 assert.equal(h.count('touch_brake'),1,'the blocked coast sends one stop');
 h.frame(80);assert.deepEqual(h.paths('X'),atLimit,'the coast stops at its last local orientation');
 h.advance(100);assert.equal(h.count('touch_delta'),sent,'no further outward coast samples are sent');
 assert.equal(h.count('touch_brake'),1);
});
test('native pointerup sends the last speed first and regrabbing uses the same contact',()=>{
 const h=create({autoPublish:false,native:true,wheel:true});
 h.publish({absolute:{Z:50}});
 h.down('z');h.at(20);h.move(500,190);const token=h.api.token();
 h.at(27);h.move(500,189);
 assert.equal(h.count('touch_delta'),1);
 h.up();assert.deepEqual(h.commands.slice(-2).map(c=>c.action),['touch_delta','touch_release']);
 const last=h.last('touch_delta').data;
 close(last.velocity_mm_s,.01/.007);assert.equal(h.last('touch_release').data.coast,true);
 h.server.target=50.14;h.admission(false);h.at(45);h.down('z');
 assert.equal(h.last('touch_grab').data.token,token);
 h.at(70);h.move(500,196);
 assert.ok(h.last('touch_delta').data.sequence>last.sequence);
 close(h.last('touch_delta').data.velocity_mm_s,.04/.025);
});
test('native runout is finite, local and independent of the reported CORE speed and target',()=>{
 const h=moving({native:true});h.frame();const before=h.paths('X');
 h.up();const release=h.last('touch_release').data;
 assert.equal(release.coast,true);assert.ok(release.coast_ms>0&&release.coast_ms<=1500);
 h.server.target=-90000;h.server.velocity_mm_s=-85000;h.server.coast_remaining_seconds=999;
 h.frame(40);assert.notDeepEqual(h.paths('X'),before,'animation starts without a confirming state');
 h.publish();h.frame(60);
 h.advance(release.coast_ms);
 const packets=h.commands.filter(c=>c.action==='touch_delta'&&c.at>25);
 assert.ok(packets.length>2);
 for(let i=0;i<packets.length;i++){
   const sample=packets[i].data;
   assert.equal(sample.token,release.token);assert.ok(sample.velocity_mm_s>0);
   if(i){assert.ok(sample.velocity_mm_s<packets[i-1].data.velocity_mm_s);assert.equal(sample.sequence,packets[i-1].data.sequence+1);}
 }
 assert.equal(h.count('touch_brake'),1);
 const count=h.count('touch_delta');h.advance(200);assert.equal(h.count('touch_delta'),count);
});
test('a native coast contact can expire without pulling back the local wheel',()=>{
 const h=moving({native:true});const token=h.api.token();
 assert.equal(h.api.contactEnded(token),false,'a held contact stays on the ordinary end path');
 h.up();h.frame(40);const before=h.paths('X');
 assert.equal(h.api.contactEnded('wrong contact'),false);
 assert.equal(h.api.contactEnded(token),true);
 assert.equal(h.api.token(),null);
 h.frame(60);assert.notDeepEqual(h.paths('X'),before,'the browser keeps animating its own runout');
 const count=h.commands.length;h.advance(1500);assert.equal(h.commands.length,count);
 const legacy=moving();legacy.up();assert.equal(legacy.api.contactEnded(legacy.api.token()),false);
});
test('a transport stall aborts a local runout without replay or later acceleration',()=>{
 const h=moving({native:true});h.up();const count=h.count('touch_delta');
 h.buffer(true);h.advance(125);assert.equal(h.count('touch_delta'),count);assert.equal(h.count('touch_brake'),1);
 h.buffer(false);h.advance(125);assert.equal(h.count('touch_delta'),count);
});
test('TOUCH shows current per-axis maxima and hides stale or absent values without sending motion',()=>{const h=create();h.publish({axis_max_speed:{X:50,Y:50,Z:30}});const label=h.get('touch-axis-speed-limits');assert.equal(label.textContent,'Max. X 50 · Y 50 · Z 30 mm/s');assert.equal(label.hidden,false);assert.equal(h.commands.length,0);h.connection(false);assert.equal(label.hidden,true);h.connection(true);assert.equal(label.hidden,true);h.publish({axis_max_speed:{Z:30,X:'50',Y:NaN}});assert.equal(label.textContent,'Max. Z 30 mm/s');assert.equal(h.commands.length,0);});
test('unconfirmed native limits cannot start a touch move',()=>{const h=create();h.publish({motion_limits_ready:false});h.down();h.advance(20);h.move(220,200);h.advance(5);assert.equal(h.count('touch_begin'),0);assert.equal(h.count('touch_delta'),0);});
test('loss of native limit confirmation releases an existing touch without coast or a new begin',()=>{const h=moving();const begins=h.count('touch_begin'),deltas=h.count('touch_delta');h.publish({motion_limits_ready:false});assert.equal(h.count('touch_release'),1);assert.equal(h.last('touch_release').data.coast,undefined);h.move(230,200);h.advance(5);assert.equal(h.count('touch_begin'),begins);assert.equal(h.count('touch_delta'),deltas);});
console.log(`${count} production sphere/coast lifecycle tests passed.`);export{count};
