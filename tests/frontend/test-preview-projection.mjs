// The production projector is shared with the Worker, not a second NC parser.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {createContext,runInContext} from 'node:vm';
const source=readFileSync(new URL('../../src/frontend/pages/programs/preview.js',import.meta.url),'utf8');
const cases=JSON.parse(readFileSync(new URL('./fixtures/preview-projection.json',import.meta.url),'utf8')).cases;
const c=createContext({window:{}});runInContext(source,c);const prepare=c.window.PipNcPreviewProjection.prepare;
test('all four real C drawings retain every projected endpoint, source-call mapping and instruction range',()=>{
  for(const item of cases){
    const p=item.expected.preview,before=JSON.stringify(p),q=prepare(p,false);
    assert.equal(q.segmentCount,p.segments.length,item.name);assert.equal(JSON.stringify(p),before);
    for(const side of ['xy','xz','yz']){
      const v=q.views[side];assert.equal(v.paths.length,p.segments.length);assert.equal(v.starts.length,p.segments.length*2);
      const project=point=>[v.width/2+(point[v.a]-(v.low[v.a]+v.high[v.a])/2)*v.scale,v.height/2-(point[v.b]-(v.low[v.b]+v.high[v.b])/2)*v.scale];
      for(const [i,s] of p.segments.entries()){
        const start=project(s.slice(0,3)),end=project(s.slice(3,6));
        assert.equal(v.paths[i],`M${start[0].toFixed(2)},${start[1].toFixed(2)}L${end[0].toFixed(2)},${end[1].toFixed(2)}`);
        assert.equal(v.starts[i*2],start[0]);assert.equal(v.starts[i*2+1],start[1]);
        assert.equal(v.lengths[i],Math.hypot(end[0]-start[0],end[1]-start[1]));
        assert.equal(q.indices[i],p.segment_instruction_indices[i]);
        for(const line of [s[7],...(s[8]??[])])assert(q.selectionPaths.get(line).includes(i));
      }
      for(const [index,entry] of v.instructions){
        const positions=Array.from(q.indices,(_,i)=>i).filter(i=>q.indices[i]===index),paths=positions.map(i=>v.paths[i]);
        assert.equal(entry.path,paths.map((path,i)=>i?path.slice(path.indexOf('L')):path).join(''));
        assert.equal(entry.cumulative.length,positions.length+1);assert.equal(entry.cumulative[0],0);
      }
    }
  }
});
test('width preparation changes only display extents/footprints and preserves the real source/instruction mapping',()=>{
  const original=cases.find(item=>item.name==='nested-compensated-subroutines').expected.preview;
  const p={...original,tool_diameter:2,segment_tool_diameters:original.segments.map(()=>2)},before=JSON.stringify(p);
  const thin=prepare(p,false),wide=prepare(p,true);
  assert.equal(JSON.stringify(p),before);assert.equal(wide.showWidth,true);assert(wide.views.xy.areas.length>0);
  for(let i=0;i<3;i++){assert(wide.low[i]<=thin.low[i]);assert(wide.high[i]>=thin.high[i]);}
  assert.deepEqual(Array.from(wide.indices),Array.from(thin.indices));
  const repeated=p.blocks.find(block=>['line','arc'].includes(block.type)&&block.source_calls.length);
  assert(wide.selectionMoves.get(repeated.source_calls[0]).includes(repeated.index));assert(wide.lineBlocks.get(repeated.source_line).includes(repeated));
  assert.equal(wide.views.xz.areas.length,0);assert.equal(wide.views.yz.areas.length,0);
});
