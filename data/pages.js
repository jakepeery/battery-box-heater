// Pages for watching and adjusting: Home, Temperatures, Power, Settings, Events.
// Each page has build(root), run when it opens, and live(status), run every 2 seconds.
"use strict";

const pages = {};

const MODES = [["auto", "Automatic"], ["heat-off", "Fans only"], ["all-off", "All off"]];
// ---- Home: everything on one phone screen ----

const ZONE_COLORS = ["var(--s1)", "var(--s2)", "var(--s3)", "var(--s4)"];

pages.home = {
  title: "Home", icon: "home", range: "6h", zone: null,
  build(root) {
    this.rows = null;
    this.mode = h("div");
    this.facts = h("section", { class: "card tight live trio" });
    this.zones = h("section", { class: "card tight live" });
    this.title = h("h2", { class: "grow" });
    this.legend = h("div");
    this.graph = h("div", {}, h("p", { class: "dim" }, "Loading..."));
    const picker = rangePicker(["30m", "1h", "3h", "6h", "12h", "24h", "48h", "7d"], this.range, (r) => { this.range = r; this.load(); });
    root.append(h("div", { class: "home stack" }, this.mode, this.facts, h("div", { class: "grid2" }, this.zones,
      h("section", { class: "card tight" }, h("div", { class: "row spread" }, this.title, picker), this.graph, this.legend))));
    this.load();
  },

  live(s) {
    show(this.mode,
      choice("Mode", MODES, s.mode, (mode, button) => doing(button, async () => {
        await post("/api/mode", { mode });
        await app.refresh();
      })),
      s.drainStop ? h("p", { class: "bad" }, s.drainStop) : null);
    show(this.facts, this.battery(s.battery), this.heaterUse(s.power), this.fans(s));
    show(this.zones, ["A", "B"].map((name, box) => h("div", { class: "box" },
      h("div", { class: "row spread" }, h("h2", {}, `Box ${name}`), h("span", { class: "dim" }, "Air ", h("strong", { class: "num" }, temp(s.airF[box])))),
      [0, 1].map((i) => this.row(s, box * 2 + i)))));
    if (Date.now() - this.loadedAt > 60000) this.load(true);
  },

  // One zone. Pressing it shows that zone's graph.
  row(s, i) {
    const z = s.zones[i];
    const picked = this.zone === i;
    const [state, look] = this.state(s, i);
    const cell = (name, value, style) => h("span", { class: style }, h("span", { class: "dim" }, name), h("strong", { class: "num" }, temp(value)));
    return h("button", {
      class: "zone", "aria-pressed": String(picked), "aria-label": `${z.name}: show its graph`,
      onclick: () => { this.zone = picked ? null : i; this.live(app.status); this.draw(); },
    },
    h("span", { class: "name" },
      h("span", {}, h("span", { class: "swatch", style: `background:${this.zone === null ? ZONE_COLORS[i] : "none"}` }), z.name),
      h("span", { class: `small ${look}` }, state)),
    cell(`Bat ${i * 2 + 1}`, z.batteriesF[0], "cell"), cell(`Bat ${i * 2 + 2}`, z.batteriesF[1], "cell"),
    cell("Plate", z.plateF, z.on ? "cell hot" : "cell"));
  },

  state(s, i) {
    const z = s.zones[i];
    if (s.outputs[i].testing) return ["Manual test", "warn"];
    if (!z.auto) return ["Off in Settings", s.mode === "auto" ? "warn" : "dim"];
    const target = z.targetF ? ` ${temp(z.targetF)}` : "";
    switch (z.state) {
      case "heating": return [z.warmingUp ? `Morning warm-up,${target}` : z.on ? `Heating to${target}` : `Holding${target}`, "heat"];
      case "idle": return [z.waiting ? "Waiting for morning" : "Not needed", "dim"];
      case "resting": return ["Resting", "warn"];
      case "following":
      case "stopped": return [z.why, "warn"];
      default: return ["Off", "dim"];
    }
  },

  fact: (name, value, note, href) => h(href ? "a" : "div", { href }, h("div", { class: "dim small" }, name), h("div", { class: "value num" }, value), h("div", { class: "dim small num" }, note)),

  battery(b) {
    if (!b.fresh) return this.fact("Battery bank", "--", "No shunt reading", "#battery");
    return this.fact("Battery bank", percent(b.soc), `${fixed(b.remainingAh, 0)} Ah left`, "#battery");
  },

  heaterUse(p) {
    const limit = Number(p.ahLimit);
    return this.fact("Heaters, 24 h", `${fixed(p.heaterAh24, 0)} Ah`, limit ? `Stops at ${limit} Ah` : "No limit");
  },

  fans(s) {
    const on = ["fan1", "fan2"].filter((n) => s.outputs.find((o) => o.name === n).on);
    return this.fact("Fans", on.length ? "On" : "Off", on.length === 2 ? "Both" : on.length ? OUTPUTS[on[0]] : "Both off");
  },

  async load(quiet) {
    const range = this.range;
    this.loadedAt = Date.now();
    if (!quiet) this.graph.replaceChildren(h("p", { class: "dim" }, "Loading..."));
    try {
      const rows = parseCsv(await getText(`/api/temps/history?range=${range}`));
      if (range !== this.range) return;
      // Each zone's colder battery is the one that decides when to heat.
      for (const r of rows) {
        for (let i = 0; i < 4; i++) {
          const known = [r[`b${i * 2 + 1}`], r[`b${i * 2 + 2}`]].filter((v) => v !== null && v !== undefined);
          r[`low${i}`] = known.length ? Math.min(...known) : null;
        }
      }
      this.rows = rows;
      this.draw();
    } catch (e) {
      if (!quiet && range === this.range) this.graph.replaceChildren(h("p", { class: "bad" }, e.message));
    }
  },

  draw() {
    const i = this.zone;
    const names = app.status ? app.status.zones.map((z) => z.name) : ["Zone 1", "Zone 2", "Zone 3", "Zone 4"];
    this.title.textContent = i === null ? "Colder battery" : names[i];
    if (!this.rows) return;
    if (this.rows.length < 2) {
      this.graph.replaceChildren(noHistory());
      this.legend.replaceChildren();
      return;
    }
    const series = i === null ? names.map((name, k) => ({ key: `low${k}`, name, color: ZONE_COLORS[k] })) : zoneSeries(i);
    this.graph.replaceChildren(charts.lines({
      ...span(this.rows, this.range), label: this.title.textContent, series, height: 150,
      ...(i === null ? {} : { duty: `z${i + 1}`, dutyName: "Heater on" }),
    }));
    this.legend.replaceChildren(i === null ? h("p", { class: "dim small" }, "Tap a zone for its own graph.")
      : charts.legend([...series.map((x) => ({ ...x, line: true, name: x.dashed ? `${x.name} (dotted)` : x.name })), { name: "Heater on", color: "var(--heat)" }]));
  },
};

