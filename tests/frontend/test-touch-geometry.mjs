// Geometry in the production touch module, independently of DOM and hardware.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {runInNewContext,Script} from 'node:vm';
const source=readFileSync(new URL('../../src/frontend/pages/touch/page.js',import.meta.url),'utf8');
new Script(source);const box={window:{}};runInNewContext(source.slice(0,source.indexOf('// Touch page DOM')),box);
const G=box.window.PipNcTouchGeometry,near=(a,b,e=1e-9)=>assert.ok(Math.abs(a-b)<=e,`${a} != ${b}`);
let count=0;const test=(name,fn)=>{try{fn();count++;}catch(e){e.message=name+': '+e.message;throw e;}};
const rect={left:20,top:40,width:600,height:300},identity=[1,0,0,0];
function material(axis,q,g,x,y){const px=(x-g.cx)/g.radius,py=(g.cy-y)/g.radius;return G.rotate([px,py,Math.sqrt(Math.max(0,1-px*px-py*py))],[q[0],-q[1],-q[2],-q[3]]);}

test('approved half-great-circle grids share exact reference endpoints and unit norms',()=>{
 for(const axis of ['X','Y']){assert.equal(G.gridCurves[axis].length,24);for(const points of G.gridCurves[axis]){
  assert.equal(points.length,73);for(const p of points)near(Math.hypot(...p),1,1e-12);
  const endpoints=axis==='X'?[[0,-1,0],[0,1,0]]:[[-1,0,0],[1,0,0]];
  for(let k=0;k<3;k++){near(points[0][k],endpoints[0][k]);near(points.at(-1)[k],endpoints[1][k]);}
 }}
});
test('X is Ry and Y is negative Rx, each leaving its own arc endpoints fixed',()=>{
 const angle=.43;for(const axis of ['X','Y']){
  const q=G.spin(identity,axis,angle),r=G.rotate([0,0,1],q),expected=axis==='X'?[Math.sin(angle),0,Math.cos(angle)]:[0,Math.sin(angle),Math.cos(angle)];
  for(let k=0;k<3;k++)near(r[k],expected[k]);for(const points of G.gridCurves[axis])for(const p of [points[0],points.at(-1)]){const fixed=G.rotate(p,q);for(let k=0;k<3;k++)near(fixed[k],p[k]);}
 }
});
test('inverse X and Y grabs project back to the exact finger displacement at off-centre latitudes',()=>{
 for(const axis of ['X','Y'])for(const offset of [0,.6,-.6])for(const sign of [-1,1]){
  const g=G.geometry(rect),fixed=offset*g.radius,rho=Math.sqrt(g.radius*g.radius-fixed*fixed),start=-.25*rho,travel=sign*.3*rho;
  const x=axis==='X'?g.cx+start:g.cx+fixed,y=axis==='Y'?g.cy-start:g.cy-fixed;
  const grab=G.grab(rect,x,y),q=G.spin(identity,axis,.37),point=material(axis,q,g,x,y),accepted=G.motion(grab,axis,travel),next=G.rotate(point,G.spin(q,axis,accepted.radians));
  near(g.cx+g.radius*next[0],axis==='X'?x+travel:x);near(g.cy-g.radius*next[1],axis==='Y'?y-travel:y);
 }
});
test('outside-silhouette travel is discarded and reversal has no accumulated dead travel',()=>{
 const g=G.geometry(rect),grab=G.grab(rect,g.cx,g.cy);const first=G.motion(grab,'X',g.radius);near(first.pixels,g.radius);near(first.radians,Math.PI/2);
 const outside=G.motion(grab,'X',80);near(outside.pixels,0);near(outside.radians,0);
 const reverse=G.motion(grab,'X',-3);near(reverse.pixels,-3);assert.ok(reverse.radians<0);near(grab.coordinateX,g.radius-3);
});
test('a full local diameter is pi radians, independently of fixed perpendicular coordinate',()=>{
 for(const axis of ['X','Y'])for(const offset of [0,.6]){
  const g=G.geometry(rect),fixed=offset*g.radius,rho=Math.sqrt(g.radius*g.radius-fixed*fixed);
  const grab=G.fromOffsets(axis==='X'?-rho:fixed,axis==='Y'?-rho:fixed,g),result=G.motion(grab,axis,2*rho);
  near(result.pixels,2*rho);near(result.radians,Math.PI,1e-7);
 }
});
test('near-pole grabs and large clamps remain finite',()=>{
 const g=G.geometry(rect);for(const p of [[0,1],[0,.999999999],[.999999999,0]]){
  const grab=G.fromOffsets(p[0]*g.radius,p[1]*g.radius,g);assert.ok(grab);
  for(const axis of ['X','Y']){const result=G.motion(grab,axis,10000);assert.ok(Number.isFinite(result.pixels));assert.ok(Number.isFinite(result.radians));}
 }
});
test('normal grabs outside the sphere are rejected',()=>{
 const g=G.geometry(rect);for(const p of [[g.cx+g.radius+1,g.cy],[g.cx,g.cy-g.radius-1],[rect.left,rect.top]])assert.equal(G.grab(rect,...p),null);
});
test('sphere geometry uses the smaller dimension and preserves a common Y/Z vertical scale',()=>{
 for(const [width,height] of [[600,300],[360,700]]){const r={left:0,top:80,width,height},g=G.geometry(r),scale=G.scale(r);
  near(g.radius,156*scale);near(g.cy+(12-200)*scale,r.top+height/2+(12-200)*scale);
  near(g.cy-g.radius,r.top+height/2+(44-200)*scale);near(g.cy+g.radius,r.top+height/2+(356-200)*scale);
 }
});
test('quaternion normalization remains stable through many independent rotations',()=>{
 let x=identity,y=identity;for(let i=0;i<2000;i++){if(i%2)x=G.spin(x,'X',Math.sin(i)*.013);else y=G.spin(y,'Y',Math.sin(i)*.013);}
 near(Math.hypot(...x),1,1e-12);near(Math.hypot(...y),1,1e-12);
});
test('a full turn exactly reproduces each rendered projected grid',()=>{
 for(const axis of ['X','Y']){const full=G.spin(identity,axis,Math.PI*2);assert.deepEqual(G.gridCurves[axis].map(p=>G.path(p,full)),G.gridCurves[axis].map(p=>G.path(p,identity)));}
});
test('hidden hemispheres are split at the horizon rather than bridged with false visible chords',()=>{
 for(const axis of ['X','Y']){const q=G.spin(identity,axis,.61);for(const points of G.gridCurves[axis]){
  const segments=G.segments(points,q),path=G.path(points,q);assert.equal((path.match(/M/g)||[]).length,segments.length);assert.ok(!/[Zz]/.test(path));
  for(const segment of segments)for(const point of segment){assert.ok(point[2]>=-1e-10);near(Math.hypot(...point),1,1e-9);}
 }}
});
test('logical dominant axis keeps X for a tie and does not swap screen signs',()=>{
 assert.equal(G.dominant(0,0),null);assert.equal(G.dominant(5,5),'X');assert.equal(G.dominant(-10,2),'X');assert.equal(G.dominant(2,-10),'Y');
});
console.log(`${count} production sphere geometry tests passed.`);export{count};
