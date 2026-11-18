import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {createContext, runInContext} from 'node:vm';

const projectionSource=readFileSync(new URL('../../src/frontend/pages/programs/preview.js',import.meta.url),'utf8');
const source = readFileSync(new URL('../../src/frontend/pages/programs/page.js', import.meta.url), 'utf8');
const pure = createContext({window: {}});
runInContext(projectionSource,pure);
runInContext(source.slice(0, source.indexOf('// Geometry stays independent')), pure);
const model = pure.window.PipNcProgramModel;
const renderSource = source.slice(source.indexOf('  function buildExecutionGeometry('), source.indexOf('\n  const numeric='));

function harness(count = 20000) {
  let now = 0, sourceReads = 0, segmentReads = 0, controls = 0, follow = 0;
  const events = [], editor = {text: 'fixture source'};
  Object.defineProperty(editor, 'value', {get() { sourceReads++; return editor.text; }});
  const segments = Array.from({length: count}, (_, i) => [i, 0, 0, i + 1, 0, 0, false]);
  const indices = segments.map((_, i) => Math.floor(i / 3) + 1);
  const preview = {document_key: 'source-key', segment_instruction_indices: indices,
    segments: new Proxy(segments, {get(target, key) { if (/^\d+$/.test(String(key))) segmentReads++; return target[key]; }})};
  const execution = {run_id: 'run-one', document_key: 'source-key', status: 'running', instruction_index: 1,
    source_line: 1, motion_fraction: .5, position: [0, 0, 0]};
  const views = {};
  const context = createContext({
    window:{PipNcPreviewProjection:pure.window.PipNcPreviewProjection},programModel: model, compiled: {source: editor.text, preview}, execution,
    programDetailsReady:true,executionRetainDisplay:false,executionPositionInvalid:false,executionDetailIdentity:'',
    executionOnline: true, executionDisplayFresh: true, executionConnection: 1, executionSourceLine: 0,
    executionPaintAt: -Infinity, executionPaintKey: '', executionPaintPreview: null,
    programCanStart: false, executionOwnerRun: null, controllerSwitching: false, executionBusy: false, executionSupported: true,
    executionViews: views, byId: id => id === 'gcode-source' ? editor : {},
    performance: {now: () => now}, executionControls: matches => { controls++; events.push(['controls', matches]); },
    followActiveLine: matches => { follow++; events.push(['follow', matches]); return false; }, renderGutter() {},
  });
  runInContext(source.split('\n').find(line => line.includes('const executionMatches=')), context);
  runInContext(source.split('\n').find(line => line.includes('const executionLocksCode=')), context);
  runInContext(renderSource, context);
  for (const [index, side] of ['xy', 'xz', 'yz'].entries()) {
    const node = name => ({values: {}, setAttribute(key, value) {
      this.values[key] = String(value); events.push([side, name, key, String(value)]);
    }});
    const paths = segments.map((_, i) => `M${i},0L${i + 1},0`);
    views[side] = {project: p => [p[index % 2], p[index === 0 ? 1 : 2]], dot: node('dot'), current: node('current'),
      svg: {classList: {add() {}, remove() {}}}, active: false, instruction: null, terminal: null,
      lengths: segments.map(() => 1), instructions: context.buildExecutionGeometry(paths, segments.map(() => 1), indices),
      feed: {setAttribute() { throw Error('Static complete feed geometry must not be rewritten'); }},
      rapid: {setAttribute() { throw Error('Static complete rapid geometry must not be rewritten'); }}};
  }
  return {context, execution, preview, views, editor, events,
    paint: time => { now = time; context.renderProgram(); },
    counters: () => ({sourceReads, segmentReads, controls, follow}),
  };
}

test('actual point consumes every snapshot while instruction and follow work are capped at4Hz', () => {
  const h = harness();
  for (let i = 0; i < 20; i++) {
    h.execution.position = [i + .125, -i, i / 2];
    h.execution.instruction_index = i + 1;
    h.execution.source_line = i + 1;
    h.paint(i * 50);
    assert.equal(h.views.xy.dot.values.cx, String(i + .125));
    assert.equal(h.views.xy.dot.values.cy, String(-i));
    assert.equal(h.views.xz.dot.values.cy, String(i / 2));
  }
  assert.deepEqual(h.counters(), {sourceReads: 20, segmentReads: 12, controls: 20, follow: 4});
  assert.equal(h.events.filter(e => e[1] === 'dot' && e[2] === 'cx').length, 60);
  const geometryWrites = h.events.filter(e => e[1] === 'current' && e[2] === 'd');
  assert.equal(geometryWrites.length, 12);
  assert.ok(geometryWrites.every(e => e[3].length < 100), 'Only the cached current instruction is parsed, not20k segments');
  const firstControls = h.events.findIndex(e => e[0] === 'controls');
  assert.ok(h.events.findIndex(e => e[1] === 'dot') < firstControls, 'Point updates precede editor/control work');
});

