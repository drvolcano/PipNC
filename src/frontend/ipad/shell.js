"use strict";

(() => {
  const panel = document.getElementById("panel");
  const sidebar = document.getElementById("ipad-sidebar");
  const toggle = document.getElementById("ipad-sidebar-toggle");
  const backdrop = document.getElementById("ipad-sidebar-backdrop");
  const heading = document.getElementById("ipad-page-heading");
  const subtitle = document.getElementById("ipad-page-subtitle");
  const commandbar = panel.querySelector(".ipad-commandbar");
  const readout = panel.querySelector(".readout-strip");
  const content = panel.querySelector(".ipad-page-body");
  const compact = window.matchMedia("(max-width: 800px)");
  const pages = new Map(Array.from(sidebar.querySelectorAll("[data-page]"), (button) => [
    button.dataset.page,
    [button.dataset.ipadName, button.dataset.ipadSubtitle],
  ]));
  pages.set("touch", ["Touch", "Achsen mit der Touchkugel verfahren"]);

  let sidebarWide = true;
  let sidebarCompact = false;

  function updateSidebar() {
    const visible = compact.matches ? sidebarCompact : sidebarWide;
    const overlay = compact.matches && visible;
    panel.classList.toggle("ipad-sidebar-collapsed", !compact.matches && !visible);
    panel.classList.toggle("ipad-sidebar-open", overlay);
    toggle.setAttribute("aria-expanded", String(visible));
    backdrop.hidden = !overlay;
    readout.inert = overlay;
    content.inert = overlay;
  }

  function changeSidebar(visible) {
    window.dispatchEvent(new Event("pipnc:layout-change"));
    if (compact.matches) sidebarCompact = visible;
    else sidebarWide = visible;
    updateSidebar();
    if (compact.matches && visible) sidebar.querySelector('[aria-current="page"]')?.focus();
  }

  function updateHeading() {
    const [title, description] = pages.get(panel.dataset.view) ?? pages.get(panel.dataset.defaultView);
    heading.textContent = title;
    subtitle.textContent = description;
    document.title = title + " · VolcanoNC";
    if (sidebarCompact) {
      sidebarCompact = false;
      updateSidebar();
      if (sidebar.contains(document.activeElement)) heading.focus({preventScroll:true});
    }
  }

  toggle.addEventListener("click", () => changeSidebar(toggle.getAttribute("aria-expanded") !== "true"));
  backdrop.addEventListener("click", () => {
    changeSidebar(false);
    toggle.focus();
  });
  sidebar.addEventListener("click", (event) => {
    // Re-selecting the open page does not change data-view.
    if (!sidebarCompact || !event.target.closest("[data-page]")) return;
    sidebarCompact = false;
    updateSidebar();
    heading.focus({preventScroll:true});
  });
  document.addEventListener("keydown", (event) => {
    if (event.key !== "Escape" || !sidebarCompact) return;
    event.preventDefault();
    changeSidebar(false);
    toggle.focus();
  });
  compact.addEventListener("change", () => {
    window.dispatchEvent(new Event("pipnc:layout-change"));
    const sidebarFocused = sidebar.contains(document.activeElement);
    sidebarCompact = false;
    updateSidebar();
    if (compact.matches && sidebarFocused) toggle.focus();
  });
  new MutationObserver(updateHeading).observe(panel, {attributes:true, attributeFilter:["data-view"]});
  const header = panel.querySelector(".machine-header");
  const headerResize = new ResizeObserver(() => {
    panel.style.setProperty("--ipad-header-offset", Math.ceil(header.getBoundingClientRect().height + 12) + "px");
    panel.style.setProperty("--ipad-command-offset", Math.ceil(commandbar.getBoundingClientRect().height) + "px");
  });
  headerResize.observe(header);
  headerResize.observe(commandbar);
  updateSidebar();
  updateHeading();
})();
