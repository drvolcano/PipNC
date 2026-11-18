// No packages, DOM or running machine. Run with node tests/frontend/test-line-editor.mjs.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {runInNewContext} from 'node:vm';

const source=readFileSync(new URL('../../src/frontend/pages/programs/page.js',import.meta.url),'utf8');
const sandbox={window:{}};
runInNewContext(source.slice(0,source.indexOf('// Geometry stays independent')),sandbox);
const model=sandbox.window.PipNcLineEditorModel;
let count=0;
function test(name,run){try{run();count++;}catch(error){error.message=name+': '+error.message;throw error;}}
const letters=raw=>Array.from(model.inspect(raw).fields,f=>f.letter).join('');

test('no-op preserves all spelling and comments',()=>{
  const raw='  n010 g01\tX +001.000  y-0.20 (finish; X99) M8 ; F999';
  assert.equal(model.patch(raw,{N:'010',X:'+001.000',Y:'-0.20'}),raw);
});
test('only changed numeric payload is replaced',()=>{
  assert.equal(model.patch('n5 g1 x +001.000 y-2 M8 ; x99',{X:'7,5'}),'n5 g1 x 7.5 y-2 M8 ; x99');
});
test('new words precede trailing comments',()=>{
  assert.equal(model.patch('G1 X10 (keep) ;done',{Y:'2'}),'G1 X10 Y2 (keep) ;done');
});
test('Unicode comments are byte-for-byte preserved',()=>{
  assert.equal(model.patch('(Fräser 🔧) g1 x10 ; äöü',{X:'12.125'}),'(Fräser 🔧) g1 x12.125 ; äöü');
});
test('removing a word preserves a comment between letter and value',()=>{
  assert.equal(model.patch('g1 x (keep) 10 y5',{X:''}),'g1 (keep) y5');
});
test('changing value preserves internal comment and spacing',()=>{
  assert.equal(model.patch('g1 x (keep) 10 y5',{X:'20'}),'g1 x (keep) 20 y5');
});
test('removal and insertion at the old last word coexist',()=>{
  assert.equal(model.patch('G1 X10',{X:'',Y:'3'}),'G1  Y3');
});
test('absent blank parameters are a no-op',()=>assert.equal(model.patch('G1 X10',{Y:'',Z:''}),'G1 X10'));
test('two changes never disturb unrelated words',()=>{
  assert.equal(model.patch('G1X1Y2Z3F400M8',{Y:'-4',F:'500'}),'G1X1Y-4Z3F500M8');
});
test('modal coordinate rows get normal coordinate fields',()=>assert.equal(letters('X1 Y2 F30'),'XYZF'));
test('modal arc rows include centre fields',()=>assert.equal(letters('X0 Y10 I-10 J0'),'XYZIJKF'));
test('M98 edits only its numeric call arguments',()=>{
  assert.equal(letters('N20 M98 P100 L2'),'PLN');
  assert.equal(model.patch('N20 M98 P100 L2 ; pattern',{P:'200',L:'3'}),'N20 M98 P200 L3 ; pattern');
});
test('M98 can explicitly set zero repeats',()=>assert.equal(model.patch('M98 P100',{L:'0'}),'M98 P100 L0'));
test('G4 explains seconds and supports fractional dwell',()=>{
  assert.equal(model.inspect('G4 P1').fields[0].label,'P · Dauer (s)');
  assert.equal(model.patch('G4 P1',{P:'.25'}),'G4 P.25');
});
test('G52 offers all three explicit offsets',()=>assert.equal(letters('G52 X0 Y0'),'XYZ'));
test('G18 helix preserves K and its exact values',()=>assert.equal(model.patch('G18 G3 X10 Z0 K-10 I0 Y2',{K:'-12.5'}),'G18 G3 X10 Z0 K-12.5 I0 Y2'));
test('G64 explains contour tolerance and preserves other words',()=>{assert.equal(model.inspect('G64 P0.002').fields[0].label,'P · Konturtoleranz');assert.equal(model.patch('G64 P0.002',{P:'0.005'}),'G64 P0.005');});
test('standalone feed remains just a feed parameter',()=>assert.equal(letters('F100'),'F'));
test('program labels are not silently renumbered elsewhere',()=>assert.equal(model.patch('O100 (body)',{O:'200'}),'O200 (body)'));
test('G and M commands cannot be changed through numeric fields',()=>assert.throws(()=>model.patch('G1 X1',{G:'2'}),/nicht bearbeitbar/));
test('duplicate parameters are not guessed',()=>assert.match(model.inspect('G1 X1 x2').error,/doppelt/));
test('nested comments stay in raw editor',()=>assert.equal(model.inspect('G1 X1 ((nested))').editable,false));
test('unclosed comment stays in raw editor',()=>assert.equal(model.inspect('G1 X1 (open').editable,false));
test('unmatched comment close stays in raw editor',()=>assert.equal(model.inspect('G1 X1 )').editable,false));
test('a comment splitting a numeric value cannot be lost by replacement',()=>assert.match(model.inspect('G1 X1(keep)0').error,/geteilte Zahl/));
test('unsupported syntax is not rewritten',()=>assert.equal(model.inspect('G1 X[1+2]').editable,false));
test('unsupported word is not rewritten',()=>assert.equal(model.inspect('G1 X1 A2').editable,false));
test('unsupported command is not silently reinterpreted',()=>assert.equal(model.inspect('G81 Z-5').editable,false));
test('nonfinite source is not exposed as an editable number',()=>assert.equal(model.inspect('G1 X'+'9'.repeat(400)).editable,false));
test('a pure comment has no numerical fields',()=>assert.equal(model.inspect('; G1 X999').editable,false));
test('commands without parameters stay readable',()=>assert.equal(model.inspect('G21 G90').editable,false));
test('multiline input is rejected by the line model',()=>assert.equal(model.inspect('G1 X1\nG1 X2').editable,false));
test('the line length bound is applied before scanning',()=>assert.equal(model.inspect(' '.repeat(4097)).editable,false));
for(const value of ['1e2','1 2','NaN','Infinity','1,2,3','1.2.3','--2','🔧']){
  test('invalid numeric edit '+value,()=>assert.throws(()=>model.patch('G1 X1',{X:value}),/Dezimalzahl/));
}
test('commas normalize only edited values',()=>assert.equal(model.patch('G1 X1.000 Y2.000',{X:'1,25'}),'G1 X1.25 Y2.000'));
test('unexpected parameter keys are rejected',()=>assert.throws(()=>model.patch('G4 P1',{X:'2'}),/nicht bearbeitbar/));
test('G41 offers register D as a tool reference, preserving comments',()=>{
  assert.equal(letters('G41 D1 (left)'),'D');
  assert.equal(model.patch('g41 d01 (left)',{D:'2'}),'g41 d2 (left)');
});
test('G42 register can be added and removed without rewriting motion',()=>{
  assert.equal(model.patch('G42 G1 X20 F100 ;edge',{D:'3'}),'G42 G1 X20 F100 D3 ;edge');
  assert.equal(model.patch('G42 D3 X20 F100',{D:''}),'G42  X20 F100');
});
test('tool selection words are editable without changing M6',()=>{
  assert.equal(letters('T3 M6'),'T');
  assert.equal(model.patch('T3 M6',{T:'4'}),'T4 M6');
});
test('G40 has no invented register field',()=>assert.equal(model.inspect('G40').editable,false));

console.log(`${count} line-editor source-preservation tests passed.`);
export {count};