const percent = (soc) => (soc === null || soc === undefined ? "--" : `${soc}%`);

// Shared by the two pages with temperature graphs.
const zoneSeries = (i) => [
  { key: `target${i + 1}`, name: "Plate target", color: "var(--dim)", dashed: true },
  { key: `p${i + 1}`, name: "Plate", color: "var(--s2)" },
  { key: `b${i * 2 + 1}`, name: `Battery ${i * 2 + 1}`, color: "var(--s1)" },
  { key: `b${i * 2 + 2}`, name: `Battery ${i * 2 + 2}`, color: "var(--s3)" }];
function span(rows, range) {
  const to = Date.now() / 1000;
  const [, seconds, gap] = RANGES[range];
  return { rows, from: Math.max(rows[0].time - 60, to - seconds), to, gap };
}
const noHistory = () => h("p", { class: "dim" }, app.status && !app.status.time
  ? "The controller doesn't know the time yet, so nothing is being recorded."
  : "Nothing recorded in this time. One reading is saved every minute, so check back soon.");

// ---- Temperatures ----

pages.temps = {
  title: "Temperatures", short: "Temps", icon: "chart", range: "24h",
  build(root) {
    const picker = rangePicker(["30m", "1h", "3h", "6h", "12h", "24h", "48h", "7d", "14d"], this.range, (r) => { this.range = r; this.load(); });
    this.download = h("a", { class: "button", download: true }, "Download CSV");
    this.graphs = h("div", { class: "grid2" });
    this.legend = charts.legend([
      { name: "Left battery", color: "var(--s1)", line: true }, { name: "Right battery", color: "var(--s3)", line: true },
      { name: "Plate", color: "var(--s2)", line: true }, { name: "Plate target (dotted)", color: "var(--dim)", line: true },
      { name: "Heater on", color: "var(--heat)" }]);
    root.append(h("h1", {}, "Temperatures"), h("div", { class: "row spread" }, picker, this.download), this.legend, this.graphs);
    this.load();
  },

  async load() {
    const range = this.range;
    this.download.href = `/api/temps/history?range=${range}&format=csv`;
    this.graphs.replaceChildren(h("p", { class: "dim" }, "Loading..."));
    let rows;
    try {
      rows = parseCsv(await getText(`/api/temps/history?range=${range}`));
    } catch (e) {
      if (range === this.range) this.graphs.replaceChildren(h("p", { class: "bad" }, e.message));
      return;
    }
    if (range !== this.range) return;  // another range was picked while this loaded
    if (rows.length < 2) {
      this.graphs.replaceChildren(noHistory());
      return;
    }
    const common = span(rows, range);
    const card = (title, chart) => h("section", { class: "card" }, h("h2", {}, title), chart);
    const names = app.status ? app.status.zones.map((z) => z.name) : ["Zone 1", "Zone 2", "Zone 3", "Zone 4"];
    this.graphs.replaceChildren(
      ...names.map((name, i) => card(name, charts.lines({
        ...common, label: `${name} temperatures`, duty: `z${i + 1}`, dutyName: "Heater on",
        series: zoneSeries(i),
      }))),
      card("Box air and fans", h("div", {},
        charts.legend([{ name: "Box A air", color: "var(--s1)", line: true }, { name: "Box B air", color: "var(--s3)", line: true }, { name: "Fan 1 on", color: "var(--heat)" }]),
        charts.lines({
          ...common, label: "Box air temperatures", duty: "fan1", dutyName: "Fan 1 on",
          series: [{ key: "airA", name: "Box A", color: "var(--s1)" }, { key: "airB", name: "Box B", color: "var(--s3)" }],
        }))));
  },
};

