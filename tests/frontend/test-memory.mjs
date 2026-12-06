import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
import {createContext, runInContext} from 'node:vm';
import {installStatusText} from './helpers/status-text.mjs';

const source = readFileSync(new URL('../../src/frontend/pages/memory/page.js', import.meta.url), 'utf8');
const axes = ['X', 'Y', 'Z'];

class Element {
  constructor() {
    this.attributes = new Map();
    this.selectors = new Map();
    this.dataset = {};
    this.textContent = '';
    this.hidden = false;
    this.disabled = true;
    this.handlers = new Map();
    this.style = {removeProperty() {}, setProperty() {}};
    const classes = new Set();
    this.classList = {
      add: value => classes.add(value), remove: value => classes.delete(value),
      contains: value => classes.has(value),
      toggle: (value, enabled) => enabled ? classes.add(value) : classes.delete(value),
    };
  }
  querySelector(selector) { return this.selectors.get(selector) ?? null; }
  querySelectorAll(selector) { return this.selectors.get(selector) ?? []; }
  setAttribute(key, value) { this.attributes.set(key, String(value)); }
  getAttribute(key) { return this.attributes.get(key) ?? null; }
  toggleAttribute(key, enabled) {
    if (key === 'hidden') this.hidden = enabled;
    if (enabled) this.attributes.set(key, ''); else this.attributes.delete(key);
  }
  addEventListener(type, handler) { this.handlers.set(type, handler); }
  getBoundingClientRect() { return {left: 0, top: 0, right: 20, bottom: 20}; }
  setPointerCapture(pointer) { this.capturedPointer = pointer; }
  hasPointerCapture(pointer) { return this.capturedPointer === pointer; }
  releasePointerCapture() { this.capturedPointer = undefined; }
}

function cell(axis) {
  const node = new Element();
  node.dataset.memAxis = axis;
  for (const selector of ['.mem-pick', '.mem-value', '.mem-zero-marker', '.mem-min', '.mem-max', '.mem-flags span']) {
    node.selectors.set(selector, new Element());
  }
  return node;
}

function row(slot) {
  const node = new Element(), actions = new Element();
  node.dataset.memSlot = slot;
  node.cells = axes.map(cell);
  actions.selectors.set('strong', new Element());
  const buttons = ['zero', 'min', 'max'].map(action => {
    const button = new Element();
    button.dataset.memAction = action;
    return button;
  });
  actions.selectors.set('button', buttons[0]);
  // querySelectorAll('button') and querySelector('button') share the selector.
  actions.querySelectorAll = selector => selector === 'button' ? buttons : [];
  node.selectors.set('[data-mem-axis]', node.cells);
  node.selectors.set('.mem-actions', actions);
  node.selectors.set('.mem-save button', new Element());
  node.selectors.set('.mem-frame', new Element());
  return node;
}

