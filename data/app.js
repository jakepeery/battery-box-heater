// Switches between pages, keeps the status fresh, and shows alerts on every page.
"use strict";

const app = {
  status: null,
  current: null,
  failures: 0,
  asked: 0,
  shown: 0,
  waits: [],  // how long the last 50 status requests took, in ms
  lost: 0,
  lastGood: 0,

  async refresh() {
    const number = ++this.asked;
    const started = performance.now();
    try {
      const s = await request("GET", "/api/status", undefined, "json", 4000);
      if (number < this.shown) return;  // a newer answer overtook this one
      this.shown = number;
      this.waits = [...this.waits.slice(-49), performance.now() - started];
      this.status = s;
      this.failures = 0;
      this.lastGood = Date.now();
      document.body.classList.remove("stale");
      if (this.current && this.current.live) this.current.live(s);
    } catch (e) {
      this.lost++;
      // A first-time setup or factory reset happened: go to the setup page.
      if (!e.offline && /password first/.test(e.message)) location.reload();
      this.failures++;
      document.body.classList.toggle("stale", this.failures > 1);
    }
    this.notices();
  },

  notices() {
    const s = this.status;
    const list = [];
    const bar = [];  // for things that come and go, so the page doesn't jump
    if (this.failures > 1) {
      bar.push(h("div", { class: "banner urgent" }, icon("urgent"), h("div", { class: "grow" },
        h("strong", {}, "Can't reach the controller"),
        h("div", {}, this.lastGood ? "The readings below are old. Trying again..." : "Trying again..."))));
    }
    if (s) {
      const tests = s.outputs.filter((o) => o.testing);
      if (s.updating) bar.push(h("div", { class: "banner warn" }, icon("warning"), h("strong", {}, "Updating. Everything is off.")));
      if (tests.length) {
        bar.push(h("div", { class: "banner warn" }, icon("play"), h("div", { class: "grow" }, h("strong", {}, "Test running: "),
          tests.map((o) => `${OUTPUTS[o.name]} (${duration(o.secondsLeft)})`).join(", ")),
        h("button", { class: "small", onclick: (e) => doing(e.currentTarget, async () => { await stopTests(); await this.refresh(); }, "All tests stopped") }, "Stop")));
      }
      if (s.probes.emptyPlaces === 14 && this.current !== pages.probes) {
        list.push(h("div", { class: "banner" }, icon("probe"), h("div", { class: "grow" }, "No probes are assigned yet, so nothing can heat."),
          h("a", { class: "button", href: "#probes" }, "Assign probes")));
      }
      const rank = (a) => (a.active ? 0 : 2) + (a.urgent ? 0 : 1);
      // Alerts still going on are left alone: clearing one of those is a choice to make one at a time.
      const over = s.alerts.filter((a) => !a.active);
      if (over.length > 1) {
        list.push(h("div", { class: "row spread" }, h("span", { class: "dim small" }, `${over.length} alerts are over`),
          h("button", { class: "small", onclick: (e) => doing(e.currentTarget, async () => {
            for (const a of over) await post(`/api/alerts/${a.id}/clear`);
            await this.refresh();
          }, "Cleared") }, "Clear all")));
      }
      list.push(...[...s.alerts].sort((a, b) => rank(a) - rank(b)).map((a) => this.alert(a)));
    }
    show($("notices"), list);
    show($("bar"), bar);
    // Other things at the bottom of the screen move up by this much.
    document.body.style.setProperty("--bar", bar.length ? `${$("bar").offsetHeight + 12}px` : "0px");
  },

  alert(a) {
    const act = (what) => (e) => doing(e.currentTarget, async () => {
      await post(`/api/alerts/${a.id}/${what}`);
      await this.refresh();
    });
    const state = [a.active ? null : "Over now", a.silenced ? "Silenced" : null, a.since ? `Since ${clock(a.since)}` : null].filter(Boolean).join(" · ");
    return h("div", { class: `banner ${a.active ? (a.urgent ? "urgent" : "warn") : ""}`, id: `alert-${a.id}` },
      icon(a.urgent ? "urgent" : "warning"),
      h("div", { class: "grow" }, h("strong", {}, a.text), state ? h("div", { class: "dim small" }, state) : null),
      h("div", { class: "row" },
        a.active && !a.silenced ? h("button", { class: "small", onclick: act("silence") }, "Silence") : null,
        h("button", { class: "small", onclick: act("clear") }, "Clear")));
  },

  nav() {
    const order = ["home", "temps", "power", "test", "settings", "probes", "events", "system"];
    const nav = $("nav");
    nav.append(h("div", { class: "brand" }, "Battery heater"),
      ...order.map((id) => h("a", { href: `#${id}`, class: pages[id].extra || id === "settings" ? "extra" : "", "data-page": id, onclick: () => nav.classList.remove("open") },
        icon(pages[id].icon), h("span", {}, pages[id].short || pages[id].title))),
      h("button", {
        class: "more", "aria-expanded": "false", onclick: (e) => {
          e.currentTarget.setAttribute("aria-expanded", String(nav.classList.toggle("open")));
        },
      }, icon("more"), h("span", {}, "More")));
  },

  open() {
    const id = location.hash.slice(1) in pages ? location.hash.slice(1) : "home";
    const next = pages[id];
    if (this.current === next) return;
    if (this.current === pages.settings && this.current.unsaved() && !confirm("Leave without saving your changes?")) {
      history.replaceState(null, "", "#settings");
      return;
    }
    this.current = next;
    document.title = `${next.title} - Battery heater`;
    for (const a of document.querySelectorAll("nav a")) {
      if (a.dataset.page === id) a.setAttribute("aria-current", "page");
      else a.removeAttribute("aria-current");
    }
    $("page").replaceChildren();
    next.build($("page"));
    if (this.status && next.live) next.live(this.status);
    this.notices();
    scrollTo(0, 0);
  },

  async start() {
    this.nav();
    addEventListener("hashchange", () => this.open());
    addEventListener("beforeunload", (e) => { if (this.current === pages.settings && this.current.unsaved()) e.preventDefault(); });
    this.open();
    // The controller may have no other way to know the time.
    post("/api/time", { time: Math.floor(Date.now() / 1000), utcOffset: -60 * new Date().getTimezoneOffset() }).catch(() => {});
    for (;;) {
      if (!document.hidden) await this.refresh();
      await new Promise((r) => { setTimeout(r, 2000); });
    }
  },
};

app.start();
