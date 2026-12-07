(() => {
  'use strict';
  if (document.body.dataset.interface !== 'ipad') return;

  const svgNamespace = 'http://www.w3.org/2000/svg';

  function svgElement(tag, attributes) {
    const node = document.createElementNS(svgNamespace, tag);
    for (const [name, value] of Object.entries(attributes)) node.setAttribute(name, value);
    return node;
  }

  function gradient(defs, tag, attributes, stops) {
    const node = svgElement(tag, attributes);
    for (const [offset, color] of stops) {
      node.append(svgElement('stop', {offset, 'stop-color': color}));
    }
    defs.append(node);
  }

  function head(title, description, axis = '') {
    const header = document.createElement('header');
    header.className = 'ipad-motion-head';
    const copy = document.createElement('div');
    const heading = document.createElement('h2');
    heading.textContent = title;
    const subtitle = document.createElement('p');
    subtitle.textContent = description;
    copy.append(heading, subtitle);
    header.append(copy);
    if (axis) {
      const axes = document.createElement('span');
      axes.className = 'ipad-motion-axis';
      axes.textContent = axis;
      axes.setAttribute('aria-hidden', 'true');
      header.append(axes);
    }
    return header;
  }

  function touchCard(pad, heading) {
    const card = document.createElement('article');
    card.className = 'ipad-motion-card';
    pad.before(card);
    card.append(heading, pad);
  }

  function decorateSphere(pad) {
    const svg = pad.querySelector('svg');
    const defs = svgElement('defs', {});
    gradient(defs, 'radialGradient', {id: 'ipad-sphere-fill', cx: '33%', cy: '27%', r: '73%'}, [
      ['0%', '#edf8ff'], ['27%', '#cadefc'], ['56%', '#8bb6f7'], ['81%', '#5589d8'], ['100%', '#3169bd'],
    ]);
    svg.prepend(defs);
  }

  function decorateWheel(pad) {
    const svg = pad.querySelector('svg');
    const defs = svg.querySelector('defs');
    gradient(defs, 'linearGradient', {id: 'ipad-wheel-fill', x1: 0, x2: 1, y1: 0, y2: 0}, [
      ['0%', '#5e92cd'], ['21%', '#8ab5e8'], ['46%', '#e2effd'], ['65%', '#bad4f0'], ['100%', '#5a8dc8'],
    ]);
    svg.querySelector('.z-rail').before(svgElement('rect', {
      class: 'ipad-wheel-face', x: 30, y: 44, width: 100, height: 312, rx: 21,
    }));
    for (const line of svg.querySelectorAll('#touch-ticks-Z line')) {
      line.setAttribute('x1', 42);
      line.setAttribute('x2', 118);
    }
    svg.querySelector('.label-Z').before(svgElement('path', {
      class: 'ipad-wheel-marker', d: 'M40 200H120',
    }));
  }

  function mountTouch() {
    // The native Touch module owns both surfaces, their pointer capture and all movement.
    const xy = document.getElementById('touch-xy');
    const z = document.getElementById('touch-z');
    const toolbar = document.querySelector('#touch-view .touch-toolbar');
    if (!xy || !z || !toolbar) return;
    touchCard(xy, head('XY-Kugel', 'Ebene verfahren', 'X / Y'));
    touchCard(z, head('Z-Handrad', 'Höhe verfahren', 'Z'));
    decorateSphere(xy);
    decorateWheel(z);

    const checkbox = document.getElementById('touch-parallel-xy');
    const parallel = toolbar.querySelector('.touch-xy-option');
    parallel.innerHTML = '<span class="ipad-motion-option"><strong>XY gleichzeitig</strong><small>Beide Achsen mit einer Geste</small></span>';
    parallel.append(checkbox);

    const factor = document.createElement('div');
    factor.className = 'ipad-motion-factor';
    factor.innerHTML = '<span class="ipad-motion-option"><strong>Faktor</strong><small>Empfindlichkeit</small></span><div class="ipad-motion-segmented" role="group" aria-label="Touch-Faktor"></div>';
    const group = factor.querySelector('[role="group"]');
    const value = document.getElementById('touch-gain-value');
    const presets = [1, 5, 10, 20].map(number => {
      const button = document.createElement('button');
      button.type = 'button';
      button.textContent = '×' + number;
      button.setAttribute('aria-label', 'Faktor ' + number);
      button.addEventListener('click', () => window.PipNcTouch.setGain(number));
      group.append(button);
      return button;
    });
    function updatePresets() {
      for (const button of presets) {
        button.setAttribute('aria-pressed', String(button.textContent === value.textContent));
      }
    }
    updatePresets();
    new MutationObserver(updatePresets).observe(value, {childList: true, characterData: true, subtree: true});
    toolbar.prepend(factor);

    const limits = document.getElementById('touch-axis-speed-limits');
    toolbar.after(limits);
    const hint = document.createElement('p');
    hint.className = 'ipad-motion-hint';
    hint.textContent = 'Zum Verfahren wischen. Den Faktor auch per Mausrad oder Zwei-Finger-Drehung einstellen.';
    limits.before(hint);
  }

  function mountManual() {
    const page = document.getElementById('manual-view');
    if (!page) return;
    const table = page.querySelector('.axes-section');
    const drive = page.querySelector('.drive-section');
    const actions = page.querySelector('.actions-section');
    table.querySelector('.card-head').replaceWith(head('Maschinentisch', 'Draufsicht · Maschinenkoordinaten', 'X / Y'));
    drive.querySelector('.card-head').replaceWith(head('Achsen fahren', 'Distanz tippen oder Richtung gedrückt halten'));
    drive.append(table.querySelector('.mobile-drive'));
    for (const [button, label] of [['endless', 'Endlos'], ['distance', 'Distanz']]) {
      const control = drive.querySelector('[data-drive-mode="' + button + '"]');
      control.textContent = label;
      control.nextElementSibling.hidden = true;
    }

    const svg = document.getElementById('machine-graphic');
    svg.setAttribute('aria-label', 'Maschinendraufsicht mit Werkzeugposition, Werkstücknullpunkt und Referenzschaltern');
    const legend = document.createElement('p');
    legend.className = 'ipad-table-legend';
    legend.innerHTML = '<span>Werkzeug</span><span>Werkstücknullpunkt</span>';
    table.append(legend);

    actions.setAttribute('aria-label', 'Maschinenaktionen');
    actions.querySelector('.card-head').hidden = true;
    for (const id of ['park', 'probe', 'spindle', 'coolant']) {
      const control = document.getElementById(id);
      // The visible label is a real part of its button's target.
      actions.querySelector('.action-grid').append(control.parentElement);
      const caption = control.nextElementSibling;
      const title = document.createElement('span');
      title.textContent = caption.textContent;
      caption.remove();
      control.append(title);
    }
  }

  mountManual();
  mountTouch();
})();