function harness() {
  const ids = Object.fromEntries(['memory-view', 'mem-table', 'mem-machine-min', 'mem-machine-max',
    'mem-machine-zero', 'mem-machine-frame', 'mem-z-guard', 'mem-z-blocked', 'mem-limits-note', 'mem-instruction']
    .map(id => [id, new Element()]));
  const slots = Object.fromEntries([...'ABCDEF'].map(slot => [slot, row(slot)]));
  ids['mem-table'].selectors.set('[data-mem-slot]', Object.values(slots));
  for (const side of ['min', 'max']) {
    const node = row(null), actions = node.querySelector('.mem-actions'), reset = new Element();
    reset.textContent = side === 'min' ? 'Min' : 'Max';
    actions.selectors.set('button', reset);
    actions.querySelectorAll = selector => selector === 'button' ? [reset, ...(side === 'min' ? [ids['mem-machine-zero']] : [])] : [];
    ids['mem-machine-' + side] = node;
  }
  ids['mem-z-guard'].parentElement = new Element();
  let markup = '';
  Object.defineProperty(ids['memory-view'], 'innerHTML', {
    get: () => markup,
    set: value => {
      markup = value;
      const match = value.match(/id="mem-machine-zero"[^>]*>([^<]*)<\/button>/);
      assert.ok(match, 'Actual minus-row markup must contain machine Zero');
      ids['mem-machine-zero'].textContent = match[1];
    },
  });
  const calls = [];
  const windowHandlers = new Map();
  let now = 0;
  const context = createContext({window: {addEventListener(type, handler) {windowHandlers.set(type, handler);}}, document: {getElementById: id => ids[id]},
    performance: {now: () => now}, requestAnimationFrame() {}, cancelAnimationFrame() {}});
  installStatusText(context);
  runInContext(source, context);
  const memory = context.window.PipNcMemory;
  memory.init({command: (action, fields) => calls.push({action, ...JSON.parse(JSON.stringify(fields))}), formatPosition: (node, value) => {
    node.textContent = value === null ? '—' : String(value);
    node.setAttribute('aria-label', node.textContent);
  }});
  const state = {
    controller: {epoch: 'one'}, absolute: {X: 400, Y: 0, Z: 125}, relative: {X: 400, Y: 0, Z: 125},
    referenced: {X: true, Y: true, Z: true}, work_offset: {X: 0, Y: 0, Z: 0},
    capabilities: {axes: [...axes]}, position_slots: {A: {X: 20, Y: 30, Z: 40}},
    slot_zeros: {}, slot_limits: {}, machine_limits: {X: [0, 400], Y: [0, 650], Z: [0, 125]},
  };
  const view = {page: 'memory', idle: true, fresh: true};
  const update = () => memory.update(JSON.parse(JSON.stringify(state)), {...view});
  update();
  return {ids, slots, calls, state, view, update, windowHandlers, advance: ms => { now += ms; },
    select: (axis, side = 'min') => ids['mem-machine-' + side].cells[axes.indexOf(axis)].querySelector('.mem-pick').onclick(),
    marker: axis => ids['mem-machine-min'].cells[axes.indexOf(axis)].querySelector('.mem-zero-marker'),
  };
}

test('POS removes the M row and Hier nullen and puts exactly one Zero beside the unchanged Min action', () => {
  const h = harness(), markup = h.ids['memory-view'].innerHTML;
  assert.equal(markup.includes('id="mem-current"'), false);
  assert.equal(markup.includes('mem-zero-here'), false);
  assert.equal(markup.includes('Hier nullen'), false);
  assert.equal((markup.match(/id="mem-machine-zero"/g) ?? []).length, 1);
  const minus = markup.slice(markup.indexOf('id="mem-machine-min"'), markup.indexOf('data-mem-slot="A"'));
  assert.match(minus, />Min<\/button>[\s\S]*id="mem-machine-zero"/);
  assert.equal(h.ids['mem-machine-min'].querySelector('.mem-actions').querySelector('button').textContent, 'Min');
  assert.equal(h.ids['mem-machine-max'].querySelector('.mem-actions').querySelector('button').textContent, 'Max');
});

test('minus Zero marks the machine coordinate frame regardless of the actual nonzero position', () => {
  const h = harness();
  assert.deepEqual(axes.map(axis => h.marker(axis).hidden), [false, false, false]);
  h.select('X');
  assert.equal(h.ids['mem-machine-zero'].textContent, 'Zero');
  assert.equal(h.ids['mem-machine-zero'].getAttribute('aria-pressed'), 'true');
  assert.equal(h.ids['mem-machine-zero'].classList.contains('selected'), true);
  h.state.absolute.X = h.state.relative.X = 250;
  h.update();
  assert.equal(h.marker('X').hidden, false);
  assert.equal(h.ids['mem-machine-min'].cells[0].querySelector('.mem-value').textContent, '0');
  assert.deepEqual(h.calls, []);
  assert.deepEqual(h.state.work_offset, {X: 0, Y: 0, Z: 0});
});