// ---- Battery bank, from the shunt ----

pages.battery = {
  title: "Battery", icon: "battery", range: "24h",
  build(root) {
    this.now = h("div", { class: "stack live" });
    this.graphs = h("div", { class: "grid2" });
    const picker = rangePicker(["1h", "3h", "6h", "12h", "24h", "48h", "7d", "14d"], this.range, (r) => { this.range = r; this.load(); });
    root.append(h("h1", {}, "Battery bank"), this.now, h("div", { class: "row" }, picker), this.graphs);
    this.load();
  },

  live(s) {
    const b = s.battery;
    if (!b.fresh) {
      show(this.now, h("section", { class: "card" }, h("h2", {}, "The battery shunt isn't answering"),
        h("p", { class: "dim" }, "Readings appear here once the Junctek shunt is connected through its RS-485 adapter. Heating works without it, but can't stop for low voltage or low charge.")));
      return;
    }
    const still = Math.abs(b.amps) < 0.1;
    const charging = b.amps > 0;
    const known = (v) => v !== null && v !== undefined;
    const room = known(b.capacityAh) ? b.capacityAh - b.remainingAh : null;
    const hours = still ? null : charging ? (known(room) ? room / b.amps : null) : b.remainingAh / -b.amps;
    const left = !known(hours) || hours < 0 ? "--" : hours > 240 ? "over 10 days" : duration(hours * 3600);
    const fact = (name, value) => h("div", {}, h("div", { class: "dim small" }, name), h("div", { class: "value num" }, value));
    show(this.now, h("section", { class: "card" },
      h("div", { class: "row spread" }, h("div", { class: "big num" }, percent(b.soc)),
        h("strong", {}, still ? "No current" : charging ? "Charging" : "Discharging")),
      known(b.soc) ? h("div", { class: "meter" }, h("div", { style: `width:${Math.min(100, b.soc)}%` })) : null,
      h("p", { class: "num" }, `${fixed(b.remainingAh, 1)} Ah left${known(b.capacityAh) ? ` of ${fixed(b.capacityAh, 0)} Ah` : ""}`),
      h("div", { class: "trio roomy" },
        fact("Voltage", `${fixed(b.volts, 2)} V`), fact("Current", `${fixed(Math.abs(b.amps), 1)} A`), fact("Power", `${fixed(Math.abs(b.volts * b.amps), 0)} W`),
        fact(charging ? "Full in" : "Empty in", left), fact("Used", `${fixed(b.usedAh, 1)} Ah`), fact("Shunt", temp(b.shuntTempF))),
      h("p", { class: "dim small" }, "The time is a guess from the current right now. If charging and discharging are swapped, change \"Shunt charging code\" in Settings.")));
  },

  async load() {
    const range = this.range;
    this.graphs.replaceChildren(h("p", { class: "dim" }, "Loading..."));
    let rows;
    try {
      rows = parseCsv(await getText(`/api/temps/history?range=${range}`)).filter((r) => r.volts !== null);
    } catch (e) {
      if (range === this.range) this.graphs.replaceChildren(h("p", { class: "bad" }, e.message));
      return;
    }
    if (range !== this.range) return;
    if (rows.length < 2) {
      this.graphs.replaceChildren(h("p", { class: "dim" }, "No shunt readings were recorded in this time."));
      return;
    }
    const card = (title, key, unit, digits, least, color) => h("section", { class: "card" }, h("h2", {}, title),
      charts.lines({ ...span(rows, range), label: title, unit, digits, least, series: [{ key, name: title, color }] }));
    this.graphs.replaceChildren(card("Charge", "soc", "%", 0, 2, "var(--s3)"), card("Voltage", "volts", " V", 2, 0.1, "var(--s1)"),
      card("Current (above zero is charging)", "amps", " A", 1, 1, "var(--s2)"));
  },
};

