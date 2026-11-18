"use strict";
/* ESP-only maintenance through the normal session RPC and original STOP.
 * No owner claim, motion command, queued action or automatic start. */
window.PipNcMaintenance=(()=>{
  const POLL_MS=1000,HTTP_MS=750,ACTION_MS=2000,STATUS_MS=2200,VIEW_MS=250;
  const readOnlyHint='Nur Anzeige · zuerst Bedienfreigabe übernehmen.';
  const connectionHint='Keine aktuelle Bedienverbindung.';
  const modes={idle:'EtherCAT aus',starting:'EtherCAT wird gestartet',running:'EtherCAT läuft',fault:'Störung',benchmark:'Rechentest läuft',updating:'Firmware wird aktualisiert',stopping:'EtherCAT wird gestoppt',bootcheck:'Selbsttest',configuring:'Konfiguration wird übernommen',recovering:'Quittierung läuft',shadow:'Echtzeitprüfung · Ausgänge aus'};
  let section,statusText,feedback,startButton,shadowButton,stopButton;
  let esp=false,policyVersion=0,view=null,viewAt=-Infinity,status=null,statusAt=-Infinity,generation=0;
  let pollTimer=null,pollFlight=null,actionFlight=null,lastPollAt=-Infinity,lastServerTime=-1;
  let presentation=0,lastButtons="",lastViewSequence=-1;
  let rpc=null,send=null,onStatus=null;
  const now=()=>performance.now();
  const destination=()=>document.getElementById('diagnostic-view');
  const visible=()=>esp&&!!destination()&&!destination().hidden&&!document.hidden;
  const safe=value=>Number.isSafeInteger(value)&&value>=0;
  const epoch=value=>safe(value)?'p4-'+value.toString(16).padStart(16,'0'):null;
  const observer=()=>new URLSearchParams(window.location.search).get('observe')==='1';
  const freshView=()=>esp&&view&&now()>=viewAt&&now()-viewAt<=VIEW_MS;
  const nativePolicy=()=>policyVersion===12;
  function report(text,error=false){
    if(nativePolicy())onStatus?.(text?{text,level:error?'error':'info',code:'maintenance'}:null);
    else feedback.textContent=text;
  }
  const freshStatus=()=>status&&now()>=statusAt&&now()-statusAt<=STATUS_MS&&epoch(status.controller_epoch)===view?.epoch;
  const zeros=value=>Array.isArray(value)&&value.length===3&&value.every(v=>Number.isFinite(v)&&v===0);
  const actualOff=s=>Array.isArray(s?.master?.outputs)&&s.master.outputs.length===25&&s.master.outputs.every(v=>v===0)&&s.master.all_outputs_zero===true;
  function closed(s){return s.mode==='idle'&&s.master.opened===false&&s.master.state==='stopped';}
  /* The stored limits revision is first acknowledged by a fresh bus cycle.
   * A closed, zero-output master must be allowed to start that cycle. */
  function idle(s){
    return !s.program_preparing&&!s.program_ready&&!s.control.program_active&&!s.control.recovery_active&&
      !s.shadow_active&&!s.benchmark_active&&s.control.enable_mask===0&&
      zeros(s.control.planned_velocity)&&zeros(s.control.output_velocity)&&actualOff(s);
  }
  function allowed(action){
    if(!visible()||!freshView()||!view.canControl||observer())return false;
    if(nativePolicy())return view.permissions?.[action==='stop'?'master_stop':action==='start'?'controller_start':'controller_shadow']?.allowed===true&&
      (action==='stop'?typeof send==='function':!actionFlight&&typeof rpc==='function');
    if(!freshStatus())return false;
    if(action==='stop')return typeof send==='function'&&(['starting','running','shadow','stopping','fault','recovering'].includes(status.mode)||status.master.opened===true);
    if(actionFlight||typeof rpc!=='function')return false;
    if(view.busy||status.boot_verified!==true||!closed(status)||!idle(status))return false;
    if(action==='start')return status.ethernet_ready===true&&status.machine_config.valid===true;
    return action==='shadow'&&status.control_configured===true&&status.machine_config.valid===true;
  }
  function render(){
    if(!section)return;
    section.hidden=!esp;
    const enabled=['start','shadow','stop'].map(allowed),key=enabled.join(':');
    if(key!==lastButtons){lastButtons=key;presentation++;}
    [startButton,shadowButton,stopButton].forEach((button,index)=>button.disabled=!enabled[index]);
    if(!esp)return;
    statusText.hidden=feedback.hidden=nativePolicy();
    if(nativePolicy())return;
    if(!freshStatus())statusText.textContent='Wartungsstatus nicht aktuell · Aktionen gesperrt.';
    else{
      const test=status.shadow_active?' · Echtzeitprüfung läuft':status.shadow_passed?' · Echtzeitprüfung bestanden':'';
      statusText.textContent=`${modes[status.mode]} · Master ${status.master.state} · ${status.machine_config.valid?'Machine.ini gültig':'Machine.ini fehlt oder ungültig'}${test}`;
    }
    if(actionFlight)return;
    if(!freshView())feedback.textContent=connectionHint;
    else if(observer()||!view.canControl)feedback.textContent=readOnlyHint;
    else if(feedback.textContent===readOnlyHint||feedback.textContent===connectionHint)feedback.textContent='';
  }
  function mount(){
    if(section||!destination())return;
    section=document.createElement('section');section.id='controller-maintenance';section.className='cat-maintenance';section.setAttribute('aria-label','ESP32-P4 Wartung');
    const block=document.createElement('div');block.className='settings-block cat-maintenance-block';
    const head=document.createElement('div');head.className='card-head';
    const heading=document.createElement('h2');heading.textContent='Wartung';head.append(heading);
    statusText=document.createElement('p');statusText.id='maintenance-status';statusText.setAttribute('role','status');
    const row=document.createElement('div');row.className='button-row';
    const button=(id,label,action)=>{const node=document.createElement('button');node.id=id;node.type='button';node.textContent=label;node.disabled=true;let intent=null;
      node.addEventListener('pointerdown',event=>{intent=event.isTrusted===true&&event.button===0&&event.isPrimary!==false&&allowed(action)?{pointer:event.pointerId,generation,presentation}:null;});
      for(const type of ['pointercancel','lostpointercapture'])node.addEventListener(type,()=>{intent=null;});
      node.addEventListener('click',event=>{
        if(event.isTrusted!==true)return;
        if(event.detail||event.pointerType){const old=intent;intent=null;if(!old||old.generation!==generation||old.presentation!==presentation||(event.pointerId!=null&&event.pointerId!==old.pointer))return;}
        void command(action);
      });row.append(node);return node;};
    startButton=button('maintenance-start','EtherCAT starten','start');shadowButton=button('maintenance-shadow','Echtzeitprüfung · Ausgänge aus','shadow');stopButton=button('maintenance-stop','EtherCAT stoppen','stop');
    feedback=document.createElement('p');feedback.id='maintenance-feedback';feedback.className='signal-note';feedback.setAttribute('role','status');feedback.setAttribute('aria-live','polite');
    block.append(head,statusText,row,feedback);section.append(block);destination().append(section);
  }
  function valid(s){
    if(!s||s.ok!==true||!Object.hasOwn(modes,s.mode)||!safe(s.controller_epoch)||!safe(s.server_time_us)||
       typeof s.boot_verified!=='boolean'||typeof s.ethernet_ready!=='boolean'||typeof s.control_configured!=='boolean'||
       typeof s.shadow_passed!=='boolean'||typeof s.shadow_active!=='boolean'||typeof s.benchmark_active!=='boolean'||
       typeof s.program_preparing!=='boolean'||typeof s.program_ready!=='boolean'||typeof s.workspace_pending!=='boolean'||
       typeof s.machine_config?.valid!=='boolean'||typeof s.master?.opened!=='boolean'||typeof s.master?.state!=='string'||
       typeof s.master?.all_outputs_zero!=='boolean'||typeof s.control?.program_active!=='boolean'||typeof s.control?.recovery_active!=='boolean'||
       !safe(s.control?.enable_mask)||s.control.enable_mask>7||!safe(s.control?.sample_us)||s.control.sample_us>s.server_time_us)return false;
    if(!Array.isArray(s.master.outputs)||s.master.outputs.length!==25||!s.master.outputs.every(v=>Number.isInteger(v)&&v>=0&&v<=255))return false;
    return !['running','configuring'].includes(s.mode)||s.control.sample_us>0&&s.server_time_us-s.control.sample_us<=10000;
  }
  function schedule(){if(esp&&!nativePolicy()&&pollTimer===null)pollTimer=setTimeout(()=>{pollTimer=null;render();void poll();},POLL_MS);}
  async function poll(){
    if(nativePolicy())return;
    if(!visible()||pollFlight||now()-lastPollAt<POLL_MS){schedule();return;}
    const context=generation,controller=new AbortController(),flight={controller};pollFlight=flight;lastPollAt=now();
    const began=now(),timeout=setTimeout(()=>{controller.abort();if(context===generation){statusAt=-Infinity;render();}},HTTP_MS);
    try{
      const reply=await fetch('/api/status',{method:'GET',credentials:'same-origin',cache:'no-store',signal:controller.signal});
      const next=await reply.json();
      if(controller.signal.aborted||context!==generation||!esp||!visible())return;
      if(!reply.ok||now()-began>HTTP_MS||!valid(next)||epoch(next.controller_epoch)!==view?.epoch||next.server_time_us<=lastServerTime)throw Error(next.error||'Wartungsstatus ungültig oder veraltet.');
      status=next;statusAt=now();lastServerTime=next.server_time_us;render();
    }catch(error){if(context===generation&&esp){statusAt=-Infinity;feedback.textContent=controller.signal.aborted?'Wartungsabfrage abgebrochen; aktuellen Status abwarten.':error.message||'Wartungsstatus nicht verfügbar.';render();}}
    finally{clearTimeout(timeout);if(pollFlight===flight)pollFlight=null;schedule();}
  }
  async function command(action){
    if(!allowed(action))return;
    if(action==='stop'){
      if(send('master_stop')===true){cancelAction();statusAt=-Infinity;report(nativePolicy()?'':'STOP gesendet · tatsächlichen Status abwarten.');}
      else report('STOP nicht gesendet.',true);
      render();schedule();return;
    }
    const context=generation,flight={action,cancelled:false,timer:null};actionFlight=flight;
    report(nativePolicy()?'':'Auftrag wird gesendet …');render();
    flight.timer=setTimeout(()=>{
      if(context!==generation||actionFlight!==flight)return;
      cancelAction();statusAt=-Infinity;report('Keine bestätigte Antwort · tatsächlichen Status abwarten.',true);render();schedule();
    },ACTION_MS);
    try{
      const result=await rpc(action==='start'?'controller_start':'controller_shadow',{});
      if(flight.cancelled||context!==generation||!esp)return;
      if(result?.accepted!==true)throw Error(window.PipNcStatusText?.text(result?.message,view?.uiVersion===12)||result?.error||'Aktion abgelehnt.');
      report(window.PipNcStatusText?.text(result.message,view?.uiVersion===12)||(nativePolicy()?'':'Auftrag angenommen · tatsächlichen Status abwarten.'));
      statusAt=-Infinity; /* An ACK never invents a started/stopped/tested state. */
    }catch(error){if(!flight.cancelled&&context===generation&&esp)report(error.message||'Aktion abgelehnt.',true);}
    finally{clearTimeout(flight.timer);if(actionFlight===flight)actionFlight=null;render();schedule();}
  }
  function cancelAction(){
    if(actionFlight){actionFlight.cancelled=true;clearTimeout(actionFlight.timer);actionFlight=null;}
  }
  function invalidate(){
    generation++;status=null;statusAt=-Infinity;lastServerTime=-1;lastPollAt=-Infinity;
    pollFlight?.controller.abort();cancelAction();
    if(pollTimer!==null){clearTimeout(pollTimer);pollTimer=null;}
  }
  function update(state){
    if(!state){
      if(esp&&view){view.canControl=false;viewAt=-Infinity;cancelAction();}
      render();schedule();return;
    }
    const native=state?.controller?.runtime==='esp32-p4',nextEpoch=state?.controller?.epoch;
    if(!native){if(esp)invalidate();esp=false;policyVersion=0;view=null;viewAt=-Infinity;render();return;}
    if(!esp||view?.epoch!==nextEpoch||view?.uiVersion!==state.controller.ui_version){invalidate();view=null;viewAt=-Infinity;lastViewSequence=-1;}
    esp=true;policyVersion=state.controller.ui_version;mount();
    if(typeof nextEpoch!=='string'||!/^p4-[0-9a-f]{16}$/.test(nextEpoch)||!safe(state.seq)){view=null;viewAt=-Infinity;}
    else if(state.seq>lastViewSequence){lastViewSequence=state.seq;view={epoch:nextEpoch,sequence:state.seq,canControl:state.can_control===true,busy:state.busy!==false,uiVersion:state.controller.ui_version,permissions:state.controller.permissions};viewAt=now();}
    else if(state.seq<lastViewSequence){viewAt=-Infinity;if(view)view.canControl=false;}
    else if(view&&state.can_control!==true){view.canControl=false;} /* Never refresh age with a replay. */
    if(nativePolicy()){pollFlight?.controller.abort();if(pollTimer!==null){clearTimeout(pollTimer);pollTimer=null;}}
    if(!visible())pollFlight?.controller.abort();
    render();void poll();schedule();
  }
  document.addEventListener('visibilitychange',()=>{if(document.hidden){pollFlight?.controller.abort();cancelAction();viewAt=-Infinity;render();}else{void poll();schedule();}});
  window.addEventListener('pagehide',()=>{viewAt=-Infinity;invalidate();render();});
  return {init(api){rpc=api?.request;send=api?.command;onStatus=api?.status;render();},update};
})();