test('minus Zero only clears the selected offset and waits for the server without changing operator values', () => {
  const h = harness();
  h.state.work_offset.X = 400;
  h.state.relative.X = 0;
  h.state.machine_limits.X[0] = -25;
  h.state.slot_limits.X = {min: {slot: 'A', value: 20}, max: {slot: 'A', value: 20}};
  h.update();
  const before = structuredClone(h.state);
  assert.equal(h.marker('X').hidden, true);
  h.select('X');
  const zero = h.ids['mem-machine-zero'];
  assert.match(zero.getAttribute('aria-label'), /Maschinenkoordinaten X.*Werkstückversatz löschen/);
  zero.onclick();
  assert.deepEqual(h.calls, [{action: 'clear_offset', axis: 'X'}]);
  assert.deepEqual(h.state, before, 'No optimistic position, minimum, maximum, slot or offset write');
  h.state.work_offset.X = 0;
  h.state.relative.X = 400;
  h.update();
  assert.equal(h.marker('X').hidden, false);
  assert.equal(zero.getAttribute('aria-pressed'), 'true');
  assert.equal(h.ids['mem-machine-min'].cells[0].querySelector('.mem-value').textContent, '-25');
  assert.match(h.ids['mem-machine-min'].cells[0].querySelector('.mem-pick').getAttribute('aria-label'), /Maschinenkoordinaten aktiv/);
});

test('slot Zero keeps its distinct action and marker even when that slot has machine zero', () => {
  const h = harness();
  h.state.position_slots.A.X = 0;
  h.state.slot_zeros.X = 'A';
  h.update();
  assert.equal(h.marker('X').hidden, true);
  const slot = h.slots.A;
  assert.equal(slot.cells[0].querySelector('.mem-zero-marker').hidden, false);
  slot.cells[0].querySelector('.mem-pick').onclick();
  slot.querySelector('.mem-actions').querySelectorAll('button')[0].onclick();
  assert.deepEqual(h.calls, [{action: 'slot_zero', slot: 'A', axis: 'X', shown_target: 0, enabled: false}]);
  h.select('X');
  h.ids['mem-machine-zero'].onclick();
  assert.deepEqual(h.calls[1], {action: 'clear_offset', axis: 'X'});
});

test('Min and Max still remove only their existing slot-bound limit, independently of Zero', () => {
  for (const side of ['min', 'max']) {
    const h = harness();
    h.state.slot_limits.X = {[side]: {slot: 'A', value: 20}};
    h.state.work_offset.X = 123;
    h.update();h.select('X', side);
    const reset = h.ids['mem-machine-' + side].querySelector('.mem-actions').querySelector('button');
    assert.equal(reset.disabled, false);reset.onclick();
    assert.deepEqual(h.calls, [{action: 'slot_limit', slot: 'A', axis: 'X', side, enabled: false}]);
    assert.equal(h.state.work_offset.X, 123);
  }
});

test('minus Zero cannot fire for the plus or a slot selection or after deselection', () => {
  const h = harness(), zero = h.ids['mem-machine-zero'];
  for (const pick of [() => h.select('X', 'max'), () => h.slots.A.cells[0].querySelector('.mem-pick').onclick(), () => {h.select('Y');h.select('Y');}]) {
    pick();zero.onclick();assert.deepEqual(h.calls, []);
  }
});

test('minus Zero preserves page, idle/ownership, freshness, reference, axis and known-position guards', () => {
  for (const setup of [
    h => { h.view.idle = false; },
    h => { h.view.page = 'manual'; },
    h => { h.view.fresh = false; },
    h => { h.state.referenced.Y = false; },
    h => { h.state.capabilities.axes = ['X', 'Y']; },
    h => { h.state.absolute.Z = null; },
  ]) {
    const h = harness(), zero = h.ids['mem-machine-zero'];h.select('Z');
    setup(h);h.update();assert.equal(zero.disabled, true);zero.onclick();assert.deepEqual(h.calls, []);
  }
});

