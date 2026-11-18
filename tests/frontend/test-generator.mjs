import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {createContext,runInContext} from 'node:vm';

const source=readFileSync(new URL('../../src/frontend/pages/programs/generator.js',import.meta.url),'utf8');
const reference=JSON.parse(readFileSync(new URL('./fixtures/generator.json',import.meta.url),'utf8'));
const plain=value=>JSON.parse(JSON.stringify(value));
function generator(onYield=()=>{}){
  const context=createContext({window:{},setTimeout(callback){onYield();callback();}});
  runInContext(source,context);return context.window.PipNcGenerator;
}
test('browser CAM matches all 48 independently recorded native C source/validation fixtures',async()=>{
  assert.equal(reference.schema,1);assert.equal(reference.cases.length,48);
  const local=generator();
  for(const item of reference.cases){
    let result;try{result=plain(await local.generate(item.data,item.tools??null));}catch(error){result={error:error.message};}
    assert.deepEqual(result,item.expected,item.name);
  }
});
test('nominal sketch preserves unrotated 2x2 call order and exact rotated rounded-rectangle bounds',()=>{
  const local=generator(),recipe={shape:{length:40,width:20,corner_radius:3,angle:30},repeat:{count_x:2,count_y:2,delta_x:-50,delta_y:30}};
  const first=plain(local.sketch(recipe));assert.deepEqual(first.centres,[[0,0],[-50,0],[0,30],[-50,30]]);
  const ex=Math.cos(Math.PI/6)*17+Math.sin(Math.PI/6)*7+3,ey=Math.sin(Math.PI/6)*17+Math.cos(Math.PI/6)*7+3;
  assert.deepEqual(first.bounds,{low:[-50-ex,-ey],high:[ex,30+ey]});
  assert.deepEqual(plain(local.sketch({...recipe,cut:{tool_diameter:999,depth:-1,feed:NaN}})),first,'Cutting values never resize the nominal sketch');
  const circle=plain(local.sketch({shape:{length:20,width:20,corner_radius:10,angle:127}}));
  assert.deepEqual(circle.bounds,{low:[-10,-10],high:[10,10]});
  assert.throws(()=>local.sketch({...recipe,repeat:{count_x:101}}));
  assert.throws(()=>local.sketch({...recipe,shape:{...recipe.shape,length:NaN}}));
});
test('source budget is 512KiB, generation cooperates, and arrays cannot impersonate tool objects',async()=>{
  let yields=0;const local=generator(()=>yields++),data=structuredClone(reference.cases.find(c=>c.expected.source).data);
  data.cut.mode='contour';data.cut.depth=100;data.cut.stepdown=1;data.cut.feed=1e150;data.cut.entry_feed=1e150;
  const result=await local.generate(data);assert.ok(result.source.length>131072);assert.ok(result.source.length<=524288);assert.ok(yields>10);
  data.shape={length:1e200,width:1e200,corner_radius:1e199};data.cut.feed=1e300;data.cut.entry_feed=1e300;
  await assert.rejects(local.generate(data),/512 KiB/);
  const table=[];table.tools=[];await assert.rejects(local.generate(reference.cases[0].data,table),/Werkzeugtabellen/);
  const row=[];Object.assign(row,{number:1,diameter:4,diameter_correction:0});
  await assert.rejects(local.generate(reference.cases[0].data,{tools:[row]}),/Werkzeugeintrag/);
});
