// Pure projection input: no DOM, machine, packages or generated source changes.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {runInNewContext} from 'node:vm';
const projectionSource=readFileSync(new URL('../../src/frontend/pages/programs/preview.js',import.meta.url),'utf8');
const source=readFileSync(new URL('../../src/frontend/pages/programs/page.js',import.meta.url),'utf8');
const sandbox={window:{}};
runInNewContext(projectionSource,sandbox);
runInNewContext(source.slice(0,source.indexOf('// Geometry stays independent')),sandbox);
const prepare=(segments,widths,fallback)=>JSON.parse(JSON.stringify(sandbox.window.PipNcPreviewFootprint.prepare(segments,widths,fallback)));
let count=0;
const test=(name,run)=>{try{run();count++;}catch(e){e.message=name+': '+e.message;throw e;}};
test('rapid and feeds above surface have no swept material',()=>{
  assert.deepEqual(prepare([[0,0,-1,5,0,-1,true],[0,0,2,5,0,2,false]],null,4),[]);
});
test('cutting feed retains XY coordinates and true diameter',()=>{
  assert.deepEqual(prepare([[0,0,-1,5,0,-1,false]],null,4),[{diameter:4,a:[0,0,-1],b:[5,0,-1]}]);
});
test('descending feed clips at Z0 instead of thickening air travel',()=>{
  const cut=prepare([[0,0,2,10,0,-2,false]],null,2)[0];
  assert.deepEqual(cut.a,[5,0,0]);assert.deepEqual(cut.b,[10,0,-2]);
});
test('ascending feed clips at Z0',()=>assert.deepEqual(prepare([[0,0,-1,6,0,2,false]],null,2)[0].b,[2,0,0]));
test('per-move tool diameter survives repeated source locations',()=>{
  const lines=[[0,0,-1,1,0,-1,false],[1,0,-1,2,0,-1,false]];
  assert.deepEqual(prepare(lines,[2,6],4).map(c=>c.diameter),[2,6]);
});
test('unknown tool after a change does not reuse fallback diameter',()=>assert.deepEqual(prepare([[0,0,-1,1,0,-1,false]],[null],4),[]));
test('invalid diameters produce no claimed footprint',()=>{
  for(const d of [undefined,null,0,-1,Infinity,NaN,1001,'4'])assert.deepEqual(prepare([[0,0,-1,1,0,-1,false]],null,d),[]);
});
test('source geometry is never mutated',()=>{
  const lines=[[0,0,2,10,0,-2,false]],before=JSON.stringify(lines);prepare(lines,null,2);assert.equal(JSON.stringify(lines),before);
});
console.log(`${count} preview-footprint tests passed.`);
export {count};
