"use strict";
// The same bounded C interpreter as the endpoint; no planner or machine APIs.
let modulePromise=null,lastInput=null,lastResult=null;
function compiler(){
  if(!modulePromise){
    importScripts('/program-preview-module.js');
    modulePromise=createPipNcPreviewModule({locateFile:name=>name.endsWith('.wasm')?'/program-preview.wasm':name,print(){},printErr(){}});
  }
  return modulePromise;
}
self.onmessage=async event=>{
  const {id,input,show_width=false}=event.data??{};
  if(!Number.isSafeInteger(id)||id<=0)return;
  let pointer=0,inputPointer=0,module;
  try{
    const json=JSON.stringify(input);
    if(json!==lastInput||!lastResult){
      module=await compiler();const size=module.lengthBytesUTF8(json)+1;
      inputPointer=module._malloc(size);
      if(!inputPointer)throw Error('Nicht genügend Speicher für die Bahnzeichnung.');
      module.stringToUTF8(json,inputPointer,size);pointer=module._pipnc_preview(inputPointer);
      if(!pointer)throw Error('Nicht genügend Speicher für die Bahnzeichnung.');
      const reply=JSON.parse(module.UTF8ToString(pointer));
      if(reply.ok!==true){self.postMessage({id,ok:false,message:reply.message??{id:10000,params:{}}});return;}
      lastInput=json;lastResult=reply.result;
    }
    if(!globalThis.PipNcPreviewProjection)importScripts('/program-preview.js');
    const projection=globalThis.PipNcPreviewProjection.prepare(lastResult.preview,show_width===true);
    const transfer=[projection.indices.buffer];
    for(const view of Object.values(projection.views))transfer.push(view.lengths.buffer,view.starts.buffer);
    self.postMessage({id,ok:true,result:{source:lastResult.source,preview:{document_key:lastResult.preview.document_key},projection}},transfer);
  }catch(error){self.postMessage({id,ok:false,local_error:error.message||'Bahnzeichnung fehlgeschlagen.'});}
  finally{if(pointer)module._pipnc_preview_free(pointer);if(inputPointer)module._free(inputPointer);}
};