// ---- Power ----

const LOADS = [
  { id: "zone1", name: "Zone 1", color: "var(--s1)" }, { id: "zone2", name: "Zone 2", color: "var(--s2)" },
  { id: "zone3", name: "Zone 3", color: "var(--s3)" }, { id: "zone4", name: "Zone 4", color: "var(--s4)" },
  { id: "fans", name: "Fans", color: "var(--s5)" }, { id: "controller", name: "Controller", color: "var(--s6)" }];

pages.power = {
  title: "Power", icon: "bolt", range: "24h", unit: "ah",
  build(root) {
    this.now = h("section", { class: "card live" });
    this.pickers = h("div", { class: "row" });
    this.graph = h("div");
    this.totals = h("section", { class: "card" });
    root.append(h("h1", {}, "Power"),
      h("p", { class: "dim" }, "What this system uses, worked out from how long each part is on. The battery shunt measures everything else too."),
      this.now, h("section", { class: "card" }, this.pickers, charts.legend(LOADS), this.graph), this.totals);
    this.load();
  },

  live(s) {
    const p = s.power;
    show(this.now, h("div", { class: "row spread" },
      h("div", {}, h("div", { class: "dim" }, "Using now"), h("div", { class: "big num" }, `${fixed(p.totalWatts, 1)} W`)),
      h("div", {}, h("div", { class: "dim" }, "Current"), h("div", { class: "big num" }, `${fixed(p.totalAmps, 2)} A`)),
      h("div", {}, h("div", { class: "dim" }, "Heaters, 24 hours"), h("div", { class: "big num" }, `${fixed(p.heaterAh24, 1)} Ah`))),
    h("p", { class: "dim small" }, s.battery.fresh ? `At ${fixed(p.volts, 2)} V from the battery shunt` : `At an assumed ${fixed(p.volts, 1)} V, because the battery shunt isn't answering`));
  },

  async load() {
    const { range, unit } = this;
    const unitName = unit === "ah" ? "Ah" : "Wh";
    const hourly = range.endsWith("h");
    show(this.pickers,
      h("div", { class: "grow" }, rangePicker(["6h", "12h", "24h", "48h", "7d", "30d", "1y"], range, (r) => { this.range = r; this.load(); })),
      choice("Unit", [["ah", "Ah"], ["wh", "Wh"]], unit, (u) => { this.unit = u; this.load(); }));
    try {
      const rows = parseCsv(await getText(`/api/power/history?range=${range}`));
      const power = await get("/api/power");
      if (range !== this.range || unit !== this.unit) return;
      const day = (r) => new Date(r.time * 1000).toLocaleDateString([], { month: "short", day: "numeric" });
      const hour = (r) => new Date(r.time * 1000).toLocaleTimeString([], { hour: "numeric" });
      this.graph.replaceChildren(power.clockSet ? charts.bars({
        label: `Energy use, ${range}`, rows, unit: unitName,
        series: LOADS.map((l) => ({ key: `${l.id}_${unit}`, name: l.name, color: l.color })),
        title: hourly ? (r) => `${day(r)}, ${hour(r)}` : day, axisLabel: hourly ? hour : day,
      }) : h("p", { class: "dim" }, "The controller doesn't know the time yet, so only the overall total is being kept."));
      this.table(power, unit, unitName);
    } catch (e) {
      this.graph.replaceChildren(h("p", { class: "bad" }, e.message));
    }
  },

  table(power, unit, unitName) {
    const columns = [["today", "Today"], ["yesterday", "Yesterday"], ["week", "7 days"], ["month", "30 days"], ["sinceReset", "Since reset"]];
    const value = (column, id) => Number(power[column][unit][id] || 0);
    const round = (v) => (v >= 100 ? v.toFixed(0) : v.toFixed(unit === "ah" ? 2 : 1));
    this.totals.replaceChildren(
      h("h2", {}, `Totals (${unitName})`),
      h("div", { class: "scroll" }, h("table", {},
        h("thead", {}, h("tr", {}, h("th", {}, ""), columns.map(([, name]) => h("th", {}, name)))),
        h("tbody", {}, LOADS.map((l) => h("tr", {}, h("td", {}, l.name), columns.map(([c]) => h("td", {}, round(value(c, l.id)))))),
          h("tr", { class: "total" }, h("td", {}, "Total"), columns.map(([c]) => h("td", {}, round(LOADS.reduce((sum, l) => sum + value(c, l.id), 0)))))))),
      h("button", {
        onclick: async (e) => {
          const button = e.currentTarget;
          if (!await ask({ title: "Reset the totals?", body: h("p", {}, "This sets \"Since reset\" back to zero. The daily history is kept."), yes: "Reset totals" })) return;
          await doing(button, () => post("/api/power/reset"), "Totals reset");
          this.load();
        },
      }, "Reset totals"));
  },
};

