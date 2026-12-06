import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {runInNewContext,Script} from 'node:vm';
const source=readFileSync(new URL('../../src/frontend/panel.js',import.meta.url),'utf8');new Script(source);
function harness(){
 let now=0,id=0,manualEnds=0;const nodes=new Map(),commands=[];
 class Node{
  constructor(){this.listeners=new Map();this.children=[];this.attributes={};this.dataset={};this.hidden=false;this.disabled=false;this.clientWidth=180;this.captured=new Set();this.style={setProperty:(key,value)=>{this.attributes[key]=value;}};const classes=new Set();this.classList={add:key=>classes.add(key),toggle:(key,on)=>on?classes.add(key):classes.delete(key)};}
  set id(value){this._id=value;nodes.set(value,this);}get id(){return this._id;}
  set innerHTML(html){for(const [,id] of html.matchAll(/id="([^"]+)"/g)){const n=new Node();n.id=id;this.children.push(n);}}
  setAttribute(key,value){this.attributes[key]=String(value);}append(...children){this.children.push(...children);}before(){}replaceWith(){}
  querySelector(selector){return this.children.find(node=>selector==='.'+node.className)??this.children.map(node=>node.querySelector(selector)).find(Boolean)??null;}
  addEventListener(type,callback){this.listeners.set(type,callback);}getBoundingClientRect(){return {left:0,top:0,width:180,height:50};}
  contains(node){return this===node||this.children.some(child=>child.contains(node));}
  closest(selector){return selector==='button'?this:null;}
  setPointerCapture(id){this.captured.add(id);}hasPointerCapture(id){return this.captured.has(id);}releasePointerCapture(id){this.captured.delete(id);this.emit('lostpointercapture',{pointerId:id});}
  emit(type,values={}){let blocked=false;this.listeners.get(type)?.({button:0,isPrimary:true,pointerId:1,clientX:20,clientY:20,preventDefault(){blocked=true;},stopImmediatePropagation(){blocked=true;},...values});return blocked;}
 }
 const get=id=>{if(!nodes.has(id)){const n=new Node();n.id=id;}return nodes.get(id);};
 const programs=new Node();programs.className='program-shell';
 get('stop');get('claim');get('recover');get('control-fault');get('home');
 const context={window:{},document:{getElementById:id=>nodes.get(id)??null,querySelector:selector=>selector==='.program-shell'?programs:null,createElement:()=>new Node()},performance:{now:()=>now}};
 runInNewContext(source.slice(0,source.indexOf('const $ =')),context);
 runInNewContext(source.slice(source.indexOf('function controlGestureGuard('),source.indexOf('const signalNodes')),context);
 const gate=context.window.PipNcControlGate;
 gate.mount({command(action){commands.push({id:++id,action});gate.commandSent(id,action);return true;},changed(){},endManual(){manualEnds++;}});
 const update=(owned=false,fresh=true,readonly=false,recover=false,available=undefined,motion_locked=false,program=null)=>gate.update({can_control:owned,control_available:available,hardware_connected:false,controller:{motion_locked},capabilities:{recover},program},{fresh,observerOnly:readonly});update();
 const slider=get('claim');
 return{gate,get,slider,programs,commands,update,manualEnds:()=>manualEnds,
 drag({from=20,to=142,y=20,duration=180}={}){slider.emit('pointerdown',{clientX:from});now+=duration/2;slider.emit('pointermove',{clientX:to,clientY:y});now+=duration/2;slider.emit('pointerup',{clientX:to,clientY:y});},advance(ms){now+=ms;}};
}
let count=0;const test=(name,run)=>{try{run();count++;}catch(e){e.message=name+': '+e.message;throw e;}};
test('locked transport is covered and inert while Stop remains visible',()=>{const h=harness();assert.equal(h.slider.hidden,false);assert.equal(h.programs.inert,true);assert.equal(h.programs.style.visibility,'hidden');assert.equal(h.get('stop').hidden,false);assert.equal(h.get('home').hidden,true);});
test('one tap never unlocks',()=>{const h=harness();h.drag({to:20});assert.equal(h.commands.length,0);});
test('partial swipes spring back without claiming',()=>{for(const opts of [{to:90},{to:130}]){const h=harness();h.drag(opts);assert.equal(h.commands.length,0);assert.equal(h.slider.attributes['aria-valuenow'],'0');}});
test('tapping the far end of the track cannot jump to unlocked',()=>{const h=harness();h.drag({from:140,to:160});assert.equal(h.commands.length,0);});
test('completed deliberate swipe sends exactly one claim after release',()=>{const h=harness();h.slider.emit('pointerdown');h.advance(150);h.slider.emit('pointermove',{clientX:142});assert.equal(h.commands.length,0);h.slider.emit('pointerup',{clientX:142});assert.deepEqual(h.commands.map(x=>x.action),['take_control']);assert.equal(h.gate.busy(),true);h.update(true);assert.equal(h.slider.hidden,true);assert.equal(h.programs.inert,false);assert.equal(h.get('home').hidden,false);});
test('readonly and disconnected views cannot claim',()=>{for(const opts of [[false,true,true],[false,false,false]]){const h=harness();h.update(...opts);h.drag();assert.equal(h.commands.length,0);}});
test('losing the connection replaces Bedienen with the disabled Verbindung fehlt slider',()=>{
 const h=harness();h.update(true);h.update(true,false);
 assert.equal(h.slider.hidden,false);assert.equal(h.slider.attributes['aria-disabled'],'true');
 assert.equal(h.get('claim-caption').textContent,'Verbindung fehlt');assert.equal(h.programs.inert,true);
 h.update(false);assert.equal(h.get('claim-caption').textContent,'Bedienen');
});
test('pointercancel never claims',()=>{const h=harness();h.slider.emit('pointerdown');h.advance(150);h.slider.emit('pointermove',{clientX:142});h.slider.emit('pointercancel');h.slider.emit('pointerup',{clientX:142});assert.equal(h.commands.length,0);});
test('a vertical departure cancels the swipe',()=>{const h=harness();h.drag({y:90});assert.equal(h.commands.length,0);});
test('second pointer cancels a nearly complete unlock',()=>{const h=harness();h.slider.emit('pointerdown');h.advance(150);h.slider.emit('pointermove',{clientX:142});h.slider.emit('pointerdown',{pointerId:2,isPrimary:false});h.slider.emit('pointerup',{clientX:142});assert.equal(h.commands.length,0);});
test('Lock hides idle program controls immediately and the owned slider still says Bedienen',()=>{
 const h=harness();h.update(true);h.get('control-lock').onclick();assert.equal(h.manualEnds(),1);assert.deepEqual(h.commands.map(x=>x.action),['release_control']);assert.equal(h.programs.inert,true);assert.equal(h.get('stop').hidden,false);
 h.update(true,true,false,false,true,true);assert.equal(h.slider.hidden,false);assert.equal(h.gate.busy(),false);assert.equal(h.get('claim-caption').textContent,'Bedienen');assert.equal(h.programs.style.visibility,'hidden');assert.equal(h.get('home').hidden,true);
 h.drag();assert.deepEqual(h.commands.map(x=>x.action),['release_control','take_control']);h.update(true,true,false,false,true,true);assert.equal(h.gate.busy(),true,'old owned-but-locked echoes do not acknowledge unlock');
 h.update(true,true,false,false,false,false);assert.equal(h.gate.busy(),false);assert.equal(h.slider.hidden,true);assert.equal(h.programs.inert,false);assert.equal(h.manualEnds(),1);
});
test('a locked operator can pause a running program until it no longer accepts Pause',()=>{
 const h=harness(),program={status:'running',can_pause:true};
 const update=(locked,changes={})=>h.update(true,true,false,false,true,locked,{...program,...changes});
 update(false);h.get('control-lock').onclick();assert.equal(h.programs.inert,false);
 update(true);assert.equal(h.programs.style.visibility,'');assert.equal(h.get('claim-caption').textContent,'Bedienen');
 for(const changes of [{can_pause:false},{status:'pausing'},{status:'paused'},{status:'completed'}]){
   update(true,changes);assert.equal(h.programs.inert,true);assert.equal(h.programs.style.visibility,'hidden');
 }
 assert.deepEqual(h.commands.map(x=>x.action),['release_control']);assert.equal(h.get('stop').hidden,false);
 const css=readFileSync(new URL('../../src/frontend/pages.css',import.meta.url),'utf8');assert.match(css,/\.control-shell\.motion-locked #claim\.confirm-slider\s*\{grid-column:1 \/ 3\}/);assert.match(css,/\.control-shell\.motion-locked \.control-actions\s*\{grid-column:3\}/);
});
test('backend rejection restores the locked slider',()=>{const h=harness();h.drag();h.gate.reply(h.commands[0].id,false);assert.equal(h.gate.busy(),false);assert.equal(h.slider.attributes['aria-valuenow'],'0');assert.equal(h.slider.hidden,false);});
test('Enter and Space cannot unlock with a single key press',()=>{const h=harness();for(const key of ['Enter',' ']){h.slider.emit('keydown',{key});h.slider.emit('keyup',{key});}assert.equal(h.commands.length,0);});
test('keyboard requires deliberate repeated right arrows',()=>{const h=harness();for(let i=0;i<10;i++)h.slider.emit('keydown',{key:'ArrowRight'});h.slider.emit('keyup',{key:'ArrowRight'});assert.deepEqual(h.commands.map(x=>x.action),['take_control']);});
test('a quick complete swipe remains valid without a timing hurdle',()=>{const h=harness();h.drag({duration:50});assert.deepEqual(h.commands.map(x=>x.action),['take_control']);});
test('program controls, acknowledgement and the fault hint share one slot beside Lock',()=>{
 const h=harness();h.update(true,true,false,true);
 const shell=h.get('control-shell'),area=shell.querySelector('.control-area'),actions=area.querySelector('.control-actions');
 assert.deepEqual(actions.children,[h.programs,h.get('recover'),h.get('control-fault')]);
 assert.ok(area.children.includes(h.get('control-lock'))&&area.children.includes(h.slider));
 assert.deepEqual(shell.children,[area,h.get('stop')]);
 assert.equal(h.get('recover').hidden,false);assert.equal(h.get('home').hidden,true);
 assert.equal(h.programs.style.visibility,'hidden');assert.equal(h.programs.inert,true);
 assert.equal(h.get('stop').hidden,false);assert.equal(h.get('control-lock').hidden,false);
 assert.equal(h.commands.length,0);
});
test('recovery still requires the deliberate control grant',()=>{const h=harness();h.update(false,true,false,true);assert.equal(h.get('recover').hidden,true);assert.equal(h.slider.hidden,false);assert.equal(h.get('stop').hidden,false);assert.equal(h.commands.length,0);});
test('clearing recovery restores the original program controls',()=>{const h=harness();h.update(true,true,false,true);h.update(true,true,false,false);assert.equal(h.get('recover').hidden,true);assert.equal(h.programs.inert,false);assert.equal(h.programs.style.visibility,'');});
test('native Quittieren follows its own event and permission for the entire press',()=>{
 const h=harness(),controller={runtime:'esp32-p4',ui_version:12,epoch:'A',core_state:'STOP',core_ack_id:1,
   permissions:{event_ack:{allowed:true},file_save:{allowed:true}}};
 const view={can_control:true,controller},shell=h.get('control-shell'),recover=h.get('recover');
 const update=()=>h.gate.update(view,{fresh:true,observerOnly:false});
 const press=()=>shell.emit('pointerdown',{target:recover});
 const release=()=>{shell.emit('pointerup',{target:recover});return shell.emit('click',{target:recover,detail:1});};
 update();press();controller.permissions.file_save.allowed=false;update();assert.equal(release(),false);
 press();controller.core_ack_id=2;update();assert.equal(release(),true);
 press();controller.permissions.event_ack.allowed=false;update();controller.permissions.event_ack.allowed=true;update();assert.equal(release(),true);
 press();controller.epoch='B';update();assert.equal(release(),true);
 press();assert.equal(release(),false);
});
test('locking hides the common acknowledgement and keeps STOP available',()=>{
 const h=harness(),view={can_control:true,controller:{runtime:'esp32-p4',ui_version:12,epoch:'A',
   core_ack_id:42,core_ack_required_bits:2,permissions:{release_control:{allowed:true},take_control:{allowed:true}}}};
 const update=()=>h.gate.update(view,{fresh:true,observerOnly:false});
 update();assert.equal(h.get('recover').hidden,false);assert.equal(h.get('control-fault').hidden,true);
 h.get('control-lock').onclick();
 assert.equal(h.slider.hidden,false);assert.equal(h.get('recover').hidden,true);assert.equal(h.get('control-fault').hidden,true);assert.equal(h.get('stop').hidden,false);
 view.controller.motion_locked=true;update();assert.equal(h.get('recover').hidden,true);
 view.controller.motion_locked=false;update();assert.equal(h.get('recover').hidden,false);
 view.controller.core_ack_id=null;view.capabilities={recover:true};
 update();assert.equal(h.get('recover').hidden,true);assert.equal(h.get('control-fault').hidden,false);
 assert.equal(h.programs.style.visibility,'hidden');assert.equal(h.get('home').hidden,true);
 h.get('control-lock').onclick();assert.equal(h.get('control-fault').hidden,true);
 const css=readFileSync(new URL('../../src/frontend/pages.css',import.meta.url),'utf8');
 assert.match(css,/\.control-shell\[data-state="fault"\] \.control-actions \{grid-column:1 \/ 3\}/);
 assert.match(css,/\.control-recover,\.control-fault \{width:100%;height:50px;/);
 assert.match(css,/\.control-fault \{display:grid;place-items:center;align-self:start;/);
});
test('the machine-off code shows an amber Ausgeschaltet in the shared fault slot',()=>{
 const h=harness(),controller={runtime:'esp32-p4',ui_version:12,core_state:'STOP',permissions:{release_control:{allowed:true}},
   diagnostics:{primary:{severity:'warning',message:{id:6004}}}};
 const view={can_control:true,controller};
 const update=(fresh=true)=>h.gate.update(view,{fresh,observerOnly:false});
 const notice=h.get('control-fault');
 update();assert.equal(notice.hidden,false);assert.equal(notice.textContent,'Ausgeschaltet');assert.equal(notice.dataset.level,'warning');
 assert.equal(h.programs.inert,true);assert.equal(h.get('recover').hidden,true);assert.equal(h.get('stop').hidden,false);
 controller.diagnostics.primary={severity:'critical',message:{id:1014}};
 update();assert.equal(notice.textContent,'Störung');assert.equal(notice.dataset.level,'critical');
 controller.diagnostics.primary={severity:'warning',message:{id:6004}};
 update(false);assert.equal(notice.hidden,true);assert.equal(h.get('claim-caption').textContent,'Verbindung fehlt');
});
test('an ordinary touch rejection cannot release an already owned control gate',()=>{const h=harness();h.update(true);h.gate.commandSent(42,'touch_delta');h.gate.reply(42,false);h.update(true);assert.equal(h.gate.busy(),false);assert.equal(h.slider.hidden,true);assert.equal(h.get('control-lock').hidden,false);assert.equal(h.manualEnds(),0);assert.equal(h.commands.length,0);});
test('explicit unavailable ownership disables claiming without denying maintenance on a deliberately stopped machine',()=>{
  const h=harness();h.update(false,true,false,false,false);assert.equal(h.slider.attributes['aria-disabled'],'true');assert.equal(h.get('claim-caption').textContent,'Nicht verfügbar');h.drag();assert.equal(h.commands.length,0);
  h.update(false,true,false,false,true);h.drag();assert.equal(h.commands[0].action,'take_control','Fresh transport permits maintenance ownership despite hardware_connected=false');
});
test('current owner can release while acquisition is unavailable for other windows',()=>{
  const h=harness();h.update(true,true,false,false,false);assert.equal(h.get('control-lock').hidden,false);h.get('control-lock').onclick();assert.equal(h.commands[0].action,'release_control');
});
test('freshness and ownership-availability changes cancel an old swipe rather than rearming its release',()=>{
  for(const unavailable of ['stale','foreign']){
    const h=harness();h.slider.emit('pointerdown');h.slider.emit('pointermove',{clientX:142});
    h.update(false,unavailable!=='stale',false,false,unavailable==='foreign'?false:true);
    h.update(false,true,false,false,true);h.slider.emit('pointerup',{clientX:142});assert.equal(h.commands.length,0,unavailable);
    h.drag();assert.equal(h.commands.length,1);
  }
});
test('UI12 claim/unlock/release presentation follows native permission and never replays a changed matrix gesture',()=>{
 const h=harness(),permissions={take_control:{allowed:false},release_control:{allowed:false}},view={can_control:false,control_available:true,controller:{runtime:'esp32-p4',ui_version:12,epoch:'A',permissions}};
 h.gate.update(view,{fresh:true,observerOnly:false});assert.equal(h.slider.attributes['aria-disabled'],'true');h.drag();assert.equal(h.commands.length,0);
 permissions.take_control.allowed=true;view.control_available=false;h.gate.update(view,{fresh:true,observerOnly:false});assert.equal(h.slider.attributes['aria-disabled'],'false');h.slider.emit('pointerdown',{clientX:20});permissions.take_control.allowed=false;h.gate.update(view,{fresh:true,observerOnly:false});permissions.take_control.allowed=true;h.gate.update(view,{fresh:true,observerOnly:false});h.slider.emit('pointerup',{clientX:142});assert.equal(h.commands.length,0);
 view.can_control=true;h.gate.update(view,{fresh:true,observerOnly:false});assert.equal(h.get('control-lock').disabled,true);permissions.release_control.allowed=true;h.gate.update(view,{fresh:true,observerOnly:false});assert.equal(h.get('control-lock').disabled,false);
 h.gate.update(view,{fresh:false,observerOnly:false});assert.equal(h.get('control-lock').disabled,true);
});
console.log(`${count} deliberate control slider lifecycle tests passed.`);
