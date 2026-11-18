// Actual compiled WASM versus the native-C test manifest; no browser/hardware.
// node test_wasm.mjs /absolute/generated/preview.js /absolute/cases.jsonl
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {pathToFileURL} from 'node:url';
const [factoryFile,casesFile]=process.argv.slice(2);
assert(factoryFile&&casesFile,'Pass generated factory JS and the host cases.jsonl');
const imported=await import(pathToFileURL(path.resolve(factoryFile)).href);
const factory=imported.default??globalThis.createPipNcPreviewModule;
assert.equal(typeof factory,'function');
const module=await factory();
function invoke(input){
  const text=typeof input==='string'?input:JSON.stringify(input);
  const size=module.lengthBytesUTF8(text)+1;
  const pointer=module._malloc(size);assert(pointer,'input allocation');
  let output=0;
  try{
    module.stringToUTF8(text,pointer,size);
    output=module._pipnc_preview(pointer);assert(output,'output allocation');
    return JSON.parse(module.UTF8ToString(output));
  }finally{if(output)module._pipnc_preview_free(output);module._free(pointer);}
}
function equivalent(actual,expected,where){
  if(typeof expected==='number'){
    assert.equal(typeof actual,'number',where);
    // The document identity must match exactly; libm display samples may
    // differ at their last few bits across host and WASM libc builds.
    assert(Number.isFinite(actual)&&Math.abs(actual-expected)<=1e-9*Math.max(1,Math.abs(expected)),`${where}: ${actual} != ${expected}`);
  }else if(expected===null||typeof expected!=='object')assert.deepEqual(actual,expected,where);
  else if(Array.isArray(expected)){
    assert(Array.isArray(actual),where);assert.equal(actual.length,expected.length,where);
    expected.forEach((value,index)=>equivalent(actual[index],value,`${where}[${index}]`));
  }else{
    assert(actual&&typeof actual==='object'&&!Array.isArray(actual),where);
    assert.deepEqual(Object.keys(actual),Object.keys(expected),`${where}: keys/order`);
    for(const key of Object.keys(expected))equivalent(actual[key],expected[key],`${where}.${key}`);
  }
}
let count=0,accepted=0,rejected=0;
for(const line of fs.readFileSync(casesFile,'utf8').trim().split('\n')){
  const row=JSON.parse(line),input={...row.input};
  if(row.expected.ok)input.expected_document_key=row.expected.result.preview.document_key;
  const result=invoke(input);equivalent(result,row.expected,row.name);
  if(row.expected.ok){
    accepted++;assert.equal(result.result.preview.document_key,row.expected.result.preview.document_key,`${row.name}: exact native key`);
    const wrong=invoke({...input,expected_document_key:'0'.repeat(64)});
    assert.equal(wrong.ok,false);assert.equal(wrong.result,undefined);
  }else rejected++;
  count++;
}
for(const input of ['null','{}','{"source":"G1 X1\\u0000G1 X2","compile_context":{},"tools":null,"profile":null}',
  '{"source":"G1 X1","compile_context":{"preview_tool_diameter":01},"tools":null,"profile":null}'])assert.equal(invoke(input).ok,false);
console.log(`PASS actual WASM: ${count} native cases (${accepted} accepted/${rejected} rejected), exact document keys, complete preview geometry, malformed input and mismatch rejection`);
