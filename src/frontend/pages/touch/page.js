"use strict";
// A short-lived batch of CSS-pixel deltas. No position queue and no device DPR.
window.PipNcTouchModel=(()=>{
  // Bridge 20 Hz samples with a current channel grant and unchanged raw age.
  const VELOCITY_SAMPLE_HOLD_MS=75;
  class VelocityStroke {
    constructor(scale,y,time,ticket,eventAgeMs=0){
      if(!Number.isFinite(scale)||scale<=0)throw new Error('Ungültige Auflösung.');
      this.scale=scale;this.y=y;this.time=time;this.rawTime=time-eventAgeMs;this.ended=false;this.last=null;this.reset();
    }
    reset(){this.delta=0;this.duration=0;this.first=null;this.latest=null;this.dirty=false;}
    discard(time,rawTime,y=this.y){this.y=y;this.time=time;this.rawTime=rawTime;this.reset();this.last=null;}
    move(y,time,ticket,eventAgeMs=0){
      if(this.ended)return false;
      const rawTime=time-eventAgeMs;
      const valid=Number.isFinite(y)&&Number.isFinite(time)&&time>=this.time&&Number.isFinite(eventAgeMs)&&eventAgeMs>=0&&eventAgeMs<=80&&rawTime>=this.rawTime&&typeof ticket==='string'&&ticket.length>0;
      const dy=this.y-y,dt=Math.max(1,Math.min(100,rawTime-this.rawTime));
      if(Number.isFinite(y))this.y=y;if(Number.isFinite(time))this.time=time;if(Number.isFinite(rawTime))this.rawTime=rawTime;
      if(!valid||!Number.isFinite(dy)||!Number.isFinite(dy*this.scale)||!Number.isFinite(this.delta+dy*this.scale)){this.reset();this.last=null;return false;}
      if(this.first===null)this.first=rawTime;
      this.delta+=dy*this.scale;this.duration+=dt;this.latest=rawTime;this.dirty=true;return true;
    }
    packet(now,ticket){
      if(this.ended)return null;
      if(typeof ticket!=='string'||!ticket){this.reset();this.last=null;return null;}
      if(this.dirty){
        // A current channel grant never changes the age of the raw movement.
        const data={delta_mm:this.delta,dt_ms:Math.max(1,Math.min(100,this.duration)),age_ms:now-this.first,ticket,velocity_mm_s:this.delta/(this.duration/1000)};
        const sampleTime=this.latest,firstTime=this.first;this.reset();
        if(!Number.isFinite(data.velocity_mm_s)||!Number.isFinite(data.age_ms)||data.age_ms<0||data.age_ms>80){this.last=null;return this.zero(ticket);}
        this.last={data,sampleTime,firstTime};return data;
      }
      if(this.last&&typeof ticket==='string'&&ticket&&Number.isFinite(now)&&now>=this.last.sampleTime&&now-this.last.sampleTime<VELOCITY_SAMPLE_HOLD_MS&&now-this.last.firstTime<=80){return {...this.last.data,ticket,age_ms:now-this.last.firstTime};}
      this.last=null;return this.zero(ticket);
    }
    zero(ticket){return typeof ticket==='string'&&ticket?{delta_mm:0,dt_ms:25,age_ms:0,ticket,velocity_mm_s:0}:null;}
    end(){this.ended=true;this.last=null;this.reset();}
  }
  function directionBlocked(state,axis,direction){
    const mask=state?.direction_block_mask,index=['X','Y','Z'].indexOf(axis);
    if(!Number.isInteger(mask)||index<0||!Number.isFinite(direction)||direction===0)return false;
    return !!(mask&(1<<(2*index+(direction>0?1:0))));
  }
  function limitFeedback(state,axis,pixels){
    if(!pixels||state?.hardware_connected===false||!state?.referenced?.[axis])return null;
    const bounds=state?.limits?.[axis],position=state?.absolute?.[axis];
    if(!Array.isArray(bounds)||!Number.isFinite(position))return null;
    const direction=Math.sign(pixels),index=direction>0?1:0,boundary=bounds[index];
    if(axis==='Z'&&direction<0&&state?.slot_z_blocked)return {axis,direction,boundary:position,position,kind:'slot_xy'};
    const scale=state?.scaling?.steps_per_mm?.[axis],step=Number.isFinite(scale)&&scale>0?1/scale:1e-7;
    if(!Number.isFinite(boundary)||(boundary-position)*direction>=step-1e-9)return null;
    const native=state?.native_limits?.[axis]?.[index],slot=state?.slot_limits?.[axis]?.[direction>0?'max':'min']?.slot;
    if(slot)return {axis,direction,boundary,position,kind:'slot',slot};
    return {axis,direction,boundary,position,kind:Number.isFinite(native)&&Math.abs(native-boundary)>1e-9?'test':'native'};
  }
  function rotationDelta(previous,angle){
    return Math.atan2(Math.sin(angle-previous),Math.cos(angle-previous));
  }
  class RotationFactor {
    constructor(value=10){this.value=Math.max(1,Math.min(100,value));this.angle=null;}
    angleOf(a,b){return Math.hypot(b.x-a.x,b.y-a.y)>=24?Math.atan2(b.y-a.y,b.x-a.x):null;}
    begin(a,b){this.angle=this.angleOf(a,b);return this.value;}
    move(a,b){
      const angle=this.angleOf(a,b),old=this.angle;this.angle=angle;
      if(angle===null||old===null)return this.value;
      const delta=rotationDelta(old,angle);
      this.value=Math.max(1,Math.min(100,Math.exp(Math.log(this.value)+delta/(Math.PI/2)*Math.log(100))));
      return this.value;
    }
  }
  function wheelFactor(value,deltaY,deltaMode){
    // Normalize mouse detents and the smaller pixel deltas of a trackpad.
    const pixels=deltaY*(deltaMode===1?16:deltaMode===2?100:1);
    const step=Math.max(-1.5,Math.min(1.5,pixels/100));
    return Math.max(1,Math.min(100,value*Math.pow(1.2,-step)));
  }
  function gainArc(value){
    const progress=Math.max(0,Math.min(1,Math.log(Math.max(1,Math.min(100,value)))/Math.log(100)));
    if(progress===0)return '';
    const angle=-Math.PI/2+progress*Math.PI/2;
    return 'M200 28A172 172 0 0 1 '+(200+172*Math.cos(angle)).toFixed(6)+' '+(200+172*Math.sin(angle)).toFixed(6);
  }
  function speedLimitText(state,fresh=true){
    if(!fresh||state?.hardware_connected===false)return '';
    const limits=state?.axis_max_speed;
    const parts=['X','Y','Z'].filter(axis=>Number.isFinite(limits?.[axis])&&limits[axis]>0)
      .map(axis=>axis+' '+limits[axis].toLocaleString('de-AT',{maximumFractionDigits:3}));
    return parts.length?'Max. '+parts.join(' · ')+' mm/s':'';
  }
  return {VelocityStroke,directionBlocked,limitFeedback,RotationFactor,rotationDelta,wheelFactor,gainArc,speedLimitText};
})();
// The approved inverse sphere grab, independent of packets and machine state.
window.PipNcTouchGeometry=(()=>{
  const radius=156,epsilon=1e-10,gridCurves={X:[],Y:[]};
  for(let i=0;i<24;i++){const theta=i*Math.PI/12,vertical=[],horizontal=[];for(let k=0;k<=72;k++){const u=-Math.PI/2+k*Math.PI/72;vertical.push([Math.cos(u)*Math.sin(theta),Math.sin(u),Math.cos(u)*Math.cos(theta)]);horizontal.push([Math.sin(u),Math.cos(u)*Math.sin(theta),Math.cos(u)*Math.cos(theta)]);}gridCurves.X.push(vertical);gridCurves.Y.push(horizontal);}
  function multiply(a,b){return[a[0]*b[0]-a[1]*b[1]-a[2]*b[2]-a[3]*b[3],a[0]*b[1]+a[1]*b[0]+a[2]*b[3]-a[3]*b[2],a[0]*b[2]-a[1]*b[3]+a[2]*b[0]+a[3]*b[1],a[0]*b[3]+a[1]*b[2]-a[2]*b[1]+a[3]*b[0]];}
  function spin(q,axis,angle){const c=Math.cos(angle/2),s=Math.sin(angle/2),r=multiply(axis==='X'?[c,0,s,0]:[c,-s,0,0],q),norm=Math.hypot(...r);return r.map(v=>v/norm);}
  function rotate(point,q){const [w,x,y,z]=q,[px,py,pz]=point,ux=y*pz-z*py,uy=z*px-x*pz,uz=x*py-y*px,uux=y*uz-z*uy,uuy=z*ux-x*uz,uuz=x*uy-y*ux;return[px+2*(w*ux+uux),py+2*(w*uy+uuy),pz+2*(w*uz+uuz)];}
  function horizon(a,b){const t=Math.max(0,Math.min(1,a[2]/(a[2]-b[2]))),x=a[0]+t*(b[0]-a[0]),y=a[1]+t*(b[1]-a[1]),n=Math.hypot(x,y);return[x/n,y/n,0];}
  function segments(points,q){const result=[];let previous=rotate(points[0],q),visible=previous[2]>=-epsilon,current=visible?[previous]:null;for(let i=1;i<points.length;i++){const next=rotate(points[i],q),shown=next[2]>=-epsilon;if(visible&&shown)current.push(next);else if(visible){current.push(horizon(previous,next));result.push(current);current=null;}else if(shown)current=[horizon(previous,next),next];previous=next;visible=shown;}if(current)result.push(current);return result;}
  function path(points,q){return segments(points,q).map(segment=>segment.map((p,i)=>(i?'L':'M')+(200+radius*p[0]).toFixed(2)+' '+(200-radius*p[1]).toFixed(2)).join('')).join('');}
  function scale(rect){return Math.max(.01,Math.min((rect.width-8)/400,(rect.height-8)/400));}
  function geometry(rect){return{cx:rect.left+rect.width/2,cy:rect.top+rect.height/2,radius:radius*scale(rect)};}
  function fromOffsets(horizontal,upward,g){const r=g.radius;if(!Number.isFinite(horizontal)||!Number.isFinite(upward)||Math.hypot(horizontal,upward)>r+1e-8)return null;const rhoX=Math.sqrt(Math.max(0,r*r-upward*upward)),rhoY=Math.sqrt(Math.max(0,r*r-horizontal*horizontal));return{geometry:g,coordinateX:horizontal,coordinateY:upward,rhoX,rhoY,angleX:rhoX>1e-8?Math.asin(Math.max(-1,Math.min(1,horizontal/rhoX))):0,angleY:rhoY>1e-8?Math.asin(Math.max(-1,Math.min(1,upward/rhoY))):0};}
  function grab(rect,x,y){const g=geometry(rect);return fromOffsets(x-g.cx,g.cy-y,g);}
  function motion(grab,axis,pixels){const key='coordinate'+axis,rho=grab['rho'+axis],angle='angle'+axis,old=grab[key],next=Math.max(-rho,Math.min(rho,old+pixels)),nextAngle=rho>1e-8?Math.asin(Math.max(-1,Math.min(1,next/rho))):0,result={pixels:next-old,radians:nextAngle-grab[angle]};grab[key]=next;grab[angle]=nextAngle;return result;}
  function dominant(dx,dy){return !dx&&!dy?null:Math.abs(dx)>=Math.abs(dy)?'X':'Y';}
  return{radius,gridCurves,spin,rotate,segments,path,scale,geometry,fromOffsets,grab,motion,dominant};
})();
// Touch page DOM
window.PipNcTouch=(()=>{
  const G=window.PipNcTouchGeometry,NS='http://www.w3.org/2000/svg';
  const el=id=>document.getElementById(id),surfaces=()=>[el('touch-xy'),el('touch-z')].filter(Boolean);
  let api=null,state=null,fresh=false,page=null,multiplier=10,ticketAt=0,lastTicket=null,timer=null,flushFirst=0,lastScale=null,parallelXY=false;
  const visual={orientations:{X:[1,0,0,0],Y:[1,0,0,0]},painted:{},phase:0,lastFrame:null,paths:{X:[],Y:[]}};
  let motionFramePending=false;
  let programSample=null;
  const PROGRAM_DISPLAY_UNITS_PER_MM=2;
  const SEND_INTERVAL_MS=25,MAX_COAST_MS=1500,COAST_DECELERATION_PX_S2=1200;
  const xyPointers=new Map(),blockedClicks=new Set();let twist=null,gestureWait=false,notifying=false;
  function rotationReset(){
    twist=null;gestureWait=false;
    const ids=[...xyPointers.keys()];xyPointers.clear();
    const pad=el('touch-xy');for(const id of ids)if(pad?.hasPointerCapture?.(id))pad.releasePointerCapture(id);
  }
  function rotationDown(event){
    const pad=el('touch-xy');
    if(event.pointerType!=='touch'||page!=='touch'||!(event.target===pad||event.target?.closest?.('#touch-xy')))return false;
    if(gestureWait){endSphere();blockClick(event);return true;}
    xyPointers.set(event.pointerId,{x:event.clientX,y:event.clientY});
    if(xyPointers.size<2)return false;
    const points=[...xyPointers.entries()];
    endSphere(true); // A second finger always releases/brakes the manual axis first.
    xyPointers.clear();for(const [id,point] of points)xyPointers.set(id,point);
    gestureWait=true;twist=new window.PipNcTouchModel.RotationFactor(multiplier);
    twist.begin(points[0][1],points[1][1]);
    for(const [id] of points)try{pad.setPointerCapture(id);}catch{}
    event.preventDefault();event.stopImmediatePropagation?.();changed();return true;
  }
  function rotationMove(event){
    if(!xyPointers.has(event.pointerId))return;
    xyPointers.set(event.pointerId,{x:event.clientX,y:event.clientY});
    if(!gestureWait)return;
    event.preventDefault();event.stopImmediatePropagation?.();
    if(twist&&xyPointers.size===2){const points=[...xyPointers.values()];multiplier=twist.move(points[0],points[1]);renderGain();}
  }
  function rotationUp(event){
    if(!xyPointers.has(event.pointerId))return;
    xyPointers.delete(event.pointerId);
    if(!gestureWait)return;
    twist=null;event.preventDefault();event.stopImmediatePropagation?.();
    if(!xyPointers.size)rotationReset();changed();
  }
  function velocityFields(axis,velocity){
    return axis==='XY'?{velocity_x_mm_s:velocity('X'),velocity_y_mm_s:velocity('Y')}:{velocity_mm_s:velocity(axis)};
  }
  const programActive=()=>['running','paused','waiting_tool'].includes(state?.program?.status);
  const nativePolicy=()=>window.PipNcPermissions?.native(state)===true;
  const independentPads=()=>nativePolicy()&&!!state?.touch?.pads;
  const xyAxes=['X','Y'];
  const parts=contact=>contact.components??[contact];
  const belongsTo=(kind,axis)=>kind==='z'?axis==='Z':axis==='X'||axis==='Y'||axis==='XY';
  const kindOf=pad=>pad===el('touch-z')?'z':'xy';
  const xyOptionLocked=()=>!nativePolicy()||gestureWait||(independentPads()?pads.xy.occupied():channels.some(pad=>pad.occupied())||state?.touch?.active);
  const supported=()=>state?.controller?.touch_distance===true&&state?.touch?.drive_mode==='velocity'&&typeof state?.touch?.stationary==='boolean'&&typeof state?.touch?.inertia_enabled==='boolean';
  function ticket(){return performance.now()-ticketAt<100?state?.manual_input?.ticket:null;}
  function ensureTimer(){
    if(timer)return;
    timer=setInterval(()=>{
      channels[flushFirst].flush();channels[1-flushFirst].flush();
      flushFirst=1-flushFirst;
    },SEND_INTERVAL_MS);
  }
  function pruneTimer(){if(!channels.some(pad=>pad.active())){clearInterval(timer);timer=null;}}
  function rect(){return el('touch-xy').getBoundingClientRect();}
  function runoutProgress(model,now){return Math.max(0,Math.min(1,(now-model.started)/model.duration));}
  function rotate(axis,amount){
    if(!amount)return;
    if(axis==='Z')visual.phase+=amount;
    else visual.orientations[axis]=G.spin(visual.orientations[axis],axis,amount);
  }
  function followProgramPosition(){
    const position=state?.absolute,program=state?.program,epoch=state?.controller?.epoch;
    // The program status also uses "running" during loading, ready and preparation.
    if(page!=='touch'||!fresh||document.hidden||state?.hardware_connected!==true||
       !program?.run_id||!['running','pausing'].includes(program.status)||
       [12,21,28].includes(program.native_phase)||
       !['X','Y','Z'].every(axis=>Number.isFinite(position?.[axis]))){
      programSample=null;
      return;
    }
    const previous=programSample;
    programSample={epoch,run:program.run_id,position};
    if(!previous||previous.run!==program.run_id||previous.epoch!==epoch)return;

    // Display confirmed travel at a fixed scale independent of the gesture gain.
    const scale=PROGRAM_DISPLAY_UNITS_PER_MM;
    rotate('X',(position.X-previous.position.X)*scale/G.radius);
    rotate('Y',(position.Y-previous.position.Y)*scale/G.radius);
    rotate('Z',(position.Z-previous.position.Z)*scale*(lastScale??1));
  }
  function changed(){
    render();
    if(notifying)return;
    notifying=true;
    try{api?.changed();}finally{notifying=false;}
  }
  function end(send=true){
    for(const pad of channels)pad.end(send,null,false,false);
    rotationReset();pruneTimer();changed();
  }
  function endSphere(preserveRotation=false){
    if(independentPads())pads.xy.end(true,null,preserveRotation,!preserveRotation);
    else if(preserveRotation){for(const pad of channels)pad.end(true,null,true,false);pruneTimer();}
    else end();
  }
  function blockClick(event){
    if(blockedClicks.size>=32)blockedClicks.delete(blockedClicks.values().next().value);
    blockedClicks.add(event.pointerId);
    event.preventDefault();event.stopImmediatePropagation?.();
  }
  function inStop(event){return ['stop','control-lock'].includes(event.target?.id)||!!event.target?.closest?.('#stop,#control-lock');}
  function coastTap(event){
    blockedClicks.delete(event.pointerId);
    if(inStop(event))return;
    if(rotationDown(event))return;
    if(independentPads()&&!xyOptionLocked()&&
       (event.target===el('touch-parallel-xy')||event.target?.closest?.('.touch-xy-option')))return;
    const pad=surfaces().find(p=>event.target===p||event.target?.closest?.('#'+p.id)===p);
    if(pad&&independentPads())return;
    const candidate=pad?pads[kindOf(pad)]:null;
    if(candidate?.regrabAxis()&&!candidate.held())return;
    if(channels.some(pad=>pad.ownsOtherPointer(event.pointerId))){end();blockClick(event);}
    else if((channels.some(pad=>pad.hasRelease())||state?.touch?.coasting)&&state?.can_control){
      for(const pad of channels)pad.brake();
      blockClick(event);
    }
  }
  function makePad(kind){
    let contact=null,released=null,runout=null;
    const status=()=>independentPads()?state.touch.pads[kind]:state?.touch;
    const idle=()=>independentPads()?(!status()||status().stationary===true&&!status().active):state?.touch?.stationary===true&&!state?.touch?.active&&!state?.busy;
    const touched=()=>status()?.active===true&&belongsTo(kind,status().axis);
    const active=()=>!!(contact||released);
    function allowed(axis){
      if(nativePolicy())return page==='touch'&&fresh&&state?.can_control===true&&supported()&&(contact?.token&&contact.axis===axis||window.PipNcPermissions.allowed(state,'touch'));
      return page==='touch'&&fresh&&state?.can_control&&state?.motion_limits_ready!==false&&supported()&&!state?.controller?.switching&&!state?.capabilities?.recover&&(!state?.busy||state?.operation==='touch')&&state?.hardware_connected!==false&&state?.controller?.diagnostics?.state!=='fault'&&!programActive()&&(state?.capabilities?.manual_unreferenced===true||['X','Y','Z'].every(a=>state?.referenced?.[a]))&&(state?.capabilities?.axes??['X','Y','Z']).includes(axis);
    }
    const usable=()=>nativePolicy()&&contact?.token?allowed(contact.axis):kind==='z'?allowed('Z'):allowed('X')&&allowed('Y');
    function regrabAxis(){
      const axis=released?.coastRequested&&!released.brakeRequested?released.axis:null;
      if(!axis)return null;
      const permitted=nativePolicy()?page==='touch'&&fresh&&state?.can_control===true&&
        state.controller.motion_locked!==true&&status()?.active&&status().axis===axis:allowed(axis);
      return permitted?axis:null;
    }
    function activeAxis(){return contact?.axis??(touched()?status().axis:null)??released?.axis??null;}
    function releaseCapture(old){old.pad.classList.remove('held');if(old.pad.hasPointerCapture?.(old.pointer))old.pad.releasePointerCapture(old.pointer);}
    function remember(old,coast=false){released={token:old.token,axis:old.axis,started:performance.now(),afterSeq:state?.seq??null,coastRequested:coast,brakeRequested:!coast,seenActive:!!old.confirmed,confirmed:false,visualRate:old.visualRate??0,desired:old.lastSentVelocity??0,duration:state?.touch?.coast_seconds??1.5,seed:null,serverAt:0,progress:0};ensureTimer();}
    function requestBrake(){
      runout=null;
      if(released?.token){if(released.brakeRequested)return;released.coastRequested=false;released.brakeRequested=true;api.command('touch_brake',{token:released.token});}
      else if(contact?.token){api.command('touch_brake',{token:contact.token});}
      else if(!independentPads()&&touched()&&state?.can_control)api.command('stop',{scope:'manual'});
    }
    function end(send=true,event=null,preserveRotation=false,notify=true){
      const old=contact;contact=null;
      if(kind==='xy'&&!preserveRotation)rotationReset();
      if(old){
        if(old.token){
          const now=performance.now(),age=event?now-event.timeStamp:Infinity;
          const validRelease=send&&event?.type==='pointerup'&&event.pointerId===old.pointer&&state?.touch?.inertia_enabled&&age>=0&&age<=80&&ticket()&&api.connectionFresh();
          const moving=part=>part.hadMotion&&now-part.lastMotionRaw<80&&part.lastIntentVelocity&&part.lastSentVelocity&&
            Math.sign(part.lastIntentVelocity)===Math.sign(part.lastSentVelocity);
          const models=old.direct&&validRelease&&now-old.lastSentRaw<80
            ?parts(old).filter(part=>moving(part)&&!part.stroke.dirty).map(part=>startRunout(part,old.scale,event.timeStamp,now)).filter(Boolean):[];
          const model=models.length?{parts:models,duration:Math.max(...models.map(part=>part.duration))}:null;
          const coast=old.direct?!!model:!!(validRelease&&moving(old)&&now-old.lastMotionRaw<75);
          if(send){
            remember(old,coast);
            if(old.direct){
              Object.assign(released,{direct:true,sequence:old.sequence,lastSentAt:old.lastSentAt,scale:old.scale});
            }
            runout=model;
            const data=coast?{token:old.token,coast:true,ticket:ticket(),age_ms:age}:{token:old.token};
            if(model)data.coast_ms=model.duration;
            if(!api.command('touch_release',data)){
              released.coastRequested=false;runout=null;
            }
          }
        }
        for(const part of parts(old))part.stroke?.end();
        releaseCapture(old);
      }
      if((!old||!old.token)&&send&&released)requestBrake();
      if(!old)runout=null;
      if(!send){released=null;runout=null;}
      if(notify){pruneTimer();changed();}
    }
    function changeAxis(old){
      if(old.token){old.stroke.end();remember(old,false);api.command('touch_release',{token:old.token});old.token=null;old.stroke=null;}
      old.waiting=true;old.axis=null;old.hadMotion=false;render();
    }
    function startAxis(axis,now,age,resuming=false){
      if(!contact||!ticket()||(resuming?regrabAxis()!==axis:!idle()||!allowed(axis)))return false;
      const bytes=new Uint8Array(16);crypto.getRandomValues(bytes);const token=[...bytes].map(b=>b.toString(16).padStart(2,'0')).join('');
      const direct=nativePolicy(),regrab=direct&&resuming,previous=regrab?released:null;
      contact.axis=axis;contact.token=previous?.token??token;contact.sequence=previous?.sequence??0;
      contact.confirmed=regrab;contact.started=now;contact.direct=direct;
      contact.accepted=0;contact.scale=previous?.scale??.001*multiplier;
      contact.components=axis==='XY'?xyAxes.map(axis=>({axis,accepted:0,hadMotion:false,lastMotionRaw:-Infinity,lastSentVelocity:0,lastIntentVelocity:0})):null;
      contact.lastSentAt=-Infinity;contact.lastSentRaw=-Infinity;
      for(const part of parts(contact)){
        part.anglePerPixel=axis==='Z'?1:1/G.geometry(rect()).radius;part.brakePending=false;
        part.stroke=new window.PipNcTouchModel.VelocityStroke(contact.scale,0,contact.anchorAt,ticket(),Math.max(0,contact.anchorAt-contact.anchorRaw));
      }
      const data=regrab?{token:contact.token,ticket:ticket(),age_ms:age}:{axis,token,ticket:ticket(),drive_mode:'velocity'};
      if(!api.command(regrab?'touch_grab':'touch_begin',data)){contact.axis=null;contact.token=null;contact.stroke=null;contact.components=null;return false;}
      return true;
    }
    function discardPendingInput(old,now,rawTime){
      old.stroke.discard(now,rawTime,-old.accepted);
      old.lastIntentVelocity=0;old.lastMotionRaw=-Infinity;old.switchAnchor=null;
    }
    function startRunout(old,scale,started,now){
      const speed=old.lastSentVelocity;
      const duration=Math.min(MAX_COAST_MS,Math.floor(Math.abs(speed)/scale*1000/COAST_DECELERATION_PX_S2));
      if(duration<=now-started||window.PipNcTouchModel.directionBlocked(state,old.axis,speed))return null;
      return {axis:old.axis,started,duration,speed,ratio:old.anglePerPixel/scale,drawn:0,blocked:false};
    }
    function drawRunout(now){
      let active=false;
      for(const model of runout?.parts??[]){
        if(model.blocked)continue;
        const progress=runoutProgress(model,now);
        const distance=model.speed*model.duration/1000*progress*(1-progress/2);
        rotate(model.axis,(distance-model.drawn)*model.ratio);
        model.drawn=distance;active=active||progress<1;
      }
      return active;
    }
    function flushRunout(now){
      if(!runout||!released?.direct||released.brakeRequested)return;
      const velocities=new Map(runout.parts.map(part=>[part.axis,part.blocked?0:part.speed*(1-runoutProgress(part,now))]));
      const grant=ticket();
      if(![...velocities.values()].some(Boolean)||!grant||now-released.lastSentAt>=100){
        drawRunout(now);requestBrake();render();return;
      }
      if(!api.transportReady()||now-released.lastSentAt<SEND_INTERVAL_MS)return;
      const data={...velocityFields(released.axis,axis=>velocities.get(axis)??0),ticket:grant,age_ms:0,token:released.token,sequence:++released.sequence};
      if(api.command('touch_delta',data))released.lastSentAt=now;
      else{requestBrake();render();}
    }
    function flushVector(old,now,currentTicket,transportReady){
      const motion=old.components.some(part=>part.stroke.dirty);
      if(!motion&&!old.components.some(part=>part.brakePending))return;
      if(!currentTicket||!transportReady){
        if(independentPads()&&currentTicket&&old.components.every(part=>!part.stroke.dirty||now-part.stroke.first<=80))return;
        for(const part of old.components)if(part.stroke.dirty)discardPendingInput(part,now,part.stroke.rawTime);
        return;
      }
      const samples=new Map(old.components.map(part=>{
        const stroke=part.stroke;
        const sample=(part.brakePending||motion)&&!stroke.dirty?stroke.zero(currentTicket):stroke.packet(now,currentTicket);
        if(window.PipNcTouchModel.directionBlocked(state,part.axis,sample.velocity_mm_s))sample.velocity_mm_s=0;
        if(!sample.velocity_mm_s)part.lastIntentVelocity=0;
        return [part.axis,sample];
      }));
      const age_ms=Math.max(...[...samples.values()].map(sample=>sample.age_ms));
      const data={...velocityFields(old.axis,axis=>samples.get(axis).velocity_mm_s),ticket:currentTicket,age_ms,token:old.token,sequence:++old.sequence};
      if(!api.command('touch_delta',data)){end();return;}
      old.lastSentAt=now;old.lastSentRaw=now-age_ms;
      for(const part of old.components){
        part.lastSentVelocity=samples.get(part.axis).velocity_mm_s;part.brakePending=false;
      }
    }
    function flush(force=false){
      if(!active())return;
      if(!fresh||!api.connectionFresh()){end(!nativePolicy());return;}
      const now=performance.now(),native=nativePolicy();
      if(!contact?.token){flushRunout(now);return;}
      if(!allowed(contact.axis)){end();return;}
      if(native&&!force&&now-contact.lastSentAt<SEND_INTERVAL_MS)return;
      const transportReady=api.transportReady();
      // touch_begin can still be leaving the browser in this same event.
      if(native&&!transportReady&&now-contact.started<SEND_INTERVAL_MS)return;
      if(contact.components){flushVector(contact,now,ticket(),transportReady);return;}
      const newSample=contact.stroke.dirty,currentTicket=ticket();
      if(contact.direct){
        if(!newSample&&!contact.brakePending){
          if(now-contact.lastMotionRaw>=100)contact.lastIntentVelocity=0;
          return;
        }
        if(!currentTicket||newSample&&(now-contact.stroke.first>80||!transportReady&&!independentPads())){
          discardPendingInput(contact,now,contact.stroke.rawTime);return;
        }
        if(!transportReady)return;
      }
      let data=contact.direct&&!newSample?contact.stroke.zero(currentTicket):contact.stroke.packet(now,currentTicket);
      if(!data)return;
      if(contact.direct&&window.PipNcTouchModel.directionBlocked(state,contact.axis,data.velocity_mm_s))data=contact.stroke.zero(currentTicket);
      if(data.velocity_mm_s===0)contact.lastIntentVelocity=0;
      if(!transportReady)return;
      const sample=contact.direct?{ticket:data.ticket,age_ms:data.age_ms,velocity_mm_s:data.velocity_mm_s}:data;
      if(api.command('touch_delta',{...sample,token:contact.token,sequence:++contact.sequence})){
        contact.lastSentAt=now;contact.lastSentVelocity=data.velocity_mm_s;contact.lastSentRaw=now-data.age_ms;contact.brakePending=false;
      }else end();
    }
    function rebase(old){
      old.rawAt=old.anchorAt=old.anchorRaw=performance.now();old.anchorX=old.x;old.anchorY=old.y;old.switchAnchor=null;old.waiting=false;old.hadMotion=false;
      if(old.kind==='xy'){
        const current=G.grab(rect(),old.x,old.y);
        if(current)old.grab=current;
        else if(old.grab){const g=old.grab;old.grab=G.fromOffsets(g.coordinateX,g.coordinateY,g.geometry);}
      }
    }
    function down(event){
      if(kind==='xy'&&gestureWait||event.button!==0||event.isPrimary===false&&(!independentPads()||event.pointerType!=='touch'))return;
      const pad=event.currentTarget;
      if(contact){if(contact.pointer!==event.pointerId)blockClick(event);return;}
      const resume=regrabAxis();
      if((!resume&&!usable())||!api.connectionFresh())return;
      if(!resume&&(released||status()?.coasting||status()?.active||!idle())){
        if(released||touched()){requestBrake();blockClick(event);}
        return;
      }
      const now=performance.now(),age=now-event.timeStamp;
      if(!ticket()||!Number.isFinite(age)||age<0||age>80)return;
      const grab=kind==='xy'?G.grab(rect(),event.clientX,event.clientY):null;if(kind==='xy'&&!grab)return;
      event.preventDefault();api.endJog();drawRunout(now);runout=null;contact={pad,kind,pointer:event.pointerId,x:event.clientX,y:event.clientY,anchorX:event.clientX,anchorY:event.clientY,rawAt:now-age,anchorAt:now,anchorRaw:now-age,grab,axis:null,token:null,stroke:null,waiting:false,switchAnchor:null,hadMotion:false,accepted:0,lastMotionRaw:-Infinity,visualRate:0,lastSentVelocity:0,lastIntentVelocity:0};
      if(resume&&startAxis(resume,now,age,true)){released=null;flush();}
      pad.setPointerCapture(event.pointerId);pad.classList.add('held');ensureTimer();changed();
    }
    function moveVector(old,horizontal,vertical,now,age,grant){
      const rawTime=now-age,dt=Math.max(1,Math.min(100,rawTime-old.rawAt))/1000;
      for(const part of old.components){
        const pixels=part.axis==='X'?horizontal:vertical;
        if(window.PipNcTouchModel.directionBlocked(state,part.axis,pixels)){
          discardPendingInput(part,now,rawTime);part.brakePending=part.lastSentVelocity!==0;continue;
        }
        const travel=G.motion(old.grab,part.axis,pixels);
        if(travel.pixels){
          old.grab=G.fromOffsets(old.grab.coordinateX,old.grab.coordinateY,old.grab.geometry);
          part.anglePerPixel=travel.radians/travel.pixels;
          part.hadMotion=true;part.lastMotionRaw=rawTime;
          api.motionIntent?.({axis:part.axis,direction:Math.sign(travel.pixels)});
        }
        part.accepted+=travel.pixels;part.lastIntentVelocity=travel.pixels*old.scale/dt;
        if(!part.stroke.move(-part.accepted,now,grant,age)){end();return false;}
        rotate(part.axis,travel.radians);
      }
      return true;
    }
    function move(event){
      const old=contact;if(!old||old.pointer!==event.pointerId)return;event.preventDefault();
      const now=performance.now(),age=now-event.timeStamp,dx=event.clientX-old.x,dy=event.clientY-old.y;
      const invalidAge=!Number.isFinite(age)||age<0||age>80,nextTicket=ticket();
      if(!usable()||(!nativePolicy()&&invalidAge)){end();return;}
      if(nativePolicy()&&(invalidAge||!nextTicket||event.timeStamp<old.rawAt)){
        // Discard delayed input and its distance, while retaining the held pointer.
        old.x=event.clientX;old.y=event.clientY;
        if(old.token){
          old.rawAt=Math.max(old.rawAt,Number.isFinite(age)&&age>=0?event.timeStamp:now);
          for(const part of parts(old)){
            discardPendingInput(part,now,old.rawAt);part.brakePending=part.lastSentVelocity!==0;
          }
        }else if(!old.waiting)rebase(old);
        return;
      }
      if(old.waiting){old.x=event.clientX;old.y=event.clientY;old.rawAt=now-age;return;}
      if(old.direct)for(const part of parts(old))if(part.stroke?.dirty&&now-part.stroke.first>80)discardPendingInput(part,now,part.stroke.rawTime);
      const first=!old.axis,totalX=event.clientX-old.anchorX,totalY=event.clientY-old.anchorY;
      const beforeSelection=old.kind==='z'&&nativePolicy()?totalY===0:
        Math.max(Math.abs(old.kind==='z'?0:totalX),Math.abs(totalY))<3;
      if(first&&beforeSelection){
        old.x=event.clientX;old.y=event.clientY;return;
      }
      const candidate=old.kind==='z'?'Z':parallelXY&&nativePolicy()?'XY':G.dominant(totalX,totalY);if(first&&!candidate)return;
      if(!first&&!old.components&&old.kind==='xy'&&old.switchAnchor&&status()?.stationary===true){const sx=event.clientX-old.switchAnchor.x,sy=event.clientY-old.switchAnchor.y;if(Math.max(Math.abs(sx),Math.abs(sy))>=3&&G.dominant(sx,sy)!==old.axis){changeAxis(old);old.x=event.clientX;old.y=event.clientY;old.rawAt=now-age;return;}}
      if(first&&!startAxis(candidate,now,age)){old.x=event.clientX;old.y=event.clientY;rebase(old);return;}
      if(old.components){
        if(!moveVector(old,first?totalX:dx,-(first?totalY:dy),now,age,nextTicket))return;
        old.x=event.clientX;old.y=event.clientY;old.rawAt=now-age;
        flush();
        if(first)render();else scheduleMotionFrame();
        return;
      }
      let pixels=old.axis==='X'?(first?totalX:dx):-(first?totalY:dy),amount=pixels;
      if(nativePolicy()&&pixels===0){old.x=event.clientX;old.y=event.clientY;return;}
      if(old.direct&&window.PipNcTouchModel.directionBlocked(state,old.axis,pixels)){
        old.x=event.clientX;old.y=event.clientY;old.rawAt=event.timeStamp;
        discardPendingInput(old,now,old.rawAt);
        old.brakePending=old.lastSentVelocity!==0;
        flush();if(first)render();return;
      }
      const blocked=!old.direct&&window.PipNcTouchModel.limitFeedback(state,old.axis,pixels);
      if(blocked){pixels=0;amount=0;api.motionLimit?.(blocked);}
      else if(old.kind==='xy'){const accepted=G.motion(old.grab,old.axis,pixels);pixels=accepted.pixels;amount=accepted.radians;}
      if(pixels){
        api.motionIntent?.({axis:old.axis,direction:Math.sign(pixels)});
        if(old.direct)old.anglePerPixel=amount/pixels;
      }
      const rawNow=now-age,dt=Math.max(1,Math.min(100,rawNow-(first?old.anchorRaw:old.rawAt)))/1000;
      old.accepted+=pixels;
      if(!old.stroke.move(-old.accepted,now,nextTicket,age)){end();return;}
      old.visualRate=amount/dt;old.lastIntentVelocity=pixels*old.scale/dt;if(pixels){old.hadMotion=true;old.lastMotionRaw=rawNow;old.switchAnchor=null;}
      rotate(old.axis,amount);
      old.x=event.clientX;old.y=event.clientY;old.rawAt=rawNow;
      if(nativePolicy())flush();
      if(first)render();
      else scheduleMotionFrame();
    }
    function animate(now,dt){
      if(runout){
        const animating=drawRunout(now);
        if(!animating&&!released?.direct)runout=null;
        return animating;
      }
      const wire=status();
      if(!released?.confirmed||released.seed===null||!wire?.active)return false;
      let rate=0;
      if(wire.coasting&&!released.brakeRequested&&released.progress<1&&wire.coast_remaining_seconds>0){const progress=Math.min(1,released.progress+(now-released.serverAt)/(released.duration*1000));rate=released.seed*(1-progress);}
      else{const initial=Math.abs(wire.coast_initial_velocity_mm_s??0),velocity=Math.abs(wire.velocity_mm_s??0);rate=released.seed*(initial?Math.min(1,velocity/initial):0);}
      rotate(released.axis,rate*dt);
      return rate!==0;
    }
    function sync(){
      const wire=status();
      if(contact&&!usable()){end();return;}
      if(runout){
        for(const part of runout.parts)if(window.PipNcTouchModel.directionBlocked(state,part.axis,part.speed))part.blocked=true;
        if(runout.parts.every(part=>part.blocked)){if(released)requestBrake();else runout=null;}
      }
      if(contact?.direct&&contact.token)for(const part of parts(contact)){
        if(window.PipNcTouchModel.directionBlocked(state,part.axis,part.lastIntentVelocity)||
          window.PipNcTouchModel.directionBlocked(state,part.axis,part.stroke.delta)){
          discardPendingInput(part,performance.now(),contact.rawAt);
          part.brakePending=part.lastSentVelocity!==0;
        }
      }
      if(contact?.token&&wire?.input_active&&wire.axis===contact.axis)contact.confirmed=true;
      if(contact?.token){
        if(wire?.stationary===true&&contact.lastIntentVelocity===0){if(!contact.switchAnchor)contact.switchAnchor={x:contact.x,y:contact.y};}
        else contact.switchAnchor=null;
        if(!touched()&&(contact.confirmed||performance.now()-contact.started>400))end(false);
      }
      if(!released)return;
      if(touched()&&wire.axis===released.axis)released.seenActive=true;
      if(!released.direct&&wire?.coasting&&wire.axis===released.axis){released.confirmed=true;const ratio=released.desired&&Math.sign(wire.coast_initial_velocity_mm_s)===Math.sign(released.desired)?Math.min(1,Math.abs(wire.coast_initial_velocity_mm_s/released.desired)):0;released.seed=released.visualRate*ratio;released.progress=wire.coast_progress??0;if(released.progress<1&&wire.coast_remaining_seconds>0)released.duration=wire.coast_remaining_seconds/(1-released.progress);released.serverAt=performance.now();}
      const newer=released.afterSeq===null?performance.now()>released.started:(state?.seq??0)>released.afterSeq;
      const acknowledgedNewState=released.releaseAcknowledged&&((state?.seq??0)>(released.ackAfterSeq??Infinity));
      if(newer&&idle()&&(released.seenActive||acknowledgedNewState||performance.now()-released.started>1200)){released=null;if(contact?.waiting)rebase(contact);}
    }
    function invalidation(){
      if(contact?.token)return ['touch_release',contact.token];
      if(released?.token&&!released.brakeRequested)return ['touch_brake',released.token];
      return null;
    }
    function up(event){
      if(contact?.pointer!==event.pointerId)return;
      if(contact.direct){
        if(event.clientX!==contact.x||event.clientY!==contact.y)move(event);
        flush(true);
      }
      if(contact?.pointer===event.pointerId)end(true,event);
    }
    function contactEnded(token){
      if(!released?.direct||released.token!==token||contact?.token===token)return false;
      released=null;
      if(contact?.waiting)rebase(contact);
      pruneTimer();render();
      return true;
    }
    const token=()=>contact?.token??released?.token??null;
    return {active,occupied:()=>active()||!!runout||touched(),touched,held:()=>!!contact,hasRelease:()=>!!released,
      ownsOtherPointer:id=>!!contact&&contact.pointer!==id,usable,regrabAxis,canUse:()=>!!regrabAxis()||usable()&&(independentPads()||!!contact||idle()||!!released||!!status()?.coasting),
      token,activeAxis,brake:requestBrake,animate,down,move,up,cancel:event=>{if(contact?.pointer===event.pointerId)end();},
      end,flush,sync,invalidation,contactEnded,
      cancelToken(id,send){if(!id||token()!==id)return false;end(send);return true;},
      commandSent(id,action,data){if(action==='touch_release'&&released?.token===data.token)released.releaseCommandId=id;},
      acknowledged(id,ok){if(ok&&released?.releaseCommandId===id){released.releaseAcknowledged=true;released.ackAfterSeq=state?.seq??null;}},
    };
  }
  const pads={xy:makePad('xy'),z:makePad('z')},channels=Object.values(pads);
  function renderGain(){
    el('touch-gain-progress').setAttribute('d',window.PipNcTouchModel.gainArc(multiplier));
    el('touch-gain-value').textContent='×'+Number(multiplier.toPrecision(3));
  }
  function setGain(value){
    // An existing stroke or its runout retains the factor it started with.
    if(page!=='touch'||!Number.isFinite(value)||value<1||value>100||gestureWait||
       (independentPads()?pads.xy.occupied():channels.some(pad=>pad.occupied())||state?.touch?.active))return false;
    multiplier=value;renderGain();return true;
  }
  function scrollGain(event){
    // Leave browser zoom and horizontal scrolling available.
    if(page!=='touch'||event.ctrlKey)return;
    const mode=event.deltaMode,dy=event.deltaY;
    if(!Number.isFinite(dy)||!dy||Math.abs(event.deltaX)>Math.abs(dy)
        ||!G.grab(rect(),event.clientX,event.clientY))return;
    event.preventDefault();
    setGain(window.PipNcTouchModel.wheelFactor(multiplier,dy,mode));
  }
  function scheduleMotionFrame(){
    if(page!=='touch'||motionFramePending)return;
    motionFramePending=true;requestAnimationFrame(frame);
  }
  function paintMotion(){
    for(const axis of ['X','Y']){
      const orientation=visual.orientations[axis];
      if(visual.painted[axis]===orientation)continue;
      for(let i=0;i<G.gridCurves[axis].length;i++)visual.paths[axis][i].setAttribute('d',G.path(G.gridCurves[axis][i],orientation));
      visual.painted[axis]=orientation;
    }
    const scale=lastScale??1;
    const phase=(((visual.phase%(16*scale))+(16*scale))%(16*scale))/scale;
    if(phase!==visual.paintedPhase){
      visual.paintedPhase=phase;
      el('touch-ticks-Z').setAttribute('transform','translate(0 '+(-phase)+')');
    }
  }
  function render(){
    if(!el('touch-xy'))return;
    el('touch-view').classList.toggle('program-motion',programSample!==null);
    if(page==='touch'){
      const scale=G.scale(rect());if(scale!==lastScale){el('touch-view').style.setProperty('--surface-scale',String(scale));lastScale=scale;}
      scheduleMotionFrame();
    }
    const sphere=pads.xy.activeAxis(),rail=pads.z.activeAxis();
    const chosen=label=>label==='Z'?rail==='Z':sphere===label||sphere==='XY';
    el('touch-xy').classList.toggle('x-chosen',chosen('X'));el('touch-xy').classList.toggle('y-chosen',chosen('Y'));el('touch-z').classList.toggle('z-chosen',chosen('Z'));
    const option=el('touch-parallel-xy');option.disabled=xyOptionLocked();option.checked=parallelXY&&nativePolicy();
    for(const pad of surfaces()){
      const channel=pads[kindOf(pad)],canUse=channel.canUse();
      const legacyLock=!independentPads()&&(channels.some(pad=>pad.active())||gestureWait||state?.touch?.active)&&!state?.capabilities?.recover;
      pad.setAttribute('aria-disabled',String(!canUse));pad.classList.toggle('unavailable',!canUse);pad.classList.toggle('touch-locked',!canUse&&legacyLock&&channel.usable());
    }
    document.querySelectorAll('[data-readout-axis]').forEach(label=>{const selected=page==='touch'&&chosen(label.dataset.readoutAxis);label.classList.toggle('touch-current',selected);label.closest?.('.coord')?.classList.toggle('touch-current',selected);});
    const limits=el('touch-axis-speed-limits'),limitText=window.PipNcTouchModel.speedLimitText(state,fresh);
    limits.textContent=limitText;limits.hidden=!limitText;
    el('touch-xy').classList.toggle('gain-adjusting',gestureWait);
    const coasting=(independentPads()?Object.values(state.touch.pads):[state?.touch]).filter(pad=>pad?.coasting);
    let note=null;
    if(!nativePolicy()&&fresh&&!supported())note={text:'Touchsteuerung veraltet · Server und Seite neu laden.',level:'error'};
    else if(!nativePolicy()&&fresh&&state?.motion_limits_ready===false)note={text:'Fahrgrenzen sind noch nicht bestätigt · Touchfahrt gesperrt.',level:'warning'};
    else if(coasting.length)note={text:coasting.map(pad=>pad.axis+' Auslauf · '+Number(pad.coast_remaining_seconds??0).toFixed(1)+' s').join(' · '),level:'info'};
    else if(state?.touch?.limited)note={text:'Tempo begrenzt.',level:'warning'};
    api?.status(note);
  }
  function frame(now){
    motionFramePending=false;
    if(page!=='touch'){visual.lastFrame=null;return;}
    const dt=visual.lastFrame===null?0:Math.min(.05,Math.max(0,(now-visual.lastFrame)/1000));visual.lastFrame=now;
    const sphereMoving=pads.xy.animate(now,dt),railMoving=pads.z.animate(now,dt);
    const animating=sphereMoving||railMoving;
    paintMotion();
    if(animating)scheduleMotionFrame();
    else visual.lastFrame=null;
  }
  function mount(){
    const section=document.createElement('section');section.id='touch-view';section.className='content-page touch-page';section.setAttribute('aria-label','Touchachsen');section.hidden=true;
    section.innerHTML=`<div class="touch-layout"><div class="touch-surfaces"><div class="touch-surface touch-sphere" id="touch-xy" tabindex="0" role="group" aria-label="X und Y Touchfläche. Faktor mit Mausrad oder durch Drehen mit zwei Fingern ändern." aria-disabled="true"><svg viewBox="0 0 400 400" preserveAspectRatio="xMidYMid meet" aria-hidden="true"><circle class="outline" cx="200" cy="200" r="156"/><g id="touch-globe-X"></g><g id="touch-globe-Y"></g><g class="touch-gain" aria-hidden="true"><path class="gain-track" d="M200 28A172 172 0 0 1 372 200"/><path id="touch-gain-progress" class="gain-progress" d="M200 28A172 172 0 0 1 372 200"/><text id="touch-gain-value" x="365" y="32">×10</text></g><path class="axis-stub stub-X" d="M25 200H39 M361 200H375"/><path class="axis-stub stub-Y" d="M200 25V39 M200 361V375"/><text class="label-X" x="12" y="200">X−</text><text class="label-X" x="388" y="200">X+</text><text class="label-Y" x="200" y="12">Y+</text><text class="label-Y" x="200" y="388">Y−</text></svg></div><div class="touch-surface touch-z" id="touch-z" tabindex="0" role="group" aria-label="Z Touchfläche" aria-disabled="true"><svg viewBox="0 0 160 400" preserveAspectRatio="xMidYMid meet" aria-hidden="true"><defs><clipPath id="touch-z-rib-clip" clipPathUnits="userSpaceOnUse"><rect x="0" y="44" width="160" height="312"/></clipPath></defs><path class="z-rail" d="M80 44V356 M73 51L80 44L87 51 M73 349L80 356L87 349"/><g clip-path="url(#touch-z-rib-clip)"><g class="z-ribs" id="touch-ticks-Z"></g></g><text class="label-Z" x="80" y="12">Z+</text><text class="label-Z" x="80" y="388">Z−</text></svg></div></div><div class="touch-toolbar"><label class="touch-xy-option"><input id="touch-parallel-xy" type="checkbox" disabled>XY gleichzeitig</label><small id="touch-axis-speed-limits" class="axis-speed-limits" aria-label="Achsgrenzen" hidden></small></div></div>`;
    el('manual-view').after(section);
    renderGain();
    for(const axis of ['X','Y'])for(const points of G.gridCurves[axis]){const path=document.createElementNS(NS,'path');path.setAttribute('class','ring');el('touch-globe-'+axis).append(path);visual.paths[axis].push(path);}
    for(let i=-12;i<=12;i++){const line=document.createElementNS(NS,'line');line.setAttribute('x1',64);line.setAttribute('x2',96);line.setAttribute('y1',200+i*16);line.setAttribute('y2',200+i*16);el('touch-ticks-Z').append(line);}
    const tab=document.createElement('button');tab.type='button';tab.className='nav-button';tab.dataset.page='touch';tab.setAttribute('aria-controls','touch-view');tab.textContent='Touch';document.querySelector('[data-page="manual"]').after(tab);
    for(const pad of surfaces()){
      const channel=pads[kindOf(pad)];
      pad.addEventListener('pointerdown',channel.down);pad.addEventListener('pointermove',channel.move);
      pad.addEventListener('contextmenu',event=>event.preventDefault());
      pad.addEventListener('pointerup',channel.up);
      for(const kind of ['pointercancel','lostpointercapture','pointerleave'])pad.addEventListener(kind,channel.cancel);
    }
    el('touch-xy').addEventListener('wheel',scrollGain,{passive:false});
    const option=el('touch-parallel-xy');
    try{parallelXY=localStorage.getItem('pipnc.touch.parallel-xy')==='1';}catch{}
    option.addEventListener('change',()=>{
      if(!xyOptionLocked()){
        parallelXY=option.checked;
        try{localStorage.setItem('pipnc.touch.parallel-xy',parallelXY?'1':'0');}catch{}
      }
      render();
    });
    document.addEventListener('pointermove',rotationMove,true);document.addEventListener('pointerup',rotationUp,true);
    document.addEventListener('pointercancel',event=>{blockedClicks.delete(event.pointerId);rotationUp(event);},true);
    document.addEventListener('lostpointercapture',event=>{if(gestureWait&&xyPointers.has(event.pointerId))endSphere();},true);
    document.addEventListener('pointerdown',coastTap,true);
    document.addEventListener('click',event=>{
      if(inStop(event))return;
      const blocked=event.pointerId===undefined?blockedClicks.size>0:blockedClicks.delete(event.pointerId);
      if(!blocked)return;
      if(event.pointerId===undefined)blockedClicks.clear();
      event.preventDefault();event.stopImmediatePropagation?.();
    },true);
    new ResizeObserver(()=>render()).observe(el('touch-xy'));
  }
  return{mount,setGain,init(value){api=value;},active:()=>channels.some(pad=>pad.active())||gestureWait,
    token:()=>channels.map(pad=>pad.token()).find(Boolean)??null,tokens:()=>channels.map(pad=>pad.token()),end,
    commandSent(id,action,data){for(const pad of channels)pad.commandSent(id,action,data);},
    acknowledged(id,ok){for(const pad of channels)pad.acknowledged(id,ok);},
    contactEnded:token=>channels.some(pad=>pad.contactEnded(token)),
    cancelToken:(token,send=true)=>channels.some(pad=>pad.cancelToken(token,send)),
    update(next,context){
      const previousEpoch=state?.controller?.epoch;state=next;fresh=context.fresh;page=context.page;
      const current=next?.manual_input?.ticket;if(current!==lastTicket){lastTicket=current;ticketAt=performance.now();}
      const invalid=previousEpoch!==next?.controller?.epoch||!fresh||!state?.can_control||(nativePolicy()?state.controller.motion_locked===true:(state?.motion_limits_ready===false||state?.capabilities?.recover||state?.hardware_connected===false||state?.controller?.diagnostics?.state==='fault'));
      if((channels.some(pad=>pad.occupied())||gestureWait)&&invalid){
        const send=previousEpoch===next?.controller?.epoch&&fresh&&!!state?.can_control;
        const releases=channels.map(pad=>pad.invalidation()).filter(Boolean);
        // Clear both local contacts before a callback can re-enter with this snapshot.
        if(releases.length||channels.some(pad=>pad.active())||gestureWait)end(false);
        else for(const pad of channels)pad.end(false,null,false,false);
        if(send)for(const [action,token] of releases)api.command(action,{token});
      }
      if(page!=='touch'&&channels.some(pad=>pad.active()))end();
      else for(const pad of channels)pad.sync();
      followProgramPosition();pruneTimer();render();
    }};
})();
