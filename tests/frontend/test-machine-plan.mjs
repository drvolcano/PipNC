// Inspect actual generated SVG and control anchors, without a browser/machine.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {createContext, runInContext} from 'node:vm';

const source = readFileSync(new URL('../../src/frontend/panel.js', import.meta.url), 'utf8');
let positions, tags;
const context = createContext({
  position: (_v, axis, sign, x, y, angle) => { positions[`${axis}${sign}`] = {x, y, angle}; },
  tag: (_v, axis, x, y) => { tags[axis] = {x, y}; },
});
runInContext(source.slice(source.indexOf('function machinePlan('), source.indexOf('\nfunction position(')), context);
const sizes = [[889, 945], [889, 1400], [889, 500], [600, 400], [350, 290], [320, 260], [320, 900]];
const close = (actual, expected, tolerance = 1e-9) =>
  assert.ok(Math.abs(actual - expected) <= tolerance, `${actual} != ${expected}`);

function elements(svg, kind) {
  return [...svg.matchAll(new RegExp(`<${kind}\\b([^>]*)>`, 'g'))].map(match => {
    const attributes = Object.fromEntries([...match[1].matchAll(/([\w-]+)="([^"]*)"/g)].map(a => [a[1], a[2]]));
    for (const key of ['x', 'y', 'width', 'height', 'x1', 'x2', 'y1', 'y2', 'cx', 'cy', 'r']) {
      if (key in attributes) attributes[key] = Number(attributes[key]);
    }
    return attributes;
  });
}

function draw(width, height, X, Y, Z, controls = true) {
  positions = {}; tags = {};
  const v = {pos: {X, Y, Z}, offset: {X: 0, Y: 0}, knownXY: true, knownZ: true,
    decor: {surfaces: true, trail: true, controls}, history: [{X: 0, Y: 0}, {X: 400, Y: 650}],
    inputs: {refX: false, refY: false, refZ: false, probe: false}};
  const before = JSON.stringify(v);
  const svg = context.machinePlan(v, width, height);
  assert.equal(JSON.stringify(v), before, 'Drawing must not change actual coordinates or offsets');
  const [bed, gantry, head, zHead] = elements(svg, 'rect');
  const zRail = elements(svg, 'line').find(line => line.stroke === 'var(--machine-outline,#428d32)');
  assert.ok(bed && gantry && head && zHead && zRail);
  return {svg, bed, gantry, head, zHead, zRail, positions, tags,
    tool: {x: head.x + head.width / 2, y: head.y + head.height / 2},
    z: zHead.y + zHead.height / 2};
}

test('all XY corners keep portal/head inside the bed and clear of 64px X keys', () => {
  for (const [w, h] of sizes) for (const X of [0, 400]) for (const Y of [0, 650]) for (const Z of [0, 125]) {
    const p = draw(w, h, X, Y, Z), note = `${w}x${h} / ${X},${Y},${Z}`;
    for (const part of [p.bed, p.gantry, p.head, p.zHead]) {
      assert.ok(part.x >= 0 && part.x + part.width <= w + 1e-9, `Horizontal frame: ${note}`);
      assert.ok(part.y >= 0 && part.y + part.height <= h + 1e-9, `Vertical frame: ${note}`);
    }
    assert.ok(p.head.x >= p.bed.x && p.head.x + p.head.width <= p.bed.x + p.bed.width + 1e-9, `Head inside bed X: ${note}`);
    assert.ok(p.head.y >= p.bed.y && p.head.y + p.head.height <= p.bed.y + p.bed.height + 1e-9, `Head inside bed Y: ${note}`);
    assert.ok(p.gantry.y >= p.bed.y && p.gantry.y + p.gantry.height <= p.bed.y + p.bed.height + 1e-9, `Portal inside bed Y: ${note}`);
    close(p.tool.y - (p.gantry.y + p.gantry.height / 2), 32);
    for (const key of ['X-1', 'X1']) {
      const b = p.positions[key];
      assert.ok(b.y - 32 >= p.head.y + p.head.height + 16 - 1e-9, `X key/head clearance: ${note}`);
      assert.ok(b.y - 32 >= p.bed.y + p.bed.height + 16 - 1e-9, `X key/bed clearance: ${note}`);
      assert.ok(b.y + 32 <= h + 1e-9, `X key inside frame: ${note}`);
    }
  }
});

test('X/Y/Z use one pixels-per-mm scale and retain physical directions without endpoint clamping', () => {
  for (const [w, h] of sizes) {
    const front = draw(w, h, 0, 0, 0), back = draw(w, h, 400, 650, 125);
    const sx = (back.tool.x - front.tool.x) / 400;
    const sy = (front.tool.y - back.tool.y) / 650;
    const sz = (front.z - back.z) / 125;
    assert.ok(sx > 0 && sy > 0 && sz > 0);
    close(sx, sy); close(sx, sz);
    close(front.zRail.y2 - front.zRail.y1, 125 * sx);
    close((front.zRail.y2 - front.zRail.y1) / (front.tool.y - back.tool.y), 125 / 650);
    const middle = draw(w, h, 200, 325, 62.5);
    close(middle.tool.x, (front.tool.x + back.tool.x) / 2);
    close(middle.tool.y, (front.tool.y + back.tool.y) / 2);
    close(middle.z, (front.z + back.z) / 2);
    const beyond = draw(w, h, 405, 655, 126);
    close(beyond.tool.x - back.tool.x, 5 * sx);
    close(back.tool.y - beyond.tool.y, 5 * sx);
    close(back.z - beyond.z, sx);
  }
});

test('short metric Z rail has separate nonoverlapping endpoint controls', () => {
  for (const [w, h] of sizes) {
    const p = draw(w, h, 200, 325, 62.5), plus = p.positions.Z1, minus = p.positions['Z-1'];
    assert.ok(plus.y + 32 < p.zRail.y1, 'Z+ is outside the upper scale endpoint');
    assert.ok(minus.y - 32 > p.zRail.y2, 'Z− is outside the lower scale endpoint');
    assert.ok(plus.y + 32 < minus.y - 32, 'Full size Z controls cannot cover each other');
    assert.ok(plus.y - 32 >= 0 && minus.y + 32 <= h);
    close(p.tags.Z.y, (p.zRail.y1 + p.zRail.y2) / 2);
    assert.ok(p.positions.Y1.y < p.positions['Y-1'].y, 'Y+ remains at the back/top');
  }
});
test('the iPad diagram keeps metric travel and sensor geometry with a separate jog panel', () => {
  for (const [w, h] of sizes) {
    const front = draw(w, h, 0, 0, 0, false), back = draw(w, h, 400, 650, 125, false);
    const scale = (back.tool.x - front.tool.x) / 400;
    close((front.tool.y - back.tool.y) / 650, scale);
    close((front.z - back.z) / 125, scale);
    assert.ok(scale > 0);
    for (const frame of [front, back]) {
      assert.deepEqual(frame.positions, {});
      assert.deepEqual(frame.tags, {});
      assert.match(frame.svg, /ipad-table-axes/);
      assert.match(frame.svg, /data-input-function="Taster"/);
      assert.ok(frame.bed.y >= 0 && frame.bed.y + frame.bed.height < h);
    }
  }
});

test('offset, trail, rail and tool points use the same projection and keep drawing layers', () => {
  for (const [w, h] of sizes) {
    const p = draw(w, h, 400, 650, 125), front = draw(w, h, 0, 0, 0);
    const trail = elements(p.svg, 'polyline')[0].points.split(' ').map(point => point.split(',').map(Number));
    close(trail[0][0], front.tool.x); close(trail[0][1], front.tool.y);
    close(trail[1][0], p.tool.x); close(trail[1][1], p.tool.y);
    const zero = elements(p.svg, 'line').filter(line => line['stroke-opacity'] === '.65');
    close(zero[0].y1, front.tool.y); close(zero[1].x1, front.tool.x);
    const rails = elements(p.svg, 'line').filter(line => line.stroke === 'var(--machine-rail,#2c6326)');
    close(rails[0].x1, front.tool.x); close(rails[1].x1, p.tool.x);
    assert.ok(p.svg.indexOf('var(--machine-bed,') < p.svg.indexOf('var(--machine-gantry,'));
    assert.ok(p.svg.indexOf('var(--machine-gantry,') < p.svg.indexOf('var(--machine-tool-head,'));
  }
});
test('unknown XY omits all moving-position geometry while keeping fixed rails, sensor locations and controls',()=>{
  for(const [w,h] of sizes)for(const knownZ of [false,true]){
    positions={};tags={};
    const v={pos:{X:200,Y:325,Z:62.5},offset:{X:0,Y:0},knownXY:false,knownZ,
      decor:{surfaces:true,trail:true},history:[{X:0,Y:0}],inputs:{refX:true,refY:false,refZ:true,probe:false}};
    const before=JSON.stringify(v),svg=context.machinePlan(v,w,h);
    assert.equal(JSON.stringify(v),before);assert.doesNotMatch(svg,/machine-gantry|machine-tool-head|machine-tool-center|data-input-function="RefX"|Bezug fehlt|<polyline/);
    assert.ok(elements(svg,'rect').some(rect=>rect.fill==='var(--machine-bed,#071807)'));
    assert.equal(elements(svg,'line').filter(line=>line.stroke==='var(--machine-rail,#2c6326)').length,2);
    assert.equal(elements(svg,'line').filter(line=>line['stroke-opacity']==='.65').length,0);
    for(const sensor of ['RefY','RefZ','Taster'])assert.match(svg,new RegExp('data-input-function="'+sensor+'"'));
    assert.equal(svg.includes('var(--machine-axis-bg,#193b12)'),knownZ,'Z keeps its separate reference gate');
    assert.deepEqual(Object.keys(positions).sort(),['X-1','X1','Y-1','Y1','Z-1','Z1']);assert.deepEqual(Object.keys(tags).sort(),['X','Y','Z']);
  }
});
test('the actual MAN renderer hides XY for partial reference, stale states and lost hardware without changing control anchors',()=>{
  for(const [refs,fresh,connected,knownXY,knownZ] of [
    [{X:true,Y:false,Z:true},true,true,false,true],
    [{X:false,Y:true,Z:false},true,true,false,false],
    [{X:true,Y:true,Z:true},false,true,false,false],
    [{X:true,Y:true,Z:true},true,false,false,false],
    [{X:true,Y:true,Z:true},true,true,true,true]]){
    positions={};tags={};const graphic={clientWidth:889,clientHeight:945,setAttribute(){},innerHTML:''};
    const state={referenced:refs,hardware_connected:connected,native_limits:{X:[0,400],Y:[0,650],Z:[0,125]},absolute:{X:400,Y:0,Z:125},work_offset:{X:0,Y:0,Z:0}};
    const before=structuredClone(state),c=createContext({state,graphicKey:'',stateDisplay:{syncing:()=>false},isFresh:()=>fresh,
      describedSignals:()=>[],offset:axis=>state.work_offset[axis],$:id=>id==='machine-graphic'?graphic:{},machinePlan:context.machinePlan});
    runInContext(source.slice(source.indexOf('function renderMachine() {'),source.indexOf('\nnew ResizeObserver(')),c);c.renderMachine();
    assert.equal(graphic.innerHTML.includes('var(--machine-tool-head,#10280e)'),knownXY);
    assert.equal(graphic.innerHTML.includes('data-input-function="RefX"'),knownXY);
    assert.equal(graphic.innerHTML.includes('var(--machine-axis-bg,#193b12)'),knownZ);
    assert.doesNotMatch(graphic.innerHTML,/Bezug fehlt/);assert.equal(Object.keys(positions).length,6);assert.deepEqual(state,before);
  }
});