test('terminal, pause and identity changes bypass decorative throttling immediately', () => {
  const h = harness(30);
  h.paint(0);
  h.execution.position = [0, -2, 0];
  h.execution.status = 'paused'; h.paint(10);
  assert.equal(h.counters().controls, 2);
  assert.equal(h.views.xy.dot.values.cx, '0');
  assert.equal(h.views.xy.dot.values.cy, '-2');
  h.context.programCanStart = true; h.paint(20);
  assert.equal(h.counters().controls, 3);
  h.execution.status = 'completed'; h.paint(30);
  assert.equal(h.views.xy.current.values.d, '');
  assert.equal(h.counters().controls, 4);
  h.execution.run_id = 'run-two'; h.execution.status = 'running'; h.paint(40);
  assert.equal(h.counters().controls, 5);
  h.editor.text = 'other draft'; h.paint(50);
  assert.equal(h.views.xy.dot.values.visibility, 'hidden');
  assert.equal(h.views.xy.current.values.d, '');
  h.editor.text = h.context.compiled.source; h.context.executionOnline = false; h.paint(60);
  assert.equal(h.views.xy.dot.values.visibility, 'hidden');
  assert.notEqual(h.views.xy.current.values.d, '', 'Restored source restores the current marker without waiting for another instruction');
  h.context.executionOnline = true; h.context.executionConnection++; h.paint(70);
  assert.equal(h.views.xy.dot.values.visibility, 'visible');
  h.execution.document_key = 'other-key'; h.paint(80);
  assert.equal(h.views.xy.dot.values.visibility, 'hidden');
});

test('control gates are evaluated for every state even within the decorative throttle interval', () => {
  const h = harness(30);
  h.paint(0);
  h.context.manualBusy = true; h.paint(1);
  h.context.programReadOnly = true; h.paint(2);
  h.context.controllerSwitching = true; h.paint(3);
  h.context.executionBusy = true; h.paint(4);
  h.execution.can_pause = false; h.paint(5);
  h.context.programCanStart = false; h.paint(6);
  assert.equal(h.counters().controls, 7);
  assert.equal(h.counters().follow, 1, 'Only editor and path decoration are throttled');
});

test('point is never interpolated or drawn for nonfinite coordinates', () => {
  const h = harness(6);
  h.execution.position = [-1.234, 0, 2.5]; h.paint(0);
  assert.equal(h.views.xy.dot.values.cx, '-1.234');
  assert.equal(h.views.xy.dot.values.cy, '0');
  h.execution.position = [9.876, -2.345, 0]; h.paint(1);
  assert.equal(h.views.xy.dot.values.cx, '9.876');
  assert.equal(h.views.xy.dot.values.cy, '-2.345');
  h.execution.position = [NaN, 0, 0]; h.paint(2);
  assert.equal(h.views.xy.dot.values.visibility, 'hidden');
  h.execution.position = [0, Infinity, 0]; h.paint(3);
  assert.equal(h.views.xy.dot.values.visibility, 'hidden');
  h.execution.position = [1, 2, 3]; h.context.executionDisplayFresh = false; h.paint(4);
  assert.equal(h.views.xy.dot.values.visibility, 'hidden', 'Resynchronization hides the actual point without changing its source or coordinates');
  h.context.executionDisplayFresh = true; h.paint(5);
  assert.equal(h.views.xy.dot.values.cx, '1');
});

test('instruction cache is constructed once from bounded display geometry and keeps prefix lengths', () => {
  const h = harness(20000), cache = h.views.xy.instructions;
  assert.equal(cache.size, 6667);
  assert.equal(cache.get(1).path, 'M0,0L1,0L2,0L3,0');
  assert.deepEqual(Array.from(cache.get(1).cumulative), [0, 1, 2, 3]);
  assert.equal(cache.get(6667).path, 'M19998,0L19999,0L20000,0');
  assert.equal(h.context.buildExecutionGeometry(['M0,0L1,0'], [1], []).size, 0);
});

test('gutter checks source identity once, not once for each visible row', () => {
  const h = harness(30);
  h.editor.clientHeight = 400; h.editor.scrollTop = 0; h.editor.selectionStart = h.editor.selectionEnd = 0;
  const node = () => ({style: {}, classList: {toggle() {}}, append() {}, replaceChildren() {}});
  const gutter = node();
  h.context.byId = id => id === 'gcode-source' ? h.editor : gutter;
  h.context.getComputedStyle = () => ({lineHeight: '20', paddingTop: '0'});
  h.context.document = {createDocumentFragment: node, createElement: node};
  h.context.displayRows = Array.from({length: 100}, (_, i) => ({line: i + 1, start: i * 10, text: 'G1 X1'}));
  h.context.lineAt = offset => Math.floor(offset / 10) + 1;
  h.context.lineInfo = () => ({});
  runInContext(source.slice(source.indexOf('  function renderGutter('), source.indexOf('\n  function selectionChanged(')), h.context);
  h.context.renderGutter();
  assert.equal(h.counters().sourceReads, 1);
  h.context.renderGutter(true);
  assert.equal(h.counters().sourceReads, 1);
});
