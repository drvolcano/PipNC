"use strict";
// Display-only compilation, isolated from control/transport and native authority.
// Pure display preparation shared by the main-thread fallback and its worker.
const previewRoot=typeof window==='undefined'?globalThis:window;
previewRoot.PipNcPreviewProjection=(()=>{
  function footprint(segments,widths,fallback) {
    const cuts=[];
    for(const [i,segment] of segments.entries()){
      const diameter=widths?widths[i]:fallback;
      if(segment[6]||!Number.isFinite(diameter)||diameter<=0||diameter>1000)continue;
      let a=segment.slice(0,3),b=segment.slice(3,6);
      if(a[2]>0&&b[2]>0)continue;
      if((a[2]>0)!==(b[2]>0)){
        const t=-a[2]/(b[2]-a[2]),edge=a.map((v,n)=>v+(b[n]-v)*t);
        if(a[2]>0)a=edge;else b=edge;
      }
      cuts.push({diameter,a,b});
    }
    return cuts;
  }
  function geometry(paths,lengths,indices){
    const cache=new Map();if(!indices||indices.length!==paths.length)return cache;
    for(let i=0;i<indices.length;i++){
      const id=indices[i];if(!cache.has(id))cache.set(id,{paths:[],cumulative:[0]});
      const entry=cache.get(id);entry.paths.push(paths[i]);entry.cumulative.push(entry.cumulative.at(-1)+lengths[i]);
    }
    for(const entry of cache.values()){entry.path=entry.paths.map((path,i)=>i?path.slice(path.indexOf('L')):path).join('');delete entry.paths;}
    return cache;
  }
  function prepare(p,showWidth=false){
    const lo=[...p.bounds.low],hi=[...p.bounds.high],pad=24,drawing=p.drawing_available!==false;
    showWidth=drawing&&showWidth;
    const sweeps=showWidth?footprint(p.segments,p.segment_tool_diameters,p.tool_diameter):[];
    for(const cut of sweeps)for(const axis of [0,1]){lo[axis]=Math.min(lo[axis],cut.a[axis]-cut.diameter/2,cut.b[axis]-cut.diameter/2);hi[axis]=Math.max(hi[axis],cut.a[axis]+cut.diameter/2,cut.b[axis]+cut.diameter/2);}
    const diameters=[...new Set((p.segment_tool_diameters??[p.tool_diameter]).filter(n=>Number.isFinite(n)&&n>0))];
    const unknownWidth=p.segment_tool_diameters?.some((d,i)=>d==null&&!p.segments[i][6]&&Math.min(p.segments[i][2],p.segments[i][5])<=0);
    const heights={xy:220,xz:130,yz:130},ratio=Math.min(2.5,Math.max(.6,Math.max(hi[0]-lo[0],1)/Math.max(hi[1]-lo[1],1)));
    const frontWidth=626*ratio/(1+ratio),widths={xy:frontWidth,xz:frontWidth,yz:626-frontWidth};
    const scale=Math.min((widths.xy-2*pad)/Math.max(hi[0]-lo[0],1),(widths.yz-2*pad)/Math.max(hi[1]-lo[1],1),(heights.xy-2*pad)/Math.max(hi[1]-lo[1],1),(heights.xz-2*pad)/Math.max(hi[2]-lo[2],1));
    const selectionPaths=new Map(),selectionMoves=new Map(),lineBlocks=new Map(),views={};
    for(const block of p.blocks??[]){
      if(!lineBlocks.has(block.source_line))lineBlocks.set(block.source_line,[]);lineBlocks.get(block.source_line).push(block);
      if(block.type==='line'||block.type==='arc')for(const line of new Set([block.source_line,...(block.source_calls??[])])){
        if(!selectionMoves.has(line))selectionMoves.set(line,[]);selectionMoves.get(line).push(block.index);
      }
    }
    for(const [index,segment] of p.segments.entries())for(const line of new Set([segment[7],...(segment[8]??[])])){
      if(!selectionPaths.has(line))selectionPaths.set(line,[]);selectionPaths.get(line).push(index);
    }
    for(const side of ['xy','xz','yz']){
      const a=side==='yz'?1:0,b=side==='xy'?1:2,height=heights[side],width=widths[side];
      const project=point=>[width/2+(point[a]-(lo[a]+hi[a])/2)*scale,height/2-(point[b]-(lo[b]+hi[b])/2)*scale];
      const feed=[],rapid=[],paths=[],lengths=new Float64Array(p.segments.length),starts=new Float64Array(p.segments.length*2);
      for(const [index,segment] of p.segments.entries()){
        const start=project(segment.slice(0,3)),end=project(segment.slice(3,6));
        const path=`M${start[0].toFixed(2)},${start[1].toFixed(2)}L${end[0].toFixed(2)},${end[1].toFixed(2)}`;
        (segment[6]?rapid:feed).push(path);paths.push(path);lengths[index]=Math.hypot(end[0]-start[0],end[1]-start[1]);starts[index*2]=start[0];starts[index*2+1]=start[1];
      }
      const instructions=geometry(paths,lengths,p.segment_instruction_indices);
      const areas=[];
      if(side==='xy'&&sweeps.length){
        const groups=new Map();for(const cut of sweeps){const x=project(cut.a),y=project(cut.b);if(!groups.has(cut.diameter))groups.set(cut.diameter,[]);groups.get(cut.diameter).push(`M${x[0]},${x[1]}L${y[0]},${y[1]}`);}
        for(const [diameter,parts] of groups)areas.push({diameter,width:diameter*scale,path:parts.join('')});
      }
      views[side]={a,b,width,height,scale,low:lo,high:hi,start:project(p.start),origin:project([0,0,0]),feed:feed.join(''),rapid:rapid.join(''),paths,lengths,starts,instructions,areas};
    }
    return {low:lo,high:hi,widths,showWidth,drawing,diameters,unknownWidth,selectionPaths,selectionMoves,lineBlocks,views,
      indices:new Uint32Array(p.segment_instruction_indices??[]),segmentCount:p.segments.length,simplified:p.drawing_simplified===true,drawingMessage:p.drawing_message??null,callSourceMapping:p.call_source_mapping===true};
  }
  return {prepare,footprint,geometry};
})();