// ---- Settings ----

// How each kind of setting is shown and typed. Times are stored as hours after midnight.
const KINDS = {
  number: {
    build: (s, o) => h("input", { ...o, type: "number", inputmode: "decimal", step: "any", min: s.zeroIsOff ? 0 : Number(s.min), max: Number(s.max) }),
    show: (v) => Number(v), read: (text) => Number(text), text: (v) => String(Number(v)),
  },
  onoff: {
    build: (s, { value, required, ...o }) => h("select", o, [["0", "Off"], ["1", "On"]].map(([v, name]) => h("option", { value: v, selected: v === value }, name))),
    show: (v) => String(Number(v)), read: (text) => Number(text), text: (v) => (Number(v) ? "On" : "Off"),
  },
  time: {
    build: (s, o) => { const e = h("input", { ...o, type: "time", value: undefined }); e.value = o.value; return e; },
    show: (v) => { const m = Math.round(v * 60); return `${String(Math.floor(m / 60)).padStart(2, "0")}:${String(m % 60).padStart(2, "0")}`; },
    read: (text) => { const [hours, minutes] = text.split(":").map(Number); return Number((hours + minutes / 60).toFixed(2)); },
    text: (v) => new Date(2000, 0, 1, 0, Math.round(v * 60)).toLocaleTimeString([], { hour: "numeric", minute: "2-digit" }),
  },
};