test('adapter epoch changes and Escape invalidate the selected Zero action before a delayed click', () => {
  for (const invalidate of [
    h => { h.state.controller = {epoch: 'two'};h.update(); },
    h => h.ids['memory-view'].handlers.get('keydown')({key: 'Escape'}),
  ]) {
    const h = harness(), zero = h.ids['mem-machine-zero'];h.select('Z');
    assert.equal(zero.disabled, false);invalidate(h);
    assert.equal(h.ids['mem-machine-min'].querySelector('.mem-actions').hidden, true);
    zero.onclick();assert.deepEqual(h.calls, []);
  }
});

const frameButton = (h, slot = 'A') => h.slots[slot].querySelector('.mem-frame');
const press = button => button.handlers.get('pointerdown')({button: 0, isPrimary: true, pointerId: 1});
const click = button => button.onclick({detail: 1, pointerId: 1});

test('left labels are real accessible buttons and do not add per-slot XYZ quickbuttons', () => {
  const markup = harness().ids['memory-view'].innerHTML;
  for (const slot of [...'ABCDEF']) assert.match(markup, new RegExp(`<button[^>]+class="mem-slot mem-frame"[^>]+aria-label="Slot ${slot} als Werkstücknullpunkt für X, Y und Z verwenden"`));
  assert.match(markup, /id="mem-machine-frame"[^>]+aria-label="Maschinenkoordinaten für X, Y und Z verwenden/);
  assert.doesNotMatch(markup, />[XYZ]0<|>=0</);
});

test('a slot label sends exactly one atomic all-axis activation with the displayed saved point', () => {
  const h = harness(), button = frameButton(h), before = structuredClone(h.state);
  assert.equal(button.disabled, false);press(button);click(button);
  assert.deepEqual(h.calls, [{action: 'slot_zero_all', slot: 'A', shown_position: {X: 20, Y: 30, Z: 40}}]);
  assert.deepEqual(h.state, before, 'No optimistic slot, offset, limit or machine-position changes');
  h.state.slot_zeros = {X: 'A', Y: 'A', Z: 'A'};h.state.work_offset = {...h.state.position_slots.A};h.update();
  assert.equal(button.getAttribute('aria-pressed'), 'true');
  assert.equal(button.classList.contains('selected'), true);
  assert.equal(h.slots.A.querySelector('.mem-save button').disabled, true, 'An active zero slot remains protected against overwrite');
  press(button);click(button);
  assert.deepEqual(h.calls[1], h.calls[0], 'Already-active click activates idempotently; never toggles off');
});

test('minus label atomically clears all offsets independently of stored limits and numeric minima', () => {
  const h = harness(), button = h.ids['mem-machine-frame'];
  h.state.machine_limits = {X: [-25, 400], Y: [-40, 650], Z: [2, 125]};
  h.state.work_offset = {X: 20, Y: 30, Z: 40};h.state.slot_zeros = {X: 'A', Y: 'A', Z: 'A'};
  h.state.slot_limits.X = {min: {slot: 'A', value: 20}};h.update();
  const before = structuredClone(h.state);
  assert.equal(button.getAttribute('aria-pressed'), 'false');press(button);click(button);
  assert.deepEqual(h.calls, [{action: 'clear_offsets'}]);assert.deepEqual(h.state, before);
  h.state.work_offset = {X: 0, Y: 0, Z: 0};h.state.slot_zeros = {};h.update();
  assert.equal(button.getAttribute('aria-pressed'), 'true');
  press(button);click(button);assert.deepEqual(h.calls[1], {action: 'clear_offsets'});
});

test('mixed axis origins never mark a complete slot or the machine frame as active', () => {
  const h = harness();h.state.slot_zeros = {X: 'A', Y: 'B', Z: 'A'};h.state.work_offset = {X: 0, Y: 0, Z: 0};h.update();
  for (const slot of [...'ABCDEF']) assert.equal(frameButton(h, slot).getAttribute('aria-pressed'), 'false');
  assert.equal(h.ids['mem-machine-frame'].getAttribute('aria-pressed'), 'false');
  h.state.slot_zeros = {};h.state.work_offset.Z = 1;h.update();assert.equal(h.ids['mem-machine-frame'].getAttribute('aria-pressed'), 'false');
});

test('slot all-axis activation rejects incomplete or nonfinite XYZ instead of partially activating', () => {
  for (const point of [undefined, {X: 1, Y: 2}, {X: 1, Y: 2, Z: null}, {X: true, Y: 2, Z: 3}, {X: '1', Y: 2, Z: 3}, {X: Infinity, Y: 2, Z: 3}]) {
    const h = harness();h.state.position_slots.A = point;h.update();const button = frameButton(h);
    assert.equal(button.disabled, true);button.onclick();assert.deepEqual(h.calls, []);
  }
});

test('both left actions keep idle, page, fresh, full-reference, all-axis capability and actual-position guards', () => {
  for (const setup of [
    h => {h.view.idle = false;}, h => {h.view.page = 'manual';}, h => {h.view.fresh = false;},
    h => {h.state.referenced.Z = false;}, h => {h.state.capabilities.axes = ['X', 'Y'];},
    h => {h.state.absolute.Z = null;},
    h => {h.state.spindle = true;}, h => {h.state.coolant = true;},
    h => {h.state.controller.id = 'ethercat';h.state.ethercat = {do: 1};},
    h => {h.state.controller.id = 'ethercat';h.state.ethercat = {};},
  ]) {
    const h = harness();setup(h);h.update();
    for (const button of [frameButton(h), h.ids['mem-machine-frame']]) {assert.equal(button.disabled, true);button.onclick();}
    assert.deepEqual(h.calls, []);
  }
});
test('ESP all-axis POS edits permit only physical Alive and reject actuator/reserved/missing raw outputs',()=>{
  for(const [raw,disabled] of [[0,false],[1,false],[2,true],[4,true],[7,true],[8,true],[9,true],[128,true],[129,true],[undefined,true],[null,true],[NaN,true],['1',true],[-1,true],[256,true]]){
    const h=harness();Object.assign(h.state.controller,{id:'ethercat',runtime:'esp32-p4'});h.state.ethercat={do:raw};h.update();
    for(const button of [frameButton(h),h.ids['mem-machine-frame']]){assert.equal(button.disabled,disabled,String(raw));if(disabled)button.onclick();}
    assert.equal(h.state.ethercat.do,raw);assert.deepEqual(h.calls,[],'rendering/admission never writes an output or activates an origin');
  }
});

test('a pointer release cannot activate a different label or reuse a click intent', () => {
  const h = harness(), slot = frameButton(h), machine = h.ids['mem-machine-frame'];
  press(slot);click(machine);assert.deepEqual(h.calls, []);
  click(slot);click(slot);assert.equal(h.calls.length, 1);
  press(slot);slot.handlers.get('pointercancel')();click(slot);assert.equal(h.calls.length, 1);
});

test('epoch, ownership/freshness loss and Escape cancel an old pointer intent even after re-enabling', () => {
  for (const invalidate of [
    h => {h.state.controller.epoch = 'two';h.update();},
    h => {h.view.idle = false;h.update();h.view.idle = true;h.update();},
    h => {h.view.fresh = false;h.update();h.view.fresh = true;h.update();},
    h => {h.state.referenced.Z = false;h.update();h.state.referenced.Z = true;h.update();},
    h => {h.state.spindle = true;h.update();h.state.spindle = false;h.update();},
    h => {h.state.coolant = true;h.update();h.state.coolant = false;h.update();},
    h => h.ids['memory-view'].handlers.get('keydown')({key: 'Escape'}),
    h => h.windowHandlers.get('blur')(),
  ]) {
    for (const choose of [h => frameButton(h), h => h.ids['mem-machine-frame']]) {
      const h = harness(), button = choose(h);press(button);invalidate(h);click(button);assert.deepEqual(h.calls, []);
      press(button);click(button);assert.equal(h.calls.length, 1, 'A new deliberate press remains possible');
    }
  }
});

test('saved XYZ changes between press and release cancel activation instead of accepting unseen coordinates', () => {
  const h = harness(), button = frameButton(h);press(button);h.state.position_slots.A.Y = 31;h.update();click(button);assert.deepEqual(h.calls, []);
  press(button);click(button);assert.equal(h.calls[0].shown_position.Y, 31);
});

test('keyboard and assistive activation remain explicit and an old key intent cannot cross an epoch', () => {
  const h = harness(), button = frameButton(h);
  button.handlers.get('keydown')({key: 'Enter', repeat: false});button.onclick({detail: 0});assert.equal(h.calls.length, 1);
  button.handlers.get('keydown')({key: ' ', repeat: false});h.state.controller.epoch = 'two';h.update();button.onclick({detail: 0});assert.equal(h.calls.length, 1);
  button.onclick({detail: 0});assert.equal(h.calls.length, 2);
});
test('stored pending limits are described as unconfirmed and remain editable', () => {
  const h=harness();h.state.controller.id='ethercat';h.state.ethercat={do:0};
  h.state.motion_limits_ready=false;h.state.pos_limits={pending:true};
  h.state.capabilities.slot_limits=true;h.update();
  assert.match(h.ids['mem-limits-note'].textContent,/gespeichert.*Bestätigung steht aus/);
  const slot=h.slots.A;slot.cells[0].querySelector('.mem-pick').onclick();
  assert.equal(slot.querySelector('.mem-actions').querySelectorAll('button')[1].disabled,false);
  h.state.pos_limits={pending:true,error:'Minimum liegt über Maximum'};h.update();
  assert.match(h.ids['mem-limits-note'].textContent,/nicht übernommen: Minimum liegt über Maximum/);
  assert.equal(slot.querySelector('.mem-actions').querySelectorAll('button')[1].disabled,false);
});

test('unmatched or absent POS extras retain numbers but disable every stored-position action', () => {
  const h=harness(),cell=h.slots.A.cells[0].querySelector('.mem-value');assert.equal(cell.textContent,'20');
  h.view.details=false;delete h.state.position_slots;delete h.state.machine_limits;delete h.state.pos_limits;h.update();
  assert.equal(cell.textContent,'20');assert.equal(h.ids['mem-machine-min'].cells[0].querySelector('.mem-value').textContent,'0');
  assert.equal(frameButton(h).disabled,true);assert.equal(h.ids['mem-machine-frame'].disabled,true);assert.equal(h.ids['mem-z-guard'].disabled,true);
  frameButton(h).onclick();h.ids['mem-machine-frame'].onclick();assert.deepEqual(h.calls,[]);
  h.state.position_slots={A:{X:999,Y:998,Z:997}};h.update();assert.equal(cell.textContent,'20','Wrong-view values are never adopted');
  h.view.details=true;h.state.position_slots={A:{X:21,Y:31,Z:41}};h.update();assert.equal(cell.textContent,'21');
});
test('POS extras pending invalidates a pointer intent even after identical matched data returns',()=>{
  const h=harness(),button=frameButton(h);press(button);h.view.details=false;h.update();
  h.view.details=true;h.update();click(button);assert.deepEqual(h.calls,[]);
});
test('retained POS decoration never fills a fresh lost reference or unknown actual coordinate',()=>{
  for(const invalidate of [h=>{h.state.referenced.Z=false;},h=>{h.state.absolute.Z=null;}]){
    const h=harness();h.view.details=false;h.update();invalidate(h);h.update();h.view.details=true;h.update();
    assert.equal(h.slots.A.cells[0].querySelector('.mem-value').textContent,'20');assert.equal(frameButton(h).disabled,true);
    frameButton(h).onclick();h.ids['mem-machine-frame'].onclick();assert.deepEqual(h.calls,[]);
  }
});
test('explicit matched POS nulls replace old stored coordinates instead of retaining them',()=>{
  const h=harness();h.view.details=true;h.state.position_slots={A:{X:null,Y:null,Z:null}};h.update();
  assert.equal(h.slots.A.cells[0].querySelector('.mem-value').textContent,'—');assert.equal(frameButton(h).disabled,true);
});

test('UI12 POS commit eligibility is native policy, with current details and finite displayed positions still required',()=>{
 const h=harness();Object.assign(h.state,{referenced:{X:false,Y:false,Z:false},spindle:true,coolant:true,ethercat:{do:255},hardware_connected:false,controller:{runtime:'esp32-p4',ui_version:12,epoch:'one',permissions:{workspace_save:{allowed:true}}}});h.update();
 assert.equal(h.ids['mem-machine-frame'].disabled,false);h.state.controller.permissions.workspace_save.allowed=false;h.update();assert.equal(h.ids['mem-machine-frame'].disabled,true);
 h.state.controller.permissions.workspace_save.allowed=true;h.state.absolute.X=null;h.update();assert.equal(h.ids['mem-machine-frame'].disabled,true,'an unknown shown position is never a writable coordinate');
 h.state.absolute.X=400;h.view.details=false;h.update();assert.equal(h.ids['mem-machine-frame'].disabled,true);assert.equal(h.calls.length,0);
});
test('ESP POS overwrites a selected zero after a full one-second press and preserves limit slot protection', () => {
  const h = harness();
  Object.assign(h.state.controller, {runtime:'esp32-p4', ui_version:12, permissions:{workspace_save:{allowed:true}}});
  h.state.slot_zeros = {X:'A', Y:'A', Z:'A'};
  h.update();
  const store = h.slots.A.querySelector('.mem-save button');
  const event = {button:0, pointerId:1, clientX:5, clientY:5};
  const press = () => store.handlers.get('pointerdown')(event);
  const release = () => store.handlers.get('pointerup')(event);
  assert.equal(store.disabled, false);
  assert.match(store.title, /1 Sekunde.*Aktive Nullpunkte/);
  assert.match(h.ids['memory-view'].innerHTML, /1 Sekunde halten/);
  press(); h.advance(999); release();
  assert.deepEqual(h.calls, []);
  press(); h.advance(1000); release();
  assert.deepEqual(h.calls, [{action:'slot_store', slot:'A', overwrite:true, shown_position:{X:20,Y:30,Z:40}}]);

  press(); h.advance(1000);
  h.state.position_slots.A.X = 21; h.update(); release();
  assert.equal(h.calls.length, 1, 'a stale press cannot overwrite unseen values');

  h.state.slot_limits = {X:{min:{slot:'A'}}}; h.update();
  assert.equal(store.disabled, true);
  assert.match(store.title, /Grenze abwählen/);
  press(); h.advance(1000); release();
  assert.equal(h.calls.length, 1);
});
test('UI12 typed workspace failure remains in the one canonical global diagnosis instead of becoming a second POS cause',()=>{
 const h=harness();h.state.controller={runtime:'esp32-p4',ui_version:12,epoch:'one',permissions:{workspace_save:{allowed:false}}};h.state.pos_limits={error:{id:21108,params:{axis:2}},pending:true};h.state.motion_limits_ready=false;h.update();
 assert.equal(h.ids['mem-limits-note'].textContent,'');assert.equal(h.ids['mem-limits-note'].hidden,true);assert.equal(h.ids['mem-machine-frame'].disabled,true);
});
