"use strict";
window.PipNcMemory = (() => {
  const axes = ['X', 'Y', 'Z'];
  const letters = [...'ABCDEF'];
  const el = id => document.getElementById(id);
  const HOLD_MS = 1000;
  const ranges = [{side:'max', label:'+', name:'Maschinenmaximum', index:1},
    {side:'min', label:'−', name:'Maschinenminimum', index:0}];
  const valueMarkup = '<span class="mem-value">—</span>';
  const zeroMarkup = '<svg class="mem-zero-marker" viewBox="0 0 16 16" aria-hidden="true" hidden><use href="#i-zero"/></svg>';
  let send, numberText, state, context = {}, rows = [], rangeRows = [], hold = null, selection = null;
  let detailDisplay = null;
  let frameGeneration = 0, frameGuardKey = '';
  const current = slot => state?.position_slots?.[slot];
  const samePoint = (a, b) => a && b && axes.every(axis => a[axis] === b[axis]);
  const completePoint = point => point && axes.every(axis => Number.isFinite(point[axis]));

  function bindFrameAction(button, action, data) {
    let intent = null;
    const capture = event => {
      if (!button.disabled) intent = {generation: frameGeneration, data: JSON.stringify(data()), pointer: event.pointerId};
    };
    button.addEventListener('pointerdown', event => {
      if (event.button === 0 && event.isPrimary !== false) capture(event);
    });
    button.addEventListener('keydown', event => {
      if ([' ', 'Enter'].includes(event.key) && !event.repeat) capture(event);
    });
    for (const type of ['pointercancel', 'blur']) button.addEventListener(type, () => { intent = {generation: -1}; });
    button.onclick = (event = {detail: 0}) => {
      const pressed = intent;intent = null;
      if (button.disabled || (event.detail > 0 && !pressed)) return;
      const fields = data();
      if (pressed && (pressed.generation !== frameGeneration || pressed.data !== JSON.stringify(fields)
          || (event.pointerId !== undefined && pressed.pointer !== undefined && event.pointerId !== pressed.pointer))) return;
      send(action, fields);
    };
  }

  function cancelHold() {
    const old = hold;
    if (!old) return;
    hold = null;
    cancelAnimationFrame(old.frame);
    old.row.store.style.removeProperty('--store-progress');
    old.row.store.classList.remove('mem-holding');
    if (old.pointer !== undefined && old.row.store.hasPointerCapture(old.pointer)) {
      old.row.store.releasePointerCapture(old.pointer);
    }
  }

  function canHold(row) {
    return hold && hold.row === row && !row.store.disabled
      && samePoint(hold.point, current(row.slot)) && hold.epoch === state?.controller?.epoch;
  }

  function startHold(row, input) {
    if (hold || row.store.disabled || !current(row.slot)) return false;
    hold = {row, point: current(row.slot), epoch: state?.controller?.epoch, start: performance.now(), ...input};
    row.store.classList.add('mem-holding');
    function frame(now) {
      if (!canHold(row)) { cancelHold(); return; }
      const progress = Math.max(0, Math.min(1, (now - hold.start) / HOLD_MS));
      row.store.style.setProperty('--store-progress', progress * 100 + '%');
      if (progress < 1) hold.frame = requestAnimationFrame(frame);
    }
    hold.frame = requestAnimationFrame(frame);
    return true;
  }

  function finishHold(row) {
    const old = hold;
    const confirmed = canHold(row) && performance.now() - old.start >= HOLD_MS;
    cancelHold();
    if (confirmed) send('slot_store', {slot: row.slot, overwrite: true, shown_position: old.point});
  }

  function inside(button, event) {
    const {left, top, right, bottom} = button.getBoundingClientRect();
    return event.clientX >= left && event.clientX <= right && event.clientY >= top && event.clientY <= bottom;
  }

  function bindStore(row) {
    const button = row.store;
    button.onclick = () => {
      if (!button.disabled && !current(row.slot)) send('slot_store', {slot: row.slot});
    };
    button.addEventListener('pointerdown', event => {
      if (event.button !== 0 || event.isPrimary === false || !startHold(row, {pointer: event.pointerId})) return;
      button.setPointerCapture(event.pointerId);
    });
    button.addEventListener('contextmenu', event => {
      if (hold?.row === row) event.preventDefault();
    });
    button.addEventListener('pointermove', event => {
      if (hold?.row === row && hold.pointer === event.pointerId && !inside(button, event)) cancelHold();
    });
    button.addEventListener('pointerup', event => {
      if (hold?.row !== row || hold.pointer !== event.pointerId) return;
      if (inside(button, event)) finishHold(row); else cancelHold();
    });
    for (const type of ['pointercancel', 'lostpointercapture', 'blur']) {
      button.addEventListener(type, event => {
        if (hold?.row === row && (type === 'blur' || event.pointerId === hold.pointer)) cancelHold();
      });
    }
    button.addEventListener('keydown', event => {
      if (![' ', 'Enter'].includes(event.key) || !current(row.slot)) return;
      event.preventDefault();
      if (!event.repeat) startHold(row, {key: event.key});
    });
    button.addEventListener('keyup', event => {
      if (hold?.row !== row || hold.key !== event.key) return;
      event.preventDefault();
      finishHold(row);
    });
  }

  function axisGrid(contents) {
    return `<div class="coordinates mem-axes">${axes.map(axis =>
      `<div class="mem-axis" data-mem-axis="${axis}">${contents}</div>`).join('')}</div>`;
  }

  function setValue(cell, position) {
    if (cell.position === position) return;
    numberText(cell.value, position);
    cell.position = position;
  }

  function bindPick(cell, slot) {
    const axis = cell.dataset.memAxis, button = cell.querySelector('.mem-pick');
    button.onclick = () => {
      selection = selection?.slot === slot && selection.axis === axis ? null : {slot, axis};
      render();
    };
    return {axis, button, value: cell.querySelector('.mem-value'), position: null};
  }

  function renderMachineRows(limits, zeros, idle, writable) {
    for (const {side, index, cells, actions, reset, machineZero} of rangeRows) {
      const selectedAxis = selection?.slot === side ? selection.axis : null;
      for (const cell of cells) {
        const {axis, button, zero, flag} = cell;
        const position = detailDisplay?.machine_limits?.[axis]?.[index] ?? null;
        setValue(cell, position);
        const machineCoordinates = state?.work_offset?.[axis] === 0 && !zeros[axis];
        const isZero = machineCoordinates && (side === 'min' || position === 0);
        zero.toggleAttribute('hidden', !isZero);
        flag.hidden = position === null || !!limits[axis]?.[side];
        button.disabled = context.details===false || position === null;
        button.setAttribute('aria-pressed', String(axis === selectedAxis && !button.disabled));
        button.setAttribute('aria-label', [
          axis, cell.value.getAttribute('aria-label') ?? 'unbekannt', isZero && (side === 'min' ? 'Maschinenkoordinaten aktiv' : 'Nullpunkt'),
          !flag.hidden && reset.textContent,
        ].filter(Boolean).join(' · '));
      }
      const atDefault = selectedAxis && !limits[selectedAxis]?.[side];
      actions.hidden = !selectedAxis;
      reset.disabled = !selectedAxis || !idle || atDefault;
      reset.classList.toggle('selected', !!atDefault);
      reset.setAttribute('aria-pressed', String(!!atDefault));
      if (selectedAxis) {
        actions.querySelector('strong').textContent = selectedAxis;
        reset.setAttribute('aria-label', `Maschinengrenze ${selectedAxis} als ${reset.textContent} verwenden`);
      }
      if (machineZero) {
        const knownPosition = context.fresh && Number.isFinite(state?.absolute?.[selectedAxis]);
        const machineCoordinates = selectedAxis && !zeros[selectedAxis] && state?.work_offset?.[selectedAxis] === 0;
        machineZero.disabled = !selectedAxis || !writable || !knownPosition || (!window.PipNcPermissions?.native(state)&&!state?.capabilities?.axes?.includes(selectedAxis));
        machineZero.classList.toggle('selected', !!machineCoordinates);
        machineZero.setAttribute('aria-pressed', String(!!machineCoordinates));
        if (selectedAxis) {
          const label = `Maschinenkoordinaten ${selectedAxis} verwenden · Werkstückversatz löschen`;
          machineZero.setAttribute('aria-label', label);
          machineZero.title = label;
        }
      }
    }
  }

  function render() {
    const positions = detailDisplay?.position_slots ?? {};
    const limits = state?.slot_limits ?? {};
    const zeros = state?.slot_zeros ?? {};
    const referenced = axes.every(axis => state?.referenced?.[axis]);
    const native=window.PipNcPermissions?.native(state)===true;
    const idle = context.details!==false && context.page === 'memory' && context.idle && (!native||window.PipNcPermissions.allowed(state,'workspace_save'));
    const writable = idle && (native||referenced);
    const rawOutputs=state?.ethercat?.do,actuatorsOff=state?.controller?.runtime==='esp32-p4'
      ?Number.isInteger(rawOutputs)&&rawOutputs>=0&&rawOutputs<=255&&(rawOutputs&0xfe)===0:rawOutputs===0;
    const allWritable = writable && context.fresh && completePoint(state?.absolute)
      && (native||(!state?.spindle && !state?.coolant
      && (state?.controller?.id !== 'ethercat' || actuatorsOff)
      && axes.every(axis => state?.capabilities?.axes?.includes(axis))));
    const machineFrame = el('mem-machine-frame');
    const machineCoordinates = axes.every(axis => state?.work_offset?.[axis] === 0 && !zeros[axis]);
    machineFrame.disabled = !allWritable;
    machineFrame.classList.toggle('selected', machineCoordinates);
    machineFrame.setAttribute('aria-pressed', String(machineCoordinates));
    const supportsLimits = state?.capabilities?.slot_limits !== false;
    const supportsGuard = state?.capabilities?.slot_z_guard !== false;
    const guard = el('mem-z-guard');
    guard.checked = detailDisplay?.slot_guard_z !== false;
    guard.disabled = !idle || !supportsGuard;
    guard.parentElement.hidden = !supportsGuard;
    el('mem-z-blocked').hidden = !state?.slot_z_blocked;
    const nativeLimits=detailDisplay?.pos_limits;
    const limitsNote = el('mem-limits-note');
    limitsNote.textContent = native ? '' : nativeLimits?.error
      ? `Fahrgrenzen nicht übernommen: ${nativeLimits.error}`
      : nativeLimits?.pending || state?.motion_limits_ready===false
        ? 'Fahrgrenzen gespeichert · Bestätigung steht aus.'
        : '';
    limitsNote.hidden = !limitsNote.textContent;
    const instruction = el('mem-instruction');
    const text = referenced ? 'Maschinenkoordinaten · mm' : '';
    if (instruction.textContent !== text) instruction.textContent = text;
    instruction.hidden = !text;

    for (const row of rows) {
      const point = positions[row.slot];
      const activeFrame = axes.every(axis => zeros[axis] === row.slot);
      row.frame.disabled = !allWritable || !completePoint(point);
      row.frame.classList.toggle('selected', activeFrame);
      row.frame.setAttribute('aria-pressed', String(activeFrame));
      for (const cell of row.cells) {
        const {axis, value, button, zero, min, max} = cell;
        setValue(cell, point?.[axis] ?? null);
        const selected = selection?.slot === row.slot && selection.axis === axis;
        const isZero = zeros[axis] === row.slot;
        zero.toggleAttribute('hidden', !isZero);
        min.hidden = limits[axis]?.min?.slot !== row.slot;
        max.hidden = limits[axis]?.max?.slot !== row.slot;
        const active = [
          isZero && 'Nullpunkt',
          !min.hidden && 'Min',
          !max.hidden && 'Max',
        ].filter(Boolean);
        button.disabled = context.details===false || !point;
        button.setAttribute('aria-pressed', String(selected));
        button.setAttribute('aria-label', [axis, value.getAttribute('aria-label'), ...active].filter(Boolean).join(' · '));
      }
      const axis = selection?.slot === row.slot ? selection.axis : null;
      row.actions.hidden = !axis || !point;
      if (axis) {
        row.actions.querySelector('strong').textContent = axis;
        for (const button of row.actions.querySelectorAll('button')) {
          const action = button.dataset.memAction;
          const active = action === 'zero' ? zeros[axis] === row.slot : limits[axis]?.[action]?.slot === row.slot;
          button.classList.toggle('selected', active);
          button.setAttribute('aria-pressed', String(active));
          button.hidden = axis === 'Z' && action === 'max';
          button.disabled = !idle || (action === 'zero' ? !writable || !native&&!state?.capabilities?.axes?.includes(axis) : !active && (!native&&!referenced || !supportsLimits));
          if (action === 'zero') {
            button.title = active ? `${axis}-Werkstücknullpunkt lösen` : `${axis}-Werkstücknullpunkt setzen`;
            button.setAttribute('aria-label', button.title);
          }
        }
      }
      const bound = axes.some(axis => ['min', 'max'].some(side => limits[axis]?.[side]?.slot === row.slot));
      const usedAsZero = axes.some(axis => zeros[axis] === row.slot);
      const lockedZero = usedAsZero && !native;
      row.store.disabled = !writable || bound || lockedZero;
      const label = `Slot ${row.slot} ${bound ? 'als Grenze aktiv' : lockedZero ? 'als Nullpunkt aktiv'
        : point ? 'zum Überschreiben halten' : 'speichern'}`;
      row.store.setAttribute('aria-label', label);
      row.store.title = bound ? 'Vor dem Überschreiben die Grenze abwählen.'
        : lockedZero ? 'Vor dem Überschreiben den Nullpunkt lösen.'
        : usedAsZero ? '1 Sekunde halten, dann loslassen. Aktive Nullpunkte werden aktualisiert.'
        : point ? '1 Sekunde halten, dann loslassen.' : label;
    }
    renderMachineRows(limits, zeros, idle, writable);
    if (hold && !canHold(hold.row)) cancelHold();
  }

  function init({command, formatPosition}) {
    send = command;
    numberText = formatPosition;
    el('memory-view').innerHTML = `
      <div class="card-head"><h2>Positionen</h2></div>
      <p id="mem-instruction" role="status"></p>
      <div id="mem-table" aria-label="Gespeicherte Positionen">
        ${ranges.map(({side,label,name}) => `<div class="mem-row mem-machine" id="mem-machine-${side}" role="group" aria-label="${name}">
          ${side === 'min' ? '<button type="button" class="mem-slot mem-frame" id="mem-machine-frame" aria-label="Maschinenkoordinaten für X, Y und Z verwenden · alle Werkstückversätze löschen" title="Alle Werkstückversätze löschen" aria-pressed="false" disabled>−</button>' : `<strong class="mem-slot" title="${name}" aria-hidden="true">${label}</strong>`}
          ${axisGrid(`<button type="button" class="mem-pick" aria-pressed="false" disabled>
            ${zeroMarkup}${valueMarkup}<small class="mem-flags" aria-hidden="true"><span class="mem-${side}" hidden>${side === 'max' ? 'Max' : 'Min'}</span></small>
          </button>`)}
          <div class="mem-actions" role="group" aria-label="${side === 'min' ? 'Maschinengrenze und Maschinenkoordinaten wählen' : 'Maschinengrenze wählen'}" hidden>
            <strong aria-hidden="true"></strong>
            <button type="button" disabled>${side === 'max' ? 'Max' : 'Min'}</button>
            ${side === 'min' ? '<button type="button" id="mem-machine-zero" disabled>Zero</button>' : ''}
          </div>
        </div>`).join('')}
        ${letters.map(slot => `<div class="mem-row" role="group" aria-label="Slot ${slot}" data-mem-slot="${slot}">
          <button type="button" class="mem-slot mem-frame" aria-label="Slot ${slot} als Werkstücknullpunkt für X, Y und Z verwenden" title="Slot ${slot} als Nullpunkt für alle Achsen verwenden" aria-pressed="false" disabled>${slot}</button>
          ${axisGrid(`<button type="button" class="mem-pick" aria-pressed="false" disabled>
            ${zeroMarkup}${valueMarkup}
            <small class="mem-flags" aria-hidden="true"><span class="mem-max" hidden>Max</span><span class="mem-min" hidden>Min</span></small>
          </button>`)}
          <div class="mem-save"><button type="button" disabled>
            <svg class="icon" viewBox="0 0 24 24" aria-hidden="true"><path d="M4 3h13l3 3v15H4zM8 3v6h8V3M8 21v-7h8v7"/></svg>
          </button></div>
          <div class="mem-actions" role="group" aria-label="Nullpunkt und Grenzen" hidden>
            <strong aria-hidden="true"></strong>
            <button type="button" data-mem-action="zero">Zero</button>
            <button type="button" data-mem-action="min">Min</button>
            <button type="button" data-mem-action="max">Max</button>
          </div>
        </div>`).join('')}
      </div>
      <label class="mem-guard"><input id="mem-z-guard" type="checkbox"> Z senken nur innerhalb der XY-Grenzen</label>
      <p id="mem-z-blocked" class="mem-note" hidden>Z− gesperrt · außerhalb des XY-Safespace.</p>
      <p id="mem-limits-note" class="mem-note" hidden></p>
      <p class="mem-note">Zum Überschreiben Diskette 1 Sekunde halten und loslassen.</p>`;
    rows = [...el('mem-table').querySelectorAll('[data-mem-slot]')].map(node => {
      const slot = node.dataset.memSlot;
      const store = node.querySelector('.mem-save button');
      const frame = node.querySelector('.mem-frame');
      bindFrameAction(frame, 'slot_zero_all', () => ({slot, shown_position: Object.fromEntries(axes.map(axis => [axis, current(slot)?.[axis]]))}));
      const actions = node.querySelector('.mem-actions');
      const cells = [...node.querySelectorAll('[data-mem-axis]')].map(cell => ({
        ...bindPick(cell, slot), zero: cell.querySelector('.mem-zero-marker'),
        min: cell.querySelector('.mem-min'), max: cell.querySelector('.mem-max'),
      }));
      for (const button of actions.querySelectorAll('button')) {
        button.onclick = () => {
          if (button.disabled || selection?.slot !== slot) return;
          const axis = selection.axis, action = button.dataset.memAction;
          const data = {slot, axis, shown_target: current(slot)?.[axis]};
          if (action === 'zero') send('slot_zero', {...data, enabled: state.slot_zeros?.[axis] !== slot});
          else send('slot_limit', {...data, side: action, enabled: state.slot_limits?.[axis]?.[action]?.slot !== slot});
        };
      }
      const row = {slot, store, frame, cells, actions};
      bindStore(row);
      return row;
    });
    rangeRows = ranges.map(({side,index}) => {
      const node = el(`mem-machine-${side}`);
      const actions = node.querySelector('.mem-actions'), reset = actions.querySelector('button');
      reset.onclick = () => {
        if (reset.disabled || selection?.slot !== side) return;
        const {axis} = selection;
        const slot = state.slot_limits?.[axis]?.[side]?.slot;
        if (slot) send('slot_limit', {slot, axis, side, enabled:false});
      };
      const machineZero = side === 'min' ? el('mem-machine-zero') : null;
      if (machineZero) machineZero.onclick = () => {
        if (!machineZero.disabled && selection?.slot === 'min') send('clear_offset', {axis: selection.axis});
      };
      const cells = [...node.querySelectorAll('[data-mem-axis]')].map(cell => ({
        ...bindPick(cell, side), zero: cell.querySelector('.mem-zero-marker'),
        flag: cell.querySelector('.mem-flags span'),
      }));
      return {side,index,cells,actions,reset,machineZero};
    });
    el('mem-z-guard').addEventListener('click', event => {
      const enabled = event.target.checked;
      event.preventDefault();
      if (!event.target.disabled) send('slot_z_guard', {enabled});
    });
    bindFrameAction(el('mem-machine-frame'), 'clear_offsets', () => ({}));
    window.addEventListener('blur', () => {cancelHold();frameGeneration++;});
    el('memory-view').addEventListener('keydown', event => {
      if (event.key === 'Escape') { cancelHold();frameGeneration++;selection = null;render(); }
    });
    render();
  }

  return {init, update(next, view) {
    if (!rows.length) return;
    if (state?.controller?.epoch !== next?.controller?.epoch) selection = null;
    state = next;
    context = view;
    /* Keep only decorative detail values. Authority, actual pose and REF are
     * always read from the current base frame above, never from this cache. */
    if(view.details!==false&&next)detailDisplay={position_slots:next.position_slots,
      machine_limits:next.machine_limits,slot_guard_z:next.slot_guard_z,pos_limits:next.pos_limits};
    const key = JSON.stringify([state?.controller?.epoch, context.page, context.idle, context.fresh,
      context.details, state?.spindle, state?.coolant, state?.ethercat?.do,
      axes.map(axis => !!state?.referenced?.[axis]), axes.map(axis => !!state?.capabilities?.axes?.includes(axis))]);
    if (key !== frameGuardKey) {frameGuardKey = key;frameGeneration++;}
    render();
  }};
})();