pages.settings = {
  title: "Settings", icon: "tune",
  async build(root) {
    this.edits = new Map();
    this.body = h("div", { class: "stack" }, h("p", { class: "dim" }, "Loading..."));
    this.bar = h("div", { class: "savebar", hidden: true });
    root.append(h("h1", {}, "Settings"), this.body, this.bar);
    try {
      this.config = await get("/api/config");
    } catch (e) {
      this.body.replaceChildren(h("p", { class: "bad" }, e.message));
      return;
    }
    this.draw();
  },
  unsaved() { return this.edits && this.edits.size > 0; },

  draw() {
    this.edits.clear();
    this.rows = new Map();
    const groups = [...new Set(this.config.settings.map((s) => s.group))];
    this.body.replaceChildren(
      ...groups.map((g, i) => h("details", { class: "card group", open: i === 0 }, h("summary", {}, g),
        h("div", {}, this.config.settings.filter((s) => s.group === g).map((s) => this.row(s))))),
      h("details", { class: "card group" }, h("summary", {}, "Zones"),
        h("p", { class: "dim small" }, "A zone that isn't used stays off in every mode, so its batteries aren't kept warm. Manual tests still work."),
        h("div", { class: "grid2" }, this.config.zones.map((z, i) => h("div", {}, this.nameField(z.name, i), this.useField(z.auto, i))))));
    this.updateBar();
  },

  row(s) {
    const unit = { F: "°F", ohm: "Ω", onoff: "", time: "" }[s.unit] ?? s.unit;
    const limits = `${Number(s.min)} to ${Number(s.max)}${s.zeroIsOff ? ", or 0 for off" : ""}`;
    const kind = KINDS[s.unit] || KINDS.number;
    const input = kind.build(s, {
      id: `set-${s.key}`, value: kind.show(s.value), required: true,
      oninput: () => {
        const v = input.value === "" ? NaN : kind.read(input.value);
        if (v === Number(s.value)) this.edits.delete(s.key);
        else this.edits.set(s.key, v);
        this.check(s, row, problem, v);
        this.updateBar();
      },
    });
    const problem = h("div", { class: "problem small", role: "alert" });
    const reset = h("button", {
      type: "button", class: "link small", "aria-label": `Set ${s.label} to its default, ${kind.text(s.default)}`,
      onclick: () => { input.value = kind.show(s.default); input.oninput(); },
    }, `Default ${kind.text(s.default)}`);
    const row = h("div", { class: "setting" },
      h("label", { for: input.id }, h("div", {}, s.label), h("div", { class: "dim small" }, s.help), KINDS[s.unit] ? null : h("div", { class: "dim small" }, `Allowed: ${limits}`)),
      h("div", {}, h("div", { class: "entry" }, input, h("span", { class: "unit" }, unit)), reset), problem);
    this.rows.set(s.key, { row, problem });
    return row;
  },
  check(s, row, problem, v) {
    const ok = (s.zeroIsOff && v === 0) || (v >= Number(s.min) && v <= Number(s.max));
    row.classList.toggle("changed", this.edits.has(s.key));
    problem.textContent = ok ? "" : KINDS[s.unit] ? "Choose a value" : `Must be ${Number(s.min)} to ${Number(s.max)}${s.zeroIsOff ? ", or 0 for off" : ""}`;
  },

  nameField(name, i) {
    const input = h("input", {
      maxlength: 24, value: name, required: true,
      oninput: () => {
        if (input.value.trim() === name) this.edits.delete(`name${i}`);
        else this.edits.set(`name${i}`, input.value.trim());
        this.updateBar();
      },
    });
    return h("label", { class: "field" }, `Zone ${i + 1}`, input);
  },

  useField(auto, i) {
    const box = h("input", {
      type: "checkbox", id: `use-${i}`, checked: auto,
      onchange: () => {
        if (box.checked === auto) this.edits.delete(`use${i}`);
        else this.edits.set(`use${i}`, box.checked);
        this.updateBar();
      },
    });
    return h("label", { class: "check" }, box, "Use this zone");
  },

  updateBar() {
    const n = this.edits.size;
    this.bar.hidden = n === 0;
    if (!n) return;
    show(this.bar, h("strong", {}, `${n} unsaved change${n === 1 ? "" : "s"}`),
      h("div", { class: "row" }, h("button", { onclick: () => this.draw() }, "Undo"),
        h("button", { class: "primary", onclick: (e) => this.save(e.currentTarget) }, "Save")));
  },

  async save(button) {
    for (const { problem } of this.rows.values()) problem.textContent = "";
    const body = { settings: {} };
    for (const [key, v] of this.edits) if (!/^(name|use)\d$/.test(key)) body.settings[key] = Number.isNaN(v) ? null : v;
    if ([...this.edits.keys()].some((k) => k.startsWith("name"))) {
      body.zoneNames = this.config.zones.map((z, i) => this.edits.get(`name${i}`) ?? z.name);
    }
    button.disabled = true;
    try {
      if (body.zoneNames || Object.keys(body.settings).length) await put("/api/config", body);
      for (const [key, v] of this.edits) {
        if (key.startsWith("use")) await post(`/api/zones/${Number(key.slice(3)) + 1}/mode`, { mode: v ? "auto" : "off" });
      }
      this.config = await get("/api/config");
      this.draw();
      toast("Settings saved");
    } catch (e) {
      toast(e.message, true);
      for (const p of (e.data && e.data.problems) || []) {
        const found = this.rows.get(p.key);
        if (!found) { toast(`Zone names: ${p.text}`, true); continue; }
        found.problem.textContent = `${p.text[0].toUpperCase()}${p.text.slice(1)}`;
        found.row.closest("details").open = true;
      }
    } finally {
      button.disabled = false;
    }
  },
};

// ---- Events ----

pages.events = {
  title: "Events", icon: "list", extra: true,
  build(root) {
    this.list = h("section", { class: "card" }, h("p", { class: "dim" }, "Loading..."));
    root.append(h("div", { class: "row spread" }, h("h1", {}, "Events"), h("button", { onclick: () => this.load() }, "Reload")), this.list);
    this.load();
  },
  async load() {
    try {
      const rows = (await getText("/api/events")).trim().split("\n").filter(Boolean).slice(-200).reverse();
      this.list.replaceChildren(rows.length ? h("div", { class: "scroll" }, h("table", {},
        h("tbody", {}, rows.map((line) => {
          const [time, uptime, text] = line.split("\t");
          const when = Number(time) ? clock(Number(time)) : `${duration(uptime)} after starting`;
          return h("tr", {}, h("td", { class: "dim" }, when), h("td", { style: "text-align:left;white-space:normal;width:100%" }, text));
        })))) : h("p", { class: "dim" }, "Nothing has happened yet."));
    } catch (e) {
      this.list.replaceChildren(h("p", { class: "bad" }, e.message));
    }
  },
};
