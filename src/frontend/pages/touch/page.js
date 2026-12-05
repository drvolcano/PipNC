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
  return {VelocityStroke,limitFeedback,RotationFactor,rotationDelta,wheelFactor,gainArc,speedLimitText};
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
  function fromOffsets(horizontal,upward,g){const r=g.radius;if(!Number.isFinite(horizontal)||!Number.isFinite(upward)||Math.hypot(horizontal,upward)>r+1e-8)return null;const rhoX=Math.sqrt(Math.max(0,r*r-upward*upward)),rhoY=Math.sqrt(Math.max(0,r*r-horizontal*horizontal));return{geometry:g,fixedX:horizontal,fixedY:upward,coordinateX:horizontal,coordinateY:upward,rhoX,rhoY,angleX:rhoX>1e-8?Math.asin(Math.max(-1,Math.min(1,horizontal/rhoX))):0,angleY:rhoY>1e-8?Math.asin(Math.max(-1,Math.min(1,upward/rhoY))):0};}
  function grab(rect,x,y){const g=geometry(rect);return fromOffsets(x-g.cx,g.cy-y,g);}
  function motion(grab,axis,pixels){const key='coordinate'+axis,rho=grab['rho'+axis],angle='angle'+axis,old=grab[key],next=Math.max(-rho,Math.min(rho,old+pixels)),nextAngle=rho>1e-8?Math.asin(Math.max(-1,Math.min(1,next/rho))):0,result={pixels:next-old,radians:nextAngle-grab[angle]};grab[key]=next;grab[angle]=nextAngle;return result;}
  function dominant(dx,dy){return !dx&&!dy?null:Math.abs(dx)>=Math.abs(dy)?'X':'Y';}
  return{radius,gridCurves,spin,rotate,segments,path,scale,geometry,fromOffsets,grab,motion,dominant};
})();
// Touch page DOM
window.PipNcTouch=(()=>{
  const G=window.PipNcTouchGeometry,NS='http://www.w3.org/2000/svg';
  const el=id=>document.getElementById(id),surfaces=()=>[el('touch-xy'),el('touch-z')].filter(Boolean);
  let api=null,state=null,fresh=false,page=null,contact=null,released=null,multiplier=10,ticketAt=0,lastTicket=null,timer=null,blockedClick=false,lastScale=null;
  const gains={p:5,v:.60,d:.50,f:0};
  const gainDials={
    p:{max:30,step:.1,label:'P Positionskorrektur pro Sekunde'},
    v:{max:2,step:.05,label:'V Faktor der Geschwindigkeitsvorsteuerung'},
    d:{max:2,step:.05,label:'D Faktor der Geschwindigkeitskorrektur'},
    f:{max:50,step:1,label:'F Filterzeit in Millisekunden',unit:'ms'}
  };
  let activeDial=null;
  const visual={orientations:{X:[1,0,0,0],Y:[1,0,0,0]},painted:{},phase:0,lastFrame:null,paths:{X:[],Y:[]}};
  let motionFramePending=false;
  const SEND_INTERVAL_MS=25;
  const xyPointers=new Map();let twist=null,gestureWait=false;
  function rotationReset(){
    twist=null;gestureWait=false;
    const ids=[...xyPointers.keys()];xyPointers.clear();
    const pad=el('touch-xy');for(const id of ids)if(pad?.hasPointerCapture?.(id))pad.releasePointerCapture(id);
  }
  function rotationDown(event){
    const pad=el('touch-xy');
    if(activeDial||event.pointerType!=='touch'||page!=='touch'||!(event.target===pad||event.target?.closest?.('#touch-xy')))return false;
    if(gestureWait){end();event.preventDefault();event.stopImmediatePropagation?.();return true;}
    xyPointers.set(event.pointerId,{x:event.clientX,y:event.clientY});
    if(xyPointers.size<2)return false;
    const points=[...xyPointers.entries()];
    end(true,null,true); // A second finger always releases/brakes the manual axis first.
    xyPointers.clear();for(const [id,point] of points)xyPointers.set(id,point);
    gestureWait=true;twist=new window.PipNcTouchModel.RotationFactor(multiplier);
    twist.begin(points[0][1],points[1][1]);
    for(const [id] of points)try{pad.setPointerCapture(id);}catch{}
    event.preventDefault();event.stopImmediatePropagation?.();render();api.changed();return true;
  }
  function rotationMove(event){
    if(!xyPointers.has(event.pointerId))return;
    xyPointers.set(event.pointerId,{x:event.clientX,y:event.clientY});
    if(!gestureWait)return;
    event.preventDefault();event.stopImmediatePropagation?.();
    if(twist&&xyPointers.size===2){const points=[...xyPointers.values()];multiplier=twist.move(points[0],points[1]);render();}
  }
  function rotationUp(event){
    if(!xyPointers.has(event.pointerId))return;
    xyPointers.delete(event.pointerId);
    if(!gestureWait)return;
    twist=null;event.preventDefault();event.stopImmediatePropagation?.();
    if(!xyPointers.size)rotationReset();render();api.changed();
  }
  const programActive=()=>['running','paused','waiting_tool'].includes(state?.program?.status);
  const nativePolicy=()=>window.PipNcPermissions?.native(state)===true;
  const wheelMode=()=>nativePolicy()&&state?.touch?.drive_mode==='handwheel';
  const gainsLocked=()=>!!(contact||released||gestureWait||state?.touch?.active);
  const supported=()=>state?.controller?.touch_distance===true&&(state?.touch?.drive_mode==='velocity'||wheelMode())&&typeof state?.touch?.stationary==='boolean'&&typeof state?.touch?.inertia_enabled==='boolean';
  function allowed(axis){
    if(nativePolicy())return page==='touch'&&fresh&&state?.can_control===true&&supported()&&(contact?.token&&contact.axis===axis||window.PipNcPermissions.allowed(state,'touch'));
    return page==='touch'&&fresh&&state?.can_control&&state?.motion_limits_ready!==false&&supported()&&!state?.controller?.switching&&!state?.capabilities?.recover&&(!state?.busy||state?.operation==='touch')&&state?.hardware_connected!==false&&state?.controller?.diagnostics?.state!=='fault'&&!programActive()&&(state?.capabilities?.manual_unreferenced===true||['X','Y','Z'].every(a=>state?.referenced?.[a]))&&(state?.capabilities?.axes??['X','Y','Z']).includes(axis);
  }
  const usable=kind=>nativePolicy()&&contact?.token&&contact.kind===kind?allowed(contact.axis):kind==='z'?allowed('Z'):allowed('X')&&allowed('Y');
  const idle=()=>state?.touch?.stationary===true&&!state?.touch?.active&&!state?.busy;
  function regrabAxis(kind){
    const axis=released?.coastRequested&&!released.brakeRequested?released.axis:null;
    if(!axis||(kind==='z')!==(axis==='Z'))return null;
    const permitted=wheelMode()?page==='touch'&&fresh&&state?.can_control===true&&
      state.controller.motion_locked!==true&&state.touch.active&&state.touch.axis===axis:allowed(axis);
    return permitted?axis:null;
  }
  function ticket(){return performance.now()-ticketAt<100?state?.manual_input?.ticket:null;}
  function ensureTimer(){if(!timer)timer=setInterval(flush,SEND_INTERVAL_MS);}
  function pruneTimer(){if(!contact&&!released){clearInterval(timer);timer=null;}}
  function activeAxis(){return contact?.axis??(state?.touch?.active?state.touch.axis:null)??released?.axis??null;}
  function releaseCapture(old){old.pad.classList.remove('held');if(old.pad.hasPointerCapture?.(old.pointer))old.pad.releasePointerCapture(old.pointer);}
  function remember(old,coast=false){released={token:old.token,axis:old.axis,started:performance.now(),afterSeq:state?.seq??null,coastRequested:coast,brakeRequested:!coast,seenActive:!!old.confirmed,confirmed:false,visualRate:old.visualRate??0,desired:old.lastSentVelocity??0,duration:state?.touch?.coast_seconds??1.5,seed:null,serverAt:0,progress:0};ensureTimer();}
  function requestBrake(){
    if(released?.token){if(released.brakeRequested)return;released.coastRequested=false;released.brakeRequested=true;api.command('touch_brake',{token:released.token});}
    else if(contact?.token){api.command('touch_brake',{token:contact.token});}
    else if(state?.touch?.active&&state?.can_control)api.command('stop',{scope:'manual'});
  }
  function end(send=true,event=null,preserveRotation=false){
    const old=contact;contact=null;
    activeDial?.cancel();
    if(!preserveRotation)rotationReset();
    if(old){
      old.stroke?.end();
      if(old.token){
        const age=event?performance.now()-event.timeStamp:Infinity;
        const validRelease=send&&event?.type==='pointerup'&&event.pointerId===old.pointer&&!old.brakeOnly&&state?.touch?.inertia_enabled&&age>=0&&age<=80&&ticket()&&api.connectionFresh();
        const coast=!!(validRelease&&(old.wheel?performance.now()-old.lastMotionRaw<80:
          old.hadMotion&&performance.now()-old.lastMotionRaw<75&&old.lastIntentVelocity&&old.lastSentVelocity&&Math.sign(old.lastIntentVelocity)===Math.sign(old.lastSentVelocity)));
        if(send){
          remember(old,coast);
          if(old.wheel){
            const target=old.wheelOrigin+old.accepted*old.wheelScale;
            Object.assign(released,{wheel:true,sequence:old.sequence,wheelScale:old.wheelScale,
              wheelTarget:target,wheelDrawn:target,wheelRatio:old.wheelRatio});
          }
          api.command('touch_release',{token:old.token,...(coast?{coast:true,ticket:ticket(),age_ms:age}:{})});
        }
      }
      releaseCapture(old);
    }
    if((!old||!old.token)&&send&&released)requestBrake();
    if(!send)released=null;
    pruneTimer();render();api?.changed();
  }
  function changeAxis(old,now){
    if(old.token){old.stroke.end();remember(old,false);api.command('touch_release',{token:old.token});old.token=null;old.stroke=null;}
    old.waiting=true;old.axis=null;old.hadMotion=false;old.at=now;render();
  }
  function startAxis(axis,now,age,resuming=false){
    if(!contact||!ticket()||(resuming?regrabAxis(contact.kind)!==axis:!idle()||!allowed(axis)))return false;
    const bytes=new Uint8Array(16);crypto.getRandomValues(bytes);const token=[...bytes].map(b=>b.toString(16).padStart(2,'0')).join('');
    const wheel=wheelMode(),regrab=wheel&&resuming;
    contact.axis=axis;contact.token=regrab?released.token:token;contact.sequence=regrab?released.sequence:0;
    contact.confirmed=regrab;contact.started=now;contact.accepted=0;contact.lastSentAccepted=0;contact.wheel=wheel;
    contact.wheelScale=.001*multiplier;
    const origin=regrab?state?.touch?.target:state?.absolute?.[axis];
    contact.wheelOrigin=Number.isFinite(origin)?origin:state?.absolute?.[axis]??0;
    contact.wheelRatio=axis==='Z'?1:1/G.geometry(rect()).radius;
    contact.lastSentAt=-Infinity;contact.brakePending=false;
    contact.stroke=new window.PipNcTouchModel.VelocityStroke(contact.wheelScale,0,contact.anchorAt,ticket(),Math.max(0,contact.anchorAt-contact.anchorRaw));
    const data=regrab?{token:contact.token,ticket:ticket(),age_ms:age}:
      {axis,token,ticket:ticket(),drive_mode:wheel?'handwheel':'velocity',...(wheel?gains:{})};
    if(!api.command(regrab?'touch_grab':'touch_begin',data)){contact.axis=null;contact.token=null;contact.stroke=null;return false;}
    return true;
  }
  function discardWheelInput(old,now,rawTime){
    old.accepted=old.lastSentAccepted;
    old.stroke.discard(now,rawTime,-old.accepted);
    old.lastIntentVelocity=0;old.lastMotionRaw=-Infinity;old.switchAnchor=null;
  }
  function flush(force=false){
    if(!contact&&!released){pruneTimer();return;}
    if(!fresh||!api.connectionFresh()){end(!nativePolicy());return;}
    if(!contact?.token)return;
    if(!allowed(contact.axis)){end();return;}
    const now=performance.now(),native=nativePolicy();
    if(native&&!force&&now-contact.lastSentAt<SEND_INTERVAL_MS)return;
    const transportReady=api.transportReady();
    // touch_begin can still be leaving the browser in this same event.
    if(native&&!transportReady&&now-contact.started<SEND_INTERVAL_MS)return;
    const newSample=contact.stroke.dirty,currentTicket=ticket();
    if(contact.wheel){
      if(!newSample){
        if(now-contact.lastMotionRaw>=100)contact.lastIntentVelocity=0;
        return;
      }
      if(!currentTicket||now-contact.stroke.first>80||force&&!transportReady){
        discardWheelInput(contact,now,contact.stroke.rawTime);return;
      }
      if(!transportReady)return;
    }
    let data=contact.stroke.packet(now,currentTicket);
    // The ESP32 brakes on the raw input deadline. Send new observations or
    // an explicit local stop, rather than converting pointer silence to V0.
    if(native&&!newSample)data=contact.brakePending?contact.stroke.zero(currentTicket):null;
    if(!data){
      if(native&&now-contact.lastMotionRaw>=100)contact.lastIntentVelocity=0;
      return;
    }
    if(data.velocity_mm_s===0)contact.lastIntentVelocity=0;
    if(!transportReady)return;
    const position=contact.wheel?{displacement_mm:contact.accepted*contact.wheelScale}:{};
    if(api.command('touch_delta',{...data,...position,token:contact.token,sequence:++contact.sequence})){
      contact.lastSentAt=now;contact.lastSentVelocity=data.velocity_mm_s;contact.lastSentAccepted=contact.accepted;contact.brakePending=false;
    }else end();
  }
  function rect(){return el('touch-xy').getBoundingClientRect();}
  function wheelPixels(old,pixels){
    const bounds=state?.limits?.[old.axis];
    if(old.axis==='Z'&&state?.slot_z_blocked&&pixels<0)return 0;
    if(!Array.isArray(bounds)||!bounds.every(Number.isFinite))return pixels;
    const position=old.wheelOrigin+old.accepted*old.wheelScale;
    const distance=pixels*old.wheelScale;
    const low=Math.min(position,bounds[0])-position,high=Math.max(position,bounds[1])-position;
    return Math.max(low,Math.min(high,distance))/old.wheelScale;
  }
  function rebase(old){
    old.at=performance.now();old.rawAt=old.at;old.anchorX=old.x;old.anchorY=old.y;old.anchorAt=old.at;old.anchorRaw=old.rawAt;old.switchAnchor=null;old.waiting=false;old.hadMotion=false;
    if(old.kind==='xy'){
      const current=G.grab(rect(),old.x,old.y);
      if(current)old.grab=current;
      else if(old.grab){const g=old.grab;old.grab=G.fromOffsets(g.coordinateX,g.coordinateY,g.geometry);}
    }
  }
  function down(event){
    if(activeDial||gestureWait||event.button!==0||event.isPrimary===false)return;
    const pad=event.currentTarget,kind=pad===el('touch-z')?'z':'xy';
    if(contact){if(event.pointerId!==contact.pointer)end();return;}
    const resume=regrabAxis(kind);
    if((!resume&&!usable(kind))||!api.connectionFresh())return;
    if(!resume&&(released||state?.touch?.coasting||state?.touch?.active||!idle())){
      if(released||state?.touch?.active){requestBrake();event.preventDefault();blockedClick=true;}
      return;
    }
    const now=performance.now(),age=now-event.timeStamp;
    if(!ticket()||!Number.isFinite(age)||age<0||age>80)return;
    const grab=kind==='xy'?G.grab(rect(),event.clientX,event.clientY):null;if(kind==='xy'&&!grab)return;
    event.preventDefault();api.endJog();contact={pad,kind,pointer:event.pointerId,x:event.clientX,y:event.clientY,anchorX:event.clientX,anchorY:event.clientY,at:now,rawAt:now-age,anchorAt:now,anchorRaw:now-age,grab,axis:null,token:null,stroke:null,waiting:false,switchAnchor:null,hadMotion:false,accepted:0,lastMotionRaw:-Infinity,visualRate:0,lastSentVelocity:0,lastIntentVelocity:0};
    if(resume&&startAxis(resume,now,age,true)){released=null;flush();}
    pad.setPointerCapture(event.pointerId);pad.classList.add('held');ensureTimer();render();api.changed();
  }
  function move(event){
    const old=contact;if(!old||old.pointer!==event.pointerId)return;event.preventDefault();
    const now=performance.now(),age=now-event.timeStamp,dx=event.clientX-old.x,dy=event.clientY-old.y;
    const invalidAge=!Number.isFinite(age)||age<0||age>80,nextTicket=ticket();
    if(!usable(old.kind)||(!nativePolicy()&&invalidAge)){end();return;}
    if(nativePolicy()&&(invalidAge||!nextTicket||event.timeStamp<old.rawAt)){
      // Discard delayed input and its distance, while retaining the held pointer.
      old.x=event.clientX;old.y=event.clientY;
      if(old.stroke){
        old.rawAt=Math.max(old.rawAt,Number.isFinite(age)&&age>=0?event.timeStamp:now);
        if(old.wheel)discardWheelInput(old,now,old.rawAt);
        else{
          old.stroke.discard(now,old.rawAt);old.brakePending=old.lastSentVelocity!==0;
          old.lastIntentVelocity=0;old.switchAnchor=null;
        }
      }else if(!old.waiting)rebase(old);
      return;
    }
    if(old.waiting||old.brakeOnly){old.x=event.clientX;old.y=event.clientY;old.at=now;old.rawAt=now-age;return;}
    if(old.wheel&&old.stroke?.dirty&&now-old.stroke.first>80)discardWheelInput(old,now,old.stroke.rawTime);
    const first=!old.axis,totalX=event.clientX-old.anchorX,totalY=event.clientY-old.anchorY;
    const beforeSelection=old.kind==='z'&&wheelMode()?totalY===0:
      Math.max(Math.abs(old.kind==='z'?0:totalX),Math.abs(totalY))<3;
    if(first&&beforeSelection){
      old.x=event.clientX;old.y=event.clientY;return;
    }
    const candidate=old.kind==='z'?'Z':G.dominant(totalX,totalY);if(first&&!candidate)return;
    if(!first&&old.kind==='xy'&&old.switchAnchor&&state?.touch?.stationary===true){const sx=event.clientX-old.switchAnchor.x,sy=event.clientY-old.switchAnchor.y;if(Math.max(Math.abs(sx),Math.abs(sy))>=3&&G.dominant(sx,sy)!==old.axis){changeAxis(old,now);old.x=event.clientX;old.y=event.clientY;old.rawAt=now-age;return;}}
    if(first&&!startAxis(candidate,now,age)){old.x=event.clientX;old.y=event.clientY;rebase(old);return;}
    let pixels=old.axis==='X'?(first?totalX:dx):-(first?totalY:dy),amount=pixels;
    if(nativePolicy()&&pixels===0){old.x=event.clientX;old.y=event.clientY;return;}
    if(old.wheel)pixels=amount=wheelPixels(old,pixels);
    const blocked=!old.wheel&&window.PipNcTouchModel.limitFeedback(state,old.axis,pixels);
    if(blocked){pixels=0;amount=0;api.motionLimit?.(blocked);}
    else if(old.kind==='xy'){const accepted=G.motion(old.grab,old.axis,pixels);pixels=accepted.pixels;amount=accepted.radians;}
    if(pixels){
      api.motionIntent?.({axis:old.axis,direction:Math.sign(pixels)});
      if(old.wheel)old.wheelRatio=amount/pixels;
    }
    const rawNow=now-age,dt=Math.max(1,Math.min(100,rawNow-(first?old.anchorRaw:old.rawAt)))/1000;
    old.accepted+=pixels;
    if(!old.stroke.move(-old.accepted,now,nextTicket,age)){end();return;}
    old.visualRate=amount/dt;old.lastIntentVelocity=pixels*.001*multiplier/dt;if(pixels){old.hadMotion=true;old.lastMotionRaw=rawNow;old.switchAnchor=null;}
    if(amount){if(old.axis==='Z')visual.phase+=amount;else visual.orientations[old.axis]=G.spin(visual.orientations[old.axis],old.axis,amount);}
    old.x=event.clientX;old.y=event.clientY;old.at=now;old.rawAt=rawNow;
    if(nativePolicy())flush();
    if(first)render();
    else scheduleMotionFrame();
  }
  function inStop(event){return ['stop','control-lock'].includes(event.target?.id)||!!event.target?.closest?.('#stop,#control-lock');}
  function coastTap(event){
    if(inStop(event))return;
    if(rotationDown(event))return;
    const pad=surfaces().find(p=>event.target===p||event.target?.closest?.('#'+p.id)===p);
    if(pad&&regrabAxis(pad===el('touch-z')?'z':'xy')&&!contact){blockedClick=false;return;}
    if(contact&&event.pointerId!==contact.pointer){end();blockedClick=true;event.preventDefault();event.stopImmediatePropagation?.();}
    else if((released||state?.touch?.coasting)&&state?.can_control){requestBrake();blockedClick=true;event.preventDefault();event.stopImmediatePropagation?.();}
    else blockedClick=false;
  }
  function renderGain(){
    el('touch-gain-progress').setAttribute('d',window.PipNcTouchModel.gainArc(multiplier));
    el('touch-gain-value').textContent='×'+Number(multiplier.toPrecision(3));
  }
  function scrollGain(event){
    // Leave browser zoom and horizontal scrolling available.
    if(page!=='touch'||event.ctrlKey)return;
    const mode=event.deltaMode,dy=event.deltaY;
    if(!Number.isFinite(dy)||!dy||Math.abs(event.deltaX)>Math.abs(dy)
        ||!G.grab(rect(),event.clientX,event.clientY))return;
    event.preventDefault();
    // An existing stroke or its runout retains the factor it started with.
    if(contact||released||gestureWait||state?.touch?.active)return;
    multiplier=window.PipNcTouchModel.wheelFactor(multiplier,dy,mode);
    renderGain();
  }
  function gainMarkup(){
    return Object.entries(gainDials).map(([name,{max,label,unit}])=>`
      <div class="touch-dial" id="touch-regulator-${name}" tabindex="0" role="slider" aria-label="${label}"
        aria-valuemin="0" aria-valuemax="${max}" aria-valuenow="${gains[name]}">
        <span class="touch-dial-name" aria-hidden="true">${name.toUpperCase()}${unit?' · '+unit:''}</span>
        <span class="touch-dial-value" id="touch-dial-value-${name}" aria-hidden="true"></span>
      </div>`).join('');
  }
  function bindGainDial(name,{max,step}){
    const dial=el('touch-regulator-'+name),display=el('touch-dial-value-'+name);
    const pointers=new Map();
    let touch=false,angle=null,value=gains[name];
    const enabled=()=>page==='touch'&&wheelMode()&&!gainsLocked();
    const clamp=next=>Math.max(0,Math.min(max,next));
    function paint(){
      dial.style.setProperty('--dial-fill',360*gains[name]/max+'deg');
      dial.setAttribute('aria-valuenow',String(gains[name]));
      display.textContent=gains[name].toLocaleString('de-AT',{maximumFractionDigits:2});
    }
    function set(next){
      const rounded=Math.round(Math.round(clamp(next)/step)*step*100)/100;
      if(rounded===gains[name])return;
      gains[name]=rounded;paint();
    }
    function direction(){
      const [first,second]=pointers.values();
      if(touch){
        if(!second||Math.hypot(second.x-first.x,second.y-first.y)<16)return null;
        return Math.atan2(second.y-first.y,second.x-first.x);
      }
      const box=dial.getBoundingClientRect(),x=first.x-box.left-box.width/2,y=first.y-box.top-box.height/2;
      return Math.hypot(x,y)>=8?Math.atan2(y,x):null;
    }
    function finish(event){
      if(!pointers.delete(event.pointerId))return;
      angle=null;value=gains[name];
      dial.classList.remove('turning');
      if(!pointers.size)cancel();
    }
    function cancel(){
      const captured=[...pointers.keys()];pointers.clear();angle=null;
      if(activeDial===gesture)activeDial=null;
      dial.classList.remove('turning');
      for(const pointer of captured)if(dial.hasPointerCapture(pointer))dial.releasePointerCapture(pointer);
    }
    const gesture={cancel};
    dial.addEventListener('pointerdown',event=>{
      const isTouch=event.pointerType==='touch';
      if(!enabled()||event.button!==0||activeDial&&activeDial!==gesture||
         pointers.size&&(!touch||!isTouch||pointers.size>=2))return;
      event.preventDefault();
      if(!pointers.size){touch=isTouch;value=gains[name];}
      activeDial=gesture;
      pointers.set(event.pointerId,{x:event.clientX,y:event.clientY});
      dial.setPointerCapture(event.pointerId);
      angle=direction();
      dial.classList.toggle('turning',angle!==null);
    });
    dial.addEventListener('pointermove',event=>{
      if(!pointers.has(event.pointerId))return;
      if(!enabled()){cancel();return;}
      pointers.set(event.pointerId,{x:event.clientX,y:event.clientY});
      const previous=angle;angle=direction();
      dial.classList.toggle('turning',angle!==null);
      if(previous===null||angle===null)return;
      value=clamp(value+max*window.PipNcTouchModel.rotationDelta(previous,angle)/(2*Math.PI));set(value);
    });
    for(const event of ['pointerup','pointercancel','lostpointercapture'])dial.addEventListener(event,finish);
    dial.addEventListener('wheel',event=>{
      if(!enabled()||activeDial||event.ctrlKey||!event.deltaY||Math.abs(event.deltaX)>Math.abs(event.deltaY))return;
      event.preventDefault();set(gains[name]-Math.sign(event.deltaY)*step);
    },{passive:false});
    dial.addEventListener('keydown',event=>{
      if(!enabled()||activeDial)return;
      const change={ArrowUp:step,ArrowRight:step,ArrowDown:-step,ArrowLeft:-step,PageUp:10*step,PageDown:-10*step,Home:-max,End:max}[event.key];
      if(!Number.isFinite(change))return;
      event.preventDefault();set(gains[name]+change);
    });
    paint();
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
    if(page==='touch'){
      const scale=G.scale(rect());if(scale!==lastScale){el('touch-view').style.setProperty('--surface-scale',String(scale));lastScale=scale;}
      scheduleMotionFrame();
    }
    const axis=activeAxis(),touchLock=!!(contact||released||gestureWait||state?.touch?.active)&&!state?.capabilities?.recover;
    el('touch-xy').classList.toggle('x-chosen',axis==='X');el('touch-xy').classList.toggle('y-chosen',axis==='Y');el('touch-z').classList.toggle('z-chosen',axis==='Z');
    for(const pad of surfaces()){
      const kind=pad===el('touch-z')?'z':'xy',same=contact?.pad===pad;
      const canUse=!!regrabAxis(kind)||usable(kind)&&(same||idle()||!!released||!!state?.touch?.coasting);
      pad.setAttribute('aria-disabled',String(!canUse));pad.classList.toggle('unavailable',!canUse);pad.classList.toggle('touch-locked',!canUse&&touchLock&&usable(kind));
    }
    document.querySelectorAll('[data-readout-axis]').forEach(label=>{const chosen=page==='touch'&&axis===label.dataset.readoutAxis;label.classList.toggle('touch-current',chosen);label.closest?.('.coord')?.classList.toggle('touch-current',chosen);});
    const limits=el('touch-axis-speed-limits'),limitText=window.PipNcTouchModel.speedLimitText(state,fresh);
    limits.textContent=limitText;limits.hidden=!limitText;
    el('touch-regulator').hidden=!wheelMode();
    const locked=gainsLocked();
    if(locked||page!=='touch'||!wheelMode())activeDial?.cancel();
    for(const name of Object.keys(gainDials))el('touch-regulator-'+name).setAttribute('aria-disabled',String(locked));
    renderGain();el('touch-xy').classList.toggle('gain-adjusting',gestureWait);
    let note=null;if(!nativePolicy()&&fresh&&!supported())note={text:'Touchsteuerung veraltet · Server und Seite neu laden.',level:'error'};else if(!nativePolicy()&&fresh&&state?.motion_limits_ready===false)note={text:'Fahrgrenzen sind noch nicht bestätigt · Touchfahrt gesperrt.',level:'warning'};else if(state?.touch?.coasting)note={text:state.touch.axis+' Auslauf · '+Number(state.touch.coast_remaining_seconds??0).toFixed(1)+' s',level:'info'};else if(state?.touch?.limited)note={text:'Tempo begrenzt.',level:'warning'};api?.status(note);
  }
  function frame(now){
    motionFramePending=false;
    if(page!=='touch'){visual.lastFrame=null;return;}
    const dt=visual.lastFrame===null?0:Math.min(.05,Math.max(0,(now-visual.lastFrame)/1000));visual.lastFrame=now;
    let animating=false;
    if(released?.wheel&&Number.isFinite(released.wheelFrom)){
      const fraction=Math.max(0,Math.min(1,(now-released.wheelAt)/50));
      animating=fraction<1;
      const position=released.wheelFrom+(released.wheelTarget-released.wheelFrom)*fraction;
      const amount=(position-released.wheelDrawn)/released.wheelScale*released.wheelRatio;
      released.wheelDrawn=position;
      if(amount){
        if(released.axis==='Z')visual.phase+=amount;
        else visual.orientations[released.axis]=G.spin(visual.orientations[released.axis],released.axis,amount);
      }
    }else if(released?.confirmed&&released.seed!==null&&state?.touch?.active){
      let rate=0;
      if(state.touch.coasting&&!released.brakeRequested&&released.progress<1&&state.touch.coast_remaining_seconds>0){const progress=Math.min(1,released.progress+(now-released.serverAt)/(released.duration*1000));rate=released.seed*(1-progress);}
      else{const initial=Math.abs(state.touch.coast_initial_velocity_mm_s??0),velocity=Math.abs(state.touch.velocity_mm_s??0);rate=released.seed*(initial?Math.min(1,velocity/initial):0);}
      animating=rate!==0;
      const amount=rate*dt;if(amount){if(released.axis==='Z')visual.phase+=amount;else visual.orientations[released.axis]=G.spin(visual.orientations[released.axis],released.axis,amount);}
    }
    paintMotion();
    if(animating)scheduleMotionFrame();
    else visual.lastFrame=null;
  }
  function mount(){
    const section=document.createElement('section');section.id='touch-view';section.className='content-page touch-page';section.setAttribute('aria-label','Touchachsen');section.hidden=true;
    section.innerHTML=`<div class="touch-layout"><div class="touch-surfaces"><div class="touch-surface touch-sphere" id="touch-xy" tabindex="0" role="group" aria-label="X und Y Touchfläche. Faktor mit Mausrad oder durch Drehen mit zwei Fingern ändern." aria-disabled="true"><svg viewBox="0 0 400 400" preserveAspectRatio="xMidYMid meet" aria-hidden="true"><circle class="outline" cx="200" cy="200" r="156"/><g id="touch-globe-X"></g><g id="touch-globe-Y"></g><g class="touch-gain" aria-hidden="true"><path class="gain-track" d="M200 28A172 172 0 0 1 372 200"/><path id="touch-gain-progress" class="gain-progress" d="M200 28A172 172 0 0 1 372 200"/><text id="touch-gain-value" x="365" y="32">×10</text></g><path class="axis-stub stub-X" d="M25 200H39 M361 200H375"/><path class="axis-stub stub-Y" d="M200 25V39 M200 361V375"/><text class="label-X" x="12" y="200">X−</text><text class="label-X" x="388" y="200">X+</text><text class="label-Y" x="200" y="12">Y+</text><text class="label-Y" x="200" y="388">Y−</text></svg></div><div class="touch-surface touch-z" id="touch-z" tabindex="0" role="group" aria-label="Z Touchfläche" aria-disabled="true"><svg viewBox="0 0 160 400" preserveAspectRatio="xMidYMid meet" aria-hidden="true"><defs><clipPath id="touch-z-rib-clip" clipPathUnits="userSpaceOnUse"><rect x="0" y="44" width="160" height="312"/></clipPath></defs><path class="z-rail" d="M80 44V356 M73 51L80 44L87 51 M73 349L80 356L87 349"/><g clip-path="url(#touch-z-rib-clip)"><g class="z-ribs" id="touch-ticks-Z"></g></g><text class="label-Z" x="80" y="12">Z+</text><text class="label-Z" x="80" y="388">Z−</text></svg></div></div><div id="touch-regulator" role="group" aria-label="Handrad-Regelparameter" hidden>${gainMarkup()}</div><div class="touch-toolbar"><small id="touch-axis-speed-limits" class="axis-speed-limits" aria-label="Achsgrenzen" hidden></small></div></div>`;
    el('manual-view').after(section);
    for(const axis of ['X','Y'])for(const points of G.gridCurves[axis]){const path=document.createElementNS(NS,'path');path.setAttribute('class','ring');el('touch-globe-'+axis).append(path);visual.paths[axis].push(path);}
    for(let i=-12;i<=12;i++){const line=document.createElementNS(NS,'line');line.setAttribute('x1',64);line.setAttribute('x2',96);line.setAttribute('y1',200+i*16);line.setAttribute('y2',200+i*16);el('touch-ticks-Z').append(line);}
    const tab=document.createElement('button');tab.type='button';tab.className='nav-button';tab.dataset.page='touch';tab.setAttribute('aria-controls','touch-view');tab.textContent='Touch';document.querySelector('[data-page="manual"]').after(tab);
    for(const pad of surfaces()){
      pad.addEventListener('pointerdown',down);pad.addEventListener('pointermove',move);
      pad.addEventListener('contextmenu',event=>event.preventDefault());
      pad.addEventListener('pointerup',event=>{
        if(contact?.pointer!==event.pointerId)return;
        if(contact.wheel){
          if(event.clientX!==contact.x||event.clientY!==contact.y)move(event);
          flush(true);
        }
        end(true,event);
      });
      for(const kind of ['pointercancel','lostpointercapture','pointerleave'])pad.addEventListener(kind,event=>{if(contact?.pointer===event.pointerId)end();});
    }
    for(const [name,config] of Object.entries(gainDials))bindGainDial(name,config);
    el('touch-xy').addEventListener('wheel',scrollGain,{passive:false});
    document.addEventListener('pointermove',rotationMove,true);document.addEventListener('pointerup',rotationUp,true);document.addEventListener('pointercancel',rotationUp,true);document.addEventListener('lostpointercapture',event=>{if(gestureWait&&xyPointers.has(event.pointerId))end();},true);
    document.addEventListener('pointerdown',coastTap,true);document.addEventListener('click',event=>{if(!inStop(event)&&blockedClick){blockedClick=false;event.preventDefault();event.stopImmediatePropagation?.();}},true);
    new ResizeObserver(()=>render()).observe(el('touch-xy'));
  }
  return{mount,init(value){api=value;},active:()=>!!contact||!!released||gestureWait,token:()=>contact?.token??released?.token??null,end,
    commandSent(id,action,data){if(action==='touch_release'&&released?.token===data.token)released.releaseCommandId=id;},
    acknowledged(id,ok){if(ok&&released?.releaseCommandId===id){released.releaseAcknowledged=true;released.ackAfterSeq=state?.seq??null;}},
    update(next,context){
      const previousEpoch=state?.controller?.epoch;state=next;fresh=context.fresh;page=context.page;
      const current=next?.manual_input?.ticket;if(current!==lastTicket){lastTicket=current;ticketAt=performance.now();}
      const invalid=previousEpoch!==next?.controller?.epoch||!fresh||!state?.can_control||(nativePolicy()?state.controller.motion_locked===true:(state?.motion_limits_ready===false||state?.capabilities?.recover||state?.hardware_connected===false||state?.controller?.diagnostics?.state==='fault'));
      if((contact||released)&&invalid){
        const send=previousEpoch===next?.controller?.epoch&&fresh&&!!state?.can_control;
        const token=contact?.token??released?.token;
        const action=contact?.token?'touch_release':released?.token&&!released.brakeRequested?'touch_brake':null;
        // end() notifies controls synchronously. Discard private state before
        // that callback can re-enter update with the same invalid snapshot.
        end(false);
        if(send&&token&&action)api.command(action,{token});
      }
      if(contact&&(!usable(contact.kind)||page!=='touch'))end();
      if(contact?.token&&next?.touch?.input_active&&next.touch.axis===contact.axis)contact.confirmed=true;
      if(contact?.token){if(next?.touch?.stationary===true&&contact.lastIntentVelocity===0){if(!contact.switchAnchor)contact.switchAnchor={x:contact.x,y:contact.y};}else contact.switchAnchor=null;}
      if(contact?.token&&next?.touch?.active===false&&(contact.confirmed||performance.now()-contact.started>400))end(false);
      if(released){
        if(next?.touch?.active&&next.touch.axis===released.axis)released.seenActive=true;
        if(released.wheel){
          const target=next?.touch?.axis===released.axis?next.touch.target:null;
          if(Number.isFinite(target)&&target!==released.wheelTarget){
            released.wheelFrom=released.wheelDrawn;released.wheelTarget=target;released.wheelAt=performance.now();
          }
        }else if(next?.touch?.coasting&&next.touch.axis===released.axis){released.confirmed=true;const ratio=released.desired&&Math.sign(next.touch.coast_initial_velocity_mm_s)===Math.sign(released.desired)?Math.min(1,Math.abs(next.touch.coast_initial_velocity_mm_s/released.desired)):0;released.seed=released.visualRate*ratio;released.progress=next.touch.coast_progress??0;if(released.progress<1&&next.touch.coast_remaining_seconds>0)released.duration=next.touch.coast_remaining_seconds/(1-released.progress);released.serverAt=performance.now();}
        const newer=released.afterSeq===null?performance.now()>released.started:(next?.seq??0)>released.afterSeq;
        const acknowledgedNewState=released.releaseAcknowledged&&((next?.seq??0)>(released.ackAfterSeq??Infinity));
        if(newer&&idle()&&(released.seenActive||acknowledgedNewState||performance.now()-released.started>1200)){released=null;if(contact?.waiting)rebase(contact);}
      }
      pruneTimer();render();
    }};
})();
