"use strict";

// The iPad arranges the existing production instruments. The page modules
// keep their original elements, command handlers and permission checks.
(() => {
  if (document.body.dataset.interface !== "ipad") return;

  const item = (tag, className, label) => {
    const node = document.createElement(tag);
    if (className) node.className = className;
    if (label) node.textContent = label;
    if (tag === "button") node.type = "button";
    return node;
  };
  const id = name => document.getElementById(name);

  function card(title, className = "") {
    const section = item("section", "ipad-content-card " + className);
    section.append(item("h2", "ipad-content-heading", title));
    return section;
  }

  function positions() {
    const view = id("memory-view");
    const table = id("mem-table");
    if (!table) return;
    const slotList = card("Gespeicherte Positionen", "ipad-slot-list");
    const detail = card("Position A", "ipad-slot-detail");
    const limits = card("Maschinengrenzen", "ipad-position-limits");
    const grid = item("div", "ipad-position-grid");
    const slotRows = [...table.querySelectorAll("[data-mem-slot]")];

    for (const row of table.querySelectorAll(".mem-machine")) limits.append(row);
    const heading = detail.firstElementChild;
    const titles = item("div", "ipad-position-axis-guide");
    titles.setAttribute("aria-hidden", "true");
    for (const axis of ["X", "Y", "Z"]) titles.append(item("span", "", axis));
    detail.append(titles, table);

    const selectors = slotRows.map(row => {
      const slot = row.dataset.memSlot;
      const button = item("button", "ipad-slot-picker");
      const summary = item("span", "ipad-slot-summary");
      button.append(item("strong", "ipad-slot-letter", slot), summary);
      button.setAttribute("aria-label", "Position " + slot + " anzeigen");
      button.setAttribute("aria-controls", table.id);
      slotList.append(button);
      const frame = row.querySelector(".mem-frame");
      frame.textContent = "XYZ-Nullpunkt";
      const save = row.querySelector(".mem-save button");
      save.append(item("span", "", "Speichern"));
      return {row, slot, button, summary};
    });

    function select(chosen) {
      for (const entry of selectors) {
        const active = entry === chosen;
        entry.row.hidden = !active;
        entry.button.setAttribute("aria-pressed", String(active));
      }
      heading.textContent = "Position " + chosen.slot;
    }

    function updateSummaries() {
      for (const {row, summary} of selectors) {
        const coordinates = [...row.querySelectorAll(".mem-value")].map(node => node.textContent.trim());
        const value = coordinates.every(number => number === "—") ? "Leer" : coordinates.join(" / ");
        if (summary.textContent !== value) summary.textContent = value;
      }
    }

    for (const entry of selectors) entry.button.onclick = () => select(entry);
    if (selectors.length) select(selectors[0]);
    updateSummaries();
    new MutationObserver(updateSummaries).observe(table, {childList: true, characterData: true, subtree: true});

    const guard = view.querySelector(".mem-guard");
    if (guard) limits.append(guard);
    for (const message of [id("mem-z-blocked"), id("mem-limits-note")]) {
      if (message) limits.append(message);
    }
    const units = id("mem-instruction");
    if (units) limits.append(units);
    const help = view.querySelector("p.mem-note:not([id])");
    if (help) detail.append(help);
    grid.append(slotList, detail);
    view.prepend(grid);
    view.append(limits);
  }

  function generator() {
    const form = id("cycle-form");
    if (!form) return;
    const contour = form.querySelector(".cycle-contour");
    const actions = form.querySelector(".cycle-actions");
    const preview = card("Kontur", "ipad-generator-preview");
    const fields = item("div", "ipad-generator-fields");
    for (const group of [...form.children].filter(child => child.matches("section"))) fields.append(group);
    contour.querySelector("figcaption").classList.add("sr-only");
    preview.append(contour, actions);
    form.append(fields, preview);
  }

  function gcode() {
    const view = id("gcode-view");
    const editor = view?.querySelector(".gcode-layout > section");
    if (!editor) return;
    const fileLabel = id("gcode-document-label");
    editor.querySelector(".card-head").append(fileLabel);
    view.querySelector(".program-page-heading")?.remove();
    const cardLink = item("a", "ipad-card-link", "SD-Karte");
    cardLink.href = "#files";
    editor.querySelector(".gcode-file-tools").append(cardLink);

    const preview = id("gcode-preview");
    const previewCard = preview.closest("section");
    previewCard.querySelector(".card-head").append(previewCard.querySelector(".program-preview-tools"));
    const switcher = item("div", "ipad-page-segmented");
    switcher.setAttribute("role", "group");
    switcher.setAttribute("aria-label", "Ansicht der Werkzeugbahn");
    const projections = ["xy", "xz", "yz"].map((plane, index) => {
      const viewBox = id("gcode-preview-" + plane);
      const figure = viewBox.closest("figure");
      figure.id = "ipad-plane-" + plane;
      const button = item("button", "", ["X / Y", "X / Z", "Y / Z"][index]);
      button.setAttribute("aria-controls", figure.id);
      switcher.append(button);
      return {figure, button};
    });
    function select(selected) {
      for (const {figure, button} of projections) {
        const active = button === selected;
        figure.hidden = !active;
        button.setAttribute("aria-pressed", String(active));
      }
    }
    for (const {button} of projections) button.onclick = () => select(button);
    select(projections[0].button);
    preview.before(switcher);
    id("program-run").prepend(item("h2", "ipad-content-heading", "Programmlauf"));
  }

  function files() {
    const view = id("files-view");
    const content = view?.querySelector(".gcode-sd-content");
    if (!content) return;
    const listing = card("SD-Dateien", "ipad-sd-list");
    const detail = card("Datei auf SD", "ipad-sd-detail");
    listing.append(content.querySelector(".gcode-sd-list"));
    detail.append(...content.children);
    content.append(listing, detail);
  }

  function settings() {
    const axes = id("settings-fields");
    const heading = id("settings-detail-title");
    if (!axes || !heading) return;
    const switcher = item("div", "ipad-page-segmented ipad-parameter-axes");
    switcher.setAttribute("role", "group");
    switcher.setAttribute("aria-label", "Achse für Maschinenparameter");
    const buttons = ["X", "Y", "Z"].map(axis => {
      const button = item("button", "", axis);
      switcher.append(button);
      return button;
    });
    function select(axis) {
      axes.dataset.ipadParameterAxis = axis;
      for (const button of buttons) button.setAttribute("aria-pressed", String(button.textContent === axis));
    }
    for (const button of buttons) button.onclick = () => select(button.textContent);
    select("X");
    heading.after(switcher);
  }

  function core() {
    const view = id("core-view");
    const overview = view?.querySelector(".core-overview");
    if (!overview) return;
    const messages = view.querySelector(".core-messages");
    messages.querySelector("h2").textContent = "Freigabekette";
    const cycle = overview.querySelector(".core-readouts");
    const metrics = item("section", "ipad-core-metrics");
    metrics.setAttribute("aria-label", "Reglermodus und Zyklus");
    const [mode, period, , overruns] = cycle.children;
    metrics.append(mode, period, overruns);
    view.firstElementChild.prepend(metrics);
    const timings = overview.firstElementChild;
    const secondary = item("div", "ipad-core-overview");
    messages.before(secondary);
    secondary.append(messages, timings);
  }

  function ethercat() {
    const view = id("ethercat-diagnostics");
    const columns = view?.querySelector(".cat-columns");
    if (!columns) return;
    const topology = card("Bustopologie", "ipad-ethercat-topology");
    const terminalList = item("div", "ipad-ethercat-list");
    terminalList.setAttribute("role", "group");
    terminalList.setAttribute("aria-label", "EtherCAT-Teilnehmer");
    topology.append(terminalList);
    const categories = view.querySelector(".cat-categories");
    categories.before(topology);
    view.after(item("p", "ipad-ethercat-waiting", "Warte auf EtherCAT-Daten."));
    const phases = view.querySelector(".cat-phase-timing");
    const phaseDetails = item("details", "ipad-cat-timings");
    phaseDetails.append(item("summary", "", "EtherCAT-Phasen · Master"));
    phases.before(phaseDetails);
    phaseDetails.append(phases);

    let selected = 0;
    function populate() {
      const terminals = [...columns.children];
      selected = Math.min(selected, Math.max(0, terminals.length - 1));
      const buttons = terminals.map((terminal, index) => {
        terminal.id = "ipad-cat-terminal-" + index;
        const button = item("button", "ipad-ethercat-terminal");
        const model = terminal.querySelector("h3").textContent;
        const position = terminal.querySelector(".cat-position").textContent;
        const functionName = terminal.querySelector(".cat-role").textContent;
        button.append(item("strong", "", model), item("small", "", position + " · " + functionName));
        button.setAttribute("aria-controls", terminal.id);
        button.onclick = () => { selected = index; update(); };
        return button;
      });
      function update() {
        for (const [index, terminal] of terminals.entries()) {
          terminal.hidden = index !== selected;
          buttons[index].setAttribute("aria-pressed", String(index === selected));
        }
      }
      terminalList.replaceChildren(...buttons);
      update();
    }
    populate();
    new MutationObserver(populate).observe(columns, {childList: true});
  }

  function mount() {
    positions();
    generator();
    gcode();
    files();
    settings();
    core();
    ethercat();
  }

  if (document.readyState === "complete") mount();
  else window.addEventListener("load", mount, {once: true});
})();