if(typeof window!=='undefined')window.PipNcBrowserPreview=(()=>{
  let worker=null,pending=null,generation=0;
  function finish(value,error){
    if(!pending)return;
    const job=pending;pending=null;clearTimeout(job.timer);
    if(error)job.reject(error);else job.resolve(value);
  }
  function cancel(){
    generation++;
    if(pending){worker?.terminate();worker=null;finish(null);}
  }
  function draw({source,compile_context,preview_context,document_key,show_width=false}){
    cancel();const id=++generation;
    if(typeof source!=='string'||!source||typeof document_key!=='string'||!/^[a-f0-9]{64}$/.test(document_key)||
      !compile_context||typeof compile_context!=='object'||Array.isArray(compile_context)||
      !preview_context||typeof preview_context!=='object'||!Object.hasOwn(preview_context,'tools')||!Object.hasOwn(preview_context,'profile'))
      return Promise.reject(Error('Zeichnungskontext fehlt.'));
    return new Promise((resolve,reject)=>{
      try{
        if(!worker){
          const active=new Worker('/program-preview-worker.js');worker=active;
          active.onmessage=event=>{
            if(worker!==active||!pending||event.data?.id!==pending.id)return;
            const packet=event.data;
            if(packet.ok===true&&packet.result?.source===pending.source&&packet.result?.preview?.document_key===pending.key)finish(packet.result);
            else{
              const error=Error(packet.message!==undefined?(window.PipNcStatusText?.message(packet.message)||'Unbekannte Zeichnungsmeldung'):typeof packet.local_error==='string'?packet.local_error:'Bahnzeichnung passt nicht zum geprüften Code.');
              if(packet.message!==undefined)error.diagnostic=packet.message;
              finish(null,error);
            }
          };
          active.onerror=()=>{
            if(worker!==active)return;
            active.terminate();worker=null;finish(null,Error('Bahnzeichnung konnte nicht geladen werden.'));
          };
        }
        pending={id,source,key:document_key,resolve,reject,timer:setTimeout(()=>{
          if(pending?.id!==id)return;
          worker?.terminate();worker=null;finish(null,Error('Bahnzeichnung dauert zu lange.'));
        },90000)};
        worker.postMessage({id,show_width:show_width===true,input:{source,compile_context,tools:preview_context.tools,profile:preview_context.profile,expected_document_key:document_key}});
      }catch(error){worker?.terminate();worker=null;if(pending)finish(null,error);else reject(error);}
    });
  }
  return {draw,cancel};
})();
