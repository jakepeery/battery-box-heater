// Pages for setting up and checking the hardware: Probes, Test, System.
"use strict";

// ---- Probes ----

pages.probes = {
  title: "Probes", icon: "probe", extra: true,
  build(root) {
    this.history = new Map();  // address to [time, temperature] readings, to show which one is being warmed
    this.summary = h("section", { class: "card" });
    this.cards = h("div", { class: "grid2" });
    root.append(
      h("div", { class: "row spread" }, h("h1", {}, "Probes"),
        h("div", { class: "row" },
          h("button", { onclick: (e) => this.calibrate(e.currentTarget) }, "Calibrate"),
          h("button", {
            title: "Sets every probe's reading problems and good readings back to zero, as a restart does",
            onclick: (e) => doing(e.currentTarget, async () => { await post("/api/sensors/reset-counts"); await this.load(); }, "Counts reset"),
          }, "Reset counts"),
          h("button", {
            onclick: (e) => doing(e.currentTarget, async () => { await post("/api/sensors/scan"); await this.load(); }, "Finished looking for probes"),
          }, "Look for probes"))),
      h("p", { class: "dim" }, "To find out which probe is which, hold one in your hand. The one that's warming fastest is marked. Then choose where it belongs."),
      this.summary, this.cards);
    this.load();
  },
  live() { this.load(); },

  async load() {
    if (this.loading) return;
    this.loading = true;
    try {
      const { probes } = await get("/api/sensors");
      this.draw(probes);
    } catch (e) {
      if (!e.offline) toast(e.message, true);
    } finally {
      this.loading = false;
    }
  },

  // Change over the last 30 seconds.
  change(p) {
    if (p.rawF === null) return 0;
    const now = Date.now();
    const list = (this.history.get(p.rom) || []).filter(([t]) => now - t < 30000);
    list.push([now, p.rawF]);
    this.history.set(p.rom, list);
    return p.rawF - list[0][1];
  },

  draw(probes) {
    const used = new Map(probes.filter((p) => p.role).map((p) => [p.role, p]));
    const empty = Object.keys(PLACES).filter((r) => !used.has(r));
    show(this.summary, h("div", { class: "row spread" },
      h("strong", {}, `${probes.filter((p) => p.usedF !== null).length} probes answering`),
      h("span", { class: "dim" }, `${used.size} of ${Object.keys(PLACES).length} places assigned`)),
    empty.length && used.size ? h("p", { class: "dim small" }, `Still empty: ${empty.map((r) => PLACES[r]).join(", ")}`) : null,
    probes.length ? null : h("p", {}, "No probes found. Check the wiring, then press \"Look for probes\"."));

    const changes = probes.map((p) => this.change(p));
    const most = Math.max(0, ...changes);
    // Leave a list alone while it's open, so it doesn't close under your thumb.
    if (document.activeElement && document.activeElement.tagName === "SELECT" && this.cards.contains(document.activeElement)) {
      document.activeElement.onblur = () => this.load();
      return;
    }
    show(this.cards, probes.map((p, i) => this.card(p, changes[i], changes[i] === most && most >= 1, used)));
  },

  card(p, change, warming, used) {
    const errors = p.noReply + p.corrupt + p.jumps + p.stale;
    const state = !p.found || p.usedF === null ? (p.age === undefined ? "Never answered" : "Not answering") : p.missingPower ? "Red power wire isn't connected" : "";
    return h("section", { class: "card", id: `probe-${p.rom}` },
      h("div", { class: "row spread" },
        h("div", {}, h("div", { class: "big num" }, temp(p.usedF, 1)),
          h("div", { class: "dim small num" }, p.usedF === null ? `Last reading ${temp(p.rawF === null ? null : p.rawF + p.offsetF, 1)}` : `${change >= 0 ? "+" : "−"}${Math.abs(change).toFixed(1)}° in 30 s`)),
        h("div", { class: "row" },
          warming ? h("span", { class: "pill heat" }, "Warming") : state ? h("span", { class: "pill warn" }, state) : h("span", { class: "dim" }, `Connector ${p.bus}`),
          p.usedF === null ? h("button", {
            class: "danger small", "aria-label": `Remove probe ${p.rom}`, onclick: (e) => this.remove(p, e.currentTarget),
          }, "Remove") : null)),
      h("label", { class: "field" }, h("span", { class: "dim small" }, "Where it is"),
        h("select", { onchange: (e) => this.assign(p, e.target, used) },
          h("option", { value: "", selected: !p.role }, "Not assigned"),
          Object.entries(PLACES).map(([role, name]) => h("option", { value: role, selected: p.role === role },
            used.has(role) && p.role !== role ? `${name} (in use)` : name)))),
      h("div", { class: "row spread" }, h("span", { class: "dim small num" }, `Offset ${signed(p.offsetF)}`),
        h("button", { class: "small", "aria-label": `Change the offset of probe ${p.rom}`, onclick: (e) => this.offset(p, e.currentTarget) }, "Change offset")),
      h("details", {}, h("summary", { class: "dim small" }, errors ? `${errors} reading problems, address, and raw value` : "Address and raw value"),
        h("dl", { class: "facts small num" },
          [["Address", p.rom], ["Raw reading", temp(p.rawF, 2)], ["Offset", signed(p.offsetF)], ["Good readings", p.accepted], ["No reply", p.noReply],
            ["Damaged", p.corrupt], ["Sudden jumps", p.jumps], ["Lost trust", p.stale], ["Last problem", p.lastProblem || "none"]]
            .map(([k, v]) => [h("dt", {}, k), h("dd", {}, String(v))]))));
  },

  async offset(p, button) {
    const result = h("p", { class: "num" });
    const input = h("input", { type: "number", min: -10, max: 10, step: 0.1, required: true, value: p.offsetF.toFixed(1), oninput: () => update() });
    const update = () => {
      result.textContent = p.rawF === null ? "This probe has no reading right now."
        : `The probe says ${temp(p.rawF, 1)}. With this offset it counts as ${input.value === "" ? "--" : temp(p.rawF + Number(input.value), 1)}.`;
    };
    update();
    if (!await ask({
      title: "Probe offset", yes: "Next",
      body: [
        h("p", { class: "dim small" }, "Added to every reading from this probe, wherever it's used. Use a minus number if the probe reads high."),
        h("label", { class: "field" }, h("span", {}, "Offset in °F, from -10 to 10"), input), result],
    })) return;
    const offsetF = Number(input.value);
    if (offsetF === p.offsetF) return;
    if (!await ask({
      title: `Change the offset to ${signed(offsetF)}?`, yes: "Change it", danger: true,
      body: [
        h("p", {}, p.rawF === null ? `${PLACES[p.role] || "This probe"} has no reading right now. The offset was ${signed(p.offsetF)}.`
          : `${PLACES[p.role] || "This probe"} will go from ${temp(p.rawF + p.offsetF, 1)} to ${temp(p.rawF + offsetF, 1)}.`),
        h("p", {}, h("strong", {}, "A wrong offset can damage the batteries. "), "Heating and the high-temperature shutoffs go by the corrected temperature:"),
        h("ul", {},
          h("li", {}, "Corrected too low: plates and batteries can get hotter than their limits before heating stops."),
          h("li", {}, "Corrected too high: heating can stop early or never start, and batteries can be too cold to charge.")),
        h("p", {}, "Only use an offset you measured, for example in ice water (32°)."),
      ],
    })) return;
    await doing(button, () => put(`/api/sensors/${p.rom}`, { offsetF }), "Offset saved");
    await this.load();
  },

  // Works out each probe's offset from a known temperature, such as ice water.
  async calibrate(button) {
    let probes;
    try {
      ({ probes } = await get("/api/sensors"));
    } catch (e) {
      return toast(e.message, true);
    }
    const name = (p) => PLACES[p.role] || `Unassigned probe ${p.rom.slice(-4)}`;
    const answering = probes.filter((p) => p.usedF !== null && p.rawF !== null);
    if (!answering.length) return toast("No probes are answering", true);
    const target = h("input", { type: "number", min: -20, max: 150, step: 0.1, required: true, value: 32 });
    const boxes = answering.map((p) => [p, h("input", { type: "checkbox", checked: true })]);
    if (!await ask({
      title: "Calibrate probes", yes: "Start",
      body: [
        h("p", {}, "Put the probes in the same water, then wait 2 to 3 minutes. For 32°, use a glass packed with crushed ice and just enough water to fill the gaps. Stir it, and keep the tips in the middle, off the glass."),
        h("label", { class: "field" }, h("span", {}, "The water's true temperature in °F: 32 for ice water, or what a thermometer you trust reads in the same water"), target),
        h("p", { class: "dim small" }, "Probes to calibrate:"),
        boxes.map(([p, box]) => h("label", { class: "check" }, box, `${name(p)} (${temp(p.rawF, 1)} now)`)),
      ],
    })) return;
    const trueF = Number(target.value);
    const chosen = boxes.filter(([, box]) => box.checked).map(([p]) => p);
    if (target.value === "" || !(trueF >= -20 && trueF <= 150)) return toast("Enter a temperature from -20 to 150°", true);
    if (!chosen.length) return toast("Choose at least one probe", true);

    const ready = await this.measure(trueF, chosen, name);
    if (!ready || !ready.length) return;
    const changes = ready.filter((r) => r.offset !== r.p.offsetF);
    if (!changes.length) return toast("Every offset is already right");
    if (!await ask({
      title: `Save ${changes.length} offset${changes.length > 1 ? "s" : ""}?`, yes: "Save them", danger: true,
      body: [
        h("ul", {}, changes.map((r) => h("li", { class: "num" }, `${name(r.p)}: read ${temp(r.avg, 2)}, offset ${signed(r.p.offsetF)} to ${signed(r.offset)}`))),
        h("p", {}, h("strong", {}, "A wrong offset can damage the batteries. "), "Heating and the high-temperature shutoffs go by the corrected temperature. Only save these if every probe was really at ", temp(trueF, 1), "."),
      ],
    })) return;
    await doing(button, async () => {
      const failed = [];
      for (const r of changes) {
        try {
          await put(`/api/sensors/${r.p.rom}`, { offsetF: r.offset });
        } catch (e) {
          failed.push(`${name(r.p)}: ${e.message}`);
        }
      }
      if (failed.length) throw new Error(`Not saved. ${failed.join(". ")}`);
    }, "Offsets saved");
    await this.load();
  },

  // Watches the chosen probes until each has 30 s of steady readings. Resolves to the ready ones, or null.
  measure(trueF, chosen, name) {
    const WINDOW_MS = 30000, STEADY_F = 0.25;  // the probes step in 0.11° units
    const d = $("dialog");
    return new Promise((resolve) => {
      const samples = new Map(chosen.map((p) => [p.rom, []]));
      const rows = h("div", { class: "stack" });
      const next = h("button", { class: "primary", value: "yes", disabled: true }, "Next");
      let results = [], busy = false;
      const update = async () => {
        if (busy) return;
        busy = true;
        try {
          const { probes } = await get("/api/sensors");
          const now = Date.now();
          results = chosen.map((c) => {
            const p = probes.find((x) => x.rom === c.rom);
            const list = samples.get(c.rom);
            if (!p || p.usedF === null || p.rawF === null) {
              list.length = 0;
              return { p: c, state: "Not answering" };
            }
            list.push([now, p.rawF]);
            while (now - list[0][0] > WINDOW_MS) list.shift();
            const values = list.map(([, v]) => v);
            const avg = values.reduce((a, b) => a + b, 0) / values.length;
            const spread = Math.max(...values) - Math.min(...values);
            const offset = Math.round((trueF - avg) * 10) / 10 || 0;
            const waited = now - list[0][0];
            let state = "";
            if (waited < WINDOW_MS - 3000 || values.length < 8) state = `Settling, ${Math.round(waited / 1000)} of 30 s`;
            else if (spread > STEADY_F) state = `Still changing, ${spread.toFixed(2)}° in 30 s`;
            else if (Math.abs(offset) > 10) state = `Needs ${signed(offset)}, over the 10° limit. Check the water and the probe`;
            return { p: { ...c, offsetF: p.offsetF }, avg, offset, state };
          });
          show(rows, results.map((r) => h("div", { class: "row spread" }, h("span", {}, name(r.p)),
            h("span", { class: r.state ? "dim small" : "num" }, r.state || `${temp(r.avg, 2)}, offset ${signed(r.offset)}`))));
          const n = results.filter((r) => !r.state).length;
          next.disabled = !n;
          next.textContent = n ? `Next: ${n} of ${chosen.length} ready` : "Next";
        } catch (e) {
          if (!e.offline) toast(e.message, true);
        } finally {
          busy = false;
        }
      };
      d.replaceChildren(h("form", { method: "dialog", class: "stack" },
        h("h2", {}, `Measuring at ${temp(trueF, 1)}`),
        h("p", { class: "dim small" }, "Keep the probes in the water. Each needs 30 seconds of steady readings. A probe that isn't ready when you go on is left as it is."),
        rows,
        h("div", { class: "row" }, next, h("button", { value: "no", formnovalidate: true }, "Cancel"))));
      const timer = setInterval(update, 2000);
      update();
      d.returnValue = "no";
      d.onclose = () => {
        clearInterval(timer);
        resolve(d.returnValue === "yes" ? results.filter((r) => !r.state) : null);
      };
      d.showModal();
    });
  },

  async remove(p, button) {
    if (!await ask({
      title: "Remove this probe?", yes: "Remove it", danger: true,
      body: [
        h("p", {}, `${p.role ? `${PLACES[p.role]} will have no probe. ` : ""}${p.offsetF ? "Its offset is erased too. " : ""}If the probe is only unplugged or has a bad connection, keep it: it starts working again by itself once it's fixed.`),
        h("p", { class: "dim small" }, `Address ${p.rom}. To add it back, connect it and press "Look for probes".`),
      ],
    })) return;
    await doing(button, () => post(`/api/sensors/${p.rom}/remove`), "Probe removed");
    await this.load();
  },

  async assign(p, select, used) {
    const role = select.value;
    const other = role && used.get(role);
    if (other && other.rom !== p.rom && !await ask({
      title: `Move ${PLACES[role]} to this probe?`, yes: "Move it",
      body: h("p", {}, `Another probe, reading ${temp(other.usedF, 1)}, is there now. It will become unassigned.`),
    })) {
      select.value = p.role;
      return;
    }
    await doing(select, () => put(`/api/sensors/${p.rom}`, { role }), role ? `Saved as ${PLACES[role]}` : "Unassigned");
    select.value = p.role;
    select.blur();
    await this.load();
  },
};

// ---- Test ----

pages.test = {
  title: "Test", icon: "play", extra: true,
  build(root) {
    this.seconds = 30;
    this.maxPlate = 90;
    const time = h("select", { onchange: () => { this.seconds = Number(time.value); } },
      [[5, "5 seconds"], [30, "30 seconds"], [60, "1 minute"], [300, "5 minutes"], [600, "10 minutes"], [1800, "30 minutes"], [3600, "1 hour"], [7200, "2 hours"]]
        .map(([v, text]) => h("option", { value: v, selected: v === this.seconds }, text)));
    const plate = h("select", { onchange: () => { this.maxPlate = Number(plate.value); } },
      [80, 85, 90, 95, 100, 105, 110, 115].map((v) => h("option", { value: v, selected: v === this.maxPlate }, `${v}°F`)));
    this.zones = h("div", { class: "stack" });
    this.others = h("div", { class: "stack" });
    root.append(
      h("div", { class: "row spread" }, h("h1", {}, "Test outputs"),
        h("button", { class: "danger", onclick: (e) => doing(e.currentTarget, async () => { await stopTests(); await app.refresh(); }, "All tests stopped") }, "Stop all tests")),
      h("p", { class: "dim" }, "Each test turns itself off. Tests work in every mode."),
      h("section", { class: "card" }, h("div", { class: "grid2" },
        h("label", { class: "field" }, "Run for", time),
        h("label", { class: "field" }, "Stop a zone when its plate reaches", plate))),
      h("div", { class: "grid2" },
        h("section", { class: "card" }, h("h2", {}, "Heaters"), h("p", { class: "dim small" }, "One at a time. A zone needs a working plate probe."), this.zones),
        h("section", { class: "card" }, h("h2", {}, "Fans, buzzer, and spare"), this.others)));
  },

  live(s) {
    const row = (o, i) => {
      const reading = i < 4 ? `Plate ${temp(s.zones[i].plateF, 1)}` : "";
      const state = o.testing ? `On, ${duration(o.secondsLeft)} left` : o.on ? "On automatically" : "Off";
      return h("div", { class: "row spread" },
        h("div", { class: "grow" }, h("div", {}, i < 4 ? s.zones[i].name : OUTPUTS[o.name]),
          h("div", { class: "dim small num" }, [state, reading].filter(Boolean).join(" · "))),
        h("button", {
          class: o.testing ? "danger" : "", style: "min-width:96px", "aria-label": `${o.testing ? "Stop" : "Turn on"} ${OUTPUTS[o.name]}`,
          onclick: (e) => doing(e.currentTarget, async () => {
            await post(`/api/outputs/${o.name}/test`, o.testing ? { on: false } : { on: true, seconds: this.seconds, maxPlateF: this.maxPlate });
            await app.refresh();
          }),
        }, o.testing ? "Stop" : "Turn on"));
    };
    show(this.zones, s.outputs.slice(0, 4).map((o, i) => row(o, i)));
    show(this.others, s.outputs.slice(4).map((o, i) => row(o, i + 4)));
  },
};

// ---- System ----

pages.system = {
  title: "System", icon: "wifi", extra: true,
  build(root) {
    this.wifi = h("dl", { class: "facts num live" });
    this.mode = h("div");
    this.info = h("dl", { class: "facts num live" });
    this.health = h("dl", { class: "facts num live" });
    this.peers = h("dl", { class: "facts num live" });
    this.healthAt = 0;
    root.append(h("h1", {}, "System"), h("div", { class: "grid2" },
      h("section", { class: "card" }, h("h2", {}, "WiFi"), this.wifi, this.mode),
      this.trailerForm(), this.ownForm(), this.peersForm(), this.backup(), this.update(),
      h("section", { class: "card" }, h("h2", {}, "Controller"), this.info,
        h("div", { class: "row" }, h("button", { onclick: () => this.restart() }, "Restart"),
          h("button", { class: "danger", onclick: () => this.eraseHistory() }, "Erase history"),
          h("button", { class: "danger", onclick: () => this.factoryReset() }, "Factory reset"))),
      h("section", { class: "card" }, h("h2", {}, "Diagnostics"), this.health,
        h("p", { class: "dim small" }, "If reply times are long but the controller's part is short, the delay is in the WiFi. Spare stack is for the main loop and the web server."))));
  },

  live(s) {
    const w = s.wifi;
    if (Date.now() - this.healthAt > 5000) this.showHealth();
    this.forget.hidden = !w.network;
    const facts = (list) => list.filter(Boolean).map(([k, v]) => [h("dt", {}, k), h("dd", {}, String(v))]);
    const state = { connected: "Connected to the trailer", connecting: "Joining the trailer's WiFi", own: "Using the heater's own WiFi", "own-only": "Using the heater's own WiFi" }[w.state];
    show(this.wifi, facts([["Status", state], ["Address", w.ip], w.network && ["Trailer network", w.network], ["Own network", w.ownName],
      w.signal !== undefined && ["Signal", `${w.signal} dBm, ${w.signal > -60 ? "strong" : w.signal > -72 ? "good" : "weak"}`],
      w.previous && ["Previous network", `${w.previous}, tried if ${w.network || "the saved one"} can't be joined`],
      w.trying && ["Trying", `${w.trying}, ${duration(w.tryLeft)} left`],
      w.lastChange && ["Last change", w.lastChange]]));
    show(this.mode, choice("WiFi mode", [[false, "Join the trailer"], [true, "Own WiFi only"]], w.apOnly, (apOnly, button) => this.setMode(apOnly, button)),
      h("p", { class: "dim small", style: "margin-top:.5rem" }, w.apOnly ? "The trailer's WiFi is never tried." : "If the trailer's WiFi is missing, the heater offers its own and keeps trying."));
    this.showPeers(s.peers || {}, facts);
    const fw = s.firmware || {};
    show(this.info, facts([["Firmware", s.version],
      fw.onTrial && ["New firmware check", `waiting for ${fw.waitingFor}, ${duration(fw.trialSecondsLeft)} left. A restart now goes back to ${fw.previous || "the previous firmware"}.`],
      ["Fallback firmware", fw.previous || (fw.failed ? "none until the next update" : "not known yet")],
      fw.failed && ["Last failed update", `${fw.failed} didn't pass its check, so the fallback was started again`],
      ["Running for", duration(s.uptime)], ["Clock", s.time ? clock(s.time) : "not set"],
      ["Free memory", `${Math.round(s.freeMemory / 1024)} KB`], ["Log space used", `${s.logUsedKB} of ${s.logTotalKB} KB`]]));
  },

  // The other trailer boards. Shown only: the heater doesn't act on them yet.
  peersForm() {
    const field = (key) => h("input", { maxlength: 63, autocomplete: "off", autocapitalize: "none", spellcheck: "false", placeholder: "Not set up", "data-key": key });
    this.peerInputs = { power: field("power"), solar: field("solar") };
    return h("form", {
      class: "card", onsubmit: async (e) => {
        e.preventDefault();
        const body = { power: this.peerInputs.power.value.trim(), solar: this.peerInputs.solar.value.trim() };
        if (await doing(e.submitter, () => put("/api/peers", body), "Saved")) this.peersLoaded = false;
      },
    }, h("h2", {}, "Other trailer devices"),
    h("p", { class: "dim small" }, "The power monitor (battery) and solar monitor, read over WiFi every 10 seconds. Shown here only: heating doesn't use them yet. Leave an address empty to stop asking."),
    this.peers,
    h("label", { class: "field" }, "Power monitor address", this.peerInputs.power),
    h("label", { class: "field" }, "Solar monitor address", this.peerInputs.solar),
    h("button", { class: "primary" }, "Save"));
  },

  showPeers(p, facts) {
    if (!this.peersLoaded) {
      for (const key of ["power", "solar"]) this.peerInputs[key].value = (p[key] && p[key].address) || "";
      this.peersLoaded = true;
    }
    const num = (v, digits, unit) => (v === null || v === undefined ? "--" : `${fixed(v, digits)}${unit}`);
    const line = (name, d, reading) => {
      if (!d || !d.address) return [name, "not set up"];
      if (!d.answering) return [name, `${d.address}: not answering (${d.why})${d.lastReplySeconds !== undefined ? `, last reply ${duration(d.lastReplySeconds)} ago` : ""}`];
      return [name, `${d.address}: ${reading(d)}${d.simulated ? ". SIMULATED readings, not real" : ""}`];
    };
    show(this.peers, facts([
      line("Power monitor", p.power, (d) => `${num(d.volts, 2, " V")}, ${num(d.amps, 1, " A")}, ${num(d.soc, 0, "%")} charge`),
      line("Solar monitor", p.solar, (d) => `${num(d.panelWatts, 0, " W")} from the panels, ${num(d.chargeAmps, 1, " A")} charging, ${num(d.todayKwh, 2, " kWh")} today${d.complete ? "" : " (not every controller answered)"}`),
    ]));
  },

  async showHealth() {
    this.healthAt = Date.now();
    const d = await get("/api/diagnostics").catch(() => null);
    if (!d) return;
    const kb = (bytes) => `${Math.round(bytes / 1024)} KB`;
    const waits = [...app.waits].sort((a, b) => a - b);
    const facts = [
      ["Reply time here", waits.length ? `${Math.round(waits[waits.length >> 1])} ms, slowest ${Math.round(waits[waits.length - 1])}` : "--"],
      ["Replies lost here", app.lost],
      ["Controller's part", `${fixed(d.requestMs, 0)} ms, slowest ${d.requestSlowestMs}`],
      ["Main loop busy", `${d.loopBusy}%, longest ${d.loopSlowestMs} ms`],
      ["Memory free", `${kb(d.memoryFree)} of ${kb(d.memoryTotal)}`],
      ["Lowest so far", kb(d.memoryLowest)],
      ["Largest free block", kb(d.memoryLargestBlock)],
      ["Spare stack", `${fixed(d.loopStackFree / 1024, 1)} and ${fixed(d.webStackFree / 1024, 1)} KB`],
      ["Requests answered", `${d.requests}${d.refused ? `, ${d.refused} refused for low memory` : ""}`],
      ["WiFi drops since start", d.wifiDrops],
      ["WiFi access point", d.accessPoint || "--"],
      ["Moves to a stronger one", d.wifiMoves]];
    show(this.health, facts.map(([k, v]) => [h("dt", {}, k), h("dd", {}, String(v))]));
  },

  async setMode(apOnly, button) {
    if (app.status && app.status.wifi.apOnly === apOnly) return;
    if (apOnly && !await ask({
      title: "Use only the heater's own WiFi?", yes: "Use own WiFi",
      body: h("p", {}, `You'll be disconnected. Join "${app.status.wifi.ownName}", then open http://192.168.4.1.`),
    })) return;
    await doing(button, () => put("/api/wifi", { apOnly }), "Saved. WiFi is changing now.");
  },

  trailerForm() {
    const name = h("input", { maxlength: 32, required: true, autocomplete: "off", autocapitalize: "none", spellcheck: "false" });
    const password = h("input", { type: "password", maxlength: 63, autocomplete: "off" });
    const list = h("div", { class: "stack" });
    const look = async (button) => {
      await doing(button, async () => {
        await post("/api/wifi/scan");
        list.replaceChildren(h("p", { class: "dim" }, "Looking..."));
        for (let i = 0; i < 12; i++) {
          await new Promise((r) => { setTimeout(r, 1000); });
          const found = await get("/api/wifi/networks");
          if (found.scanning) continue;
          list.replaceChildren(...(found.networks.length ? found.networks.map((n) => h("button", {
            type: "button", style: "justify-content:space-between", onclick: () => { name.value = n.name; password.focus(); },
          }, h("span", {}, n.name), h("span", { class: "dim small" }, `${n.signal > -60 ? "Strong" : n.signal > -72 ? "Good" : "Weak"}${n.open ? ", open" : ""}`)))
            : [h("p", { class: "dim" }, "No networks found.")]));
          return;
        }
        list.replaceChildren(h("p", { class: "dim" }, "That took too long. Try again."));
      });
    };
    this.forget = h("button", {
      type: "button", hidden: true, onclick: async (e) => {
        const button = e.currentTarget;
        if (await ask({ title: "Forget the trailer's WiFi?", yes: "Forget it", body: h("p", {}, "The heater will switch to its own WiFi.") })) {
          doing(button, () => put("/api/wifi", { forget: true }), "Forgotten");
        }
      },
    }, "Forget it");
    return h("form", {
      class: "card", onsubmit: async (e) => {
        e.preventDefault();
        const saved = await doing(e.submitter, () => put("/api/wifi", { network: name.value, password: password.value }));
        if (!saved) return;
        password.value = "";
        // With a working network to come back to, the new one is only tried (see /api/wifi).
        const now = await get("/api/wifi").catch(() => null);
        await ask({
          title: `Joining ${name.value}`, yes: "OK",
          body: now && now.trying
            ? [h("p", {}, `The heater tries ${name.value} and saves it once it joins. Put your phone on that network, then open `, h("a", { href: "http://batteryheater.local" }, "http://batteryheater.local"), ". The heater's screen shows its address too."),
              h("p", { class: "dim" }, `${now.lastChange}. This page shows the result.`)]
            : [h("p", {}, "The heater's own WiFi turns off while it tries. Put your phone on the trailer's WiFi, then open ", h("a", { href: "http://batteryheater.local" }, "http://batteryheater.local"), ". The heater's screen shows its address too."),
              h("p", { class: "dim" }, "If it can't join within 45 seconds, its own WiFi comes back.")],
        });
      },
    }, h("h2", {}, "Join the trailer's WiFi"),
    h("button", { type: "button", onclick: (e) => look(e.currentTarget) }, "Look for networks"), list,
    h("label", { class: "field" }, "Network name", name), h("label", { class: "field" }, "Password", password),
    h("div", { class: "row" }, h("button", { class: "primary" }, "Join"), this.forget));
  },

  ownForm() {
    const name = h("input", { maxlength: 32, required: true, autocomplete: "off", autocapitalize: "none", spellcheck: "false", value: app.status ? app.status.wifi.ownName : "battery_heater" });
    const password = h("input", { type: "password", minlength: 8, maxlength: 63, autocomplete: "new-password", placeholder: "Leave empty to keep the current one" });
    return h("form", {
      class: "card", onsubmit: async (e) => {
        e.preventDefault();
        const button = e.submitter;
        if (!await ask({
          title: "Change the heater's own WiFi?", yes: "Change it",
          body: h("p", {}, `If you're connected to it now, you'll be disconnected. Rejoin "${name.value}"${password.value ? " with the new password. The heater restarts to apply it, and your browser will ask you to log in again with it" : ""}.`),
        })) return;
        if (await doing(button, () => put("/api/wifi", { ownName: name.value, ownPassword: password.value }), "Saved")) password.value = "";
      },
    }, h("h2", {}, "The heater's own WiFi and password"),
    h("p", { class: "dim" }, "This password is also the heater's login (user name admin) and its firmware update password. Changing it restarts the heater, which takes about 15 seconds with everything off, so updates from PlatformIO take the new one at once."),
    h("label", { class: "field" }, "Network name", name), h("label", { class: "field" }, "New password", password),
    h("button", { class: "primary" }, "Save"));
  },

  backup() {
    const file = h("input", { type: "file", accept: ".json,application/json", "aria-label": "Backup file" });
    return h("section", { class: "card" }, h("h2", {}, "Settings backup"),
      h("p", { class: "dim small" }, "Saves every setting, zone name, and probe place. WiFi names and passwords aren't included."),
      h("button", {
        onclick: (e) => doing(e.currentTarget, async () => {
          const data = await get("/api/backup");
          const link = h("a", { href: URL.createObjectURL(new Blob([JSON.stringify(data, null, 2)], { type: "application/json" })), download: `battery-heater-backup-${new Date().toISOString().slice(0, 10)}.json` });
          link.click();
          setTimeout(() => URL.revokeObjectURL(link.href), 10000);
        }),
      }, "Download a backup"),
      h("label", { class: "field" }, "Restore from a file", file),
      h("button", { onclick: (e) => this.restore(file, e.currentTarget) }, "Check this file"));
  },

  async restore(file, button) {
    if (!file.files[0]) return toast("Choose a backup file first", true);
    let backup;
    try {
      backup = JSON.parse(await file.files[0].text());
    } catch {
      return toast("That file isn't a battery heater backup", true);
    }
    const check = await doing(button, () => post("/api/restore", { backup, apply: false }));
    if (!check) return;
    const label = (key) => PLACES[key] || (key === "zones" ? "Zone" : key);
    const items = (list) => h("ul", {}, list.map((c) => h("li", {}, `${label(c.key)}: ${c.text}`)));
    if (!check.changes.length && !check.problems.length) return toast("This file matches the current settings");
    const go = await ask({
      title: check.changes.length ? `Restore ${check.changes.length} changes?` : "Nothing to restore", yes: check.changes.length ? "Restore" : "OK",
      body: [check.changes.length ? items(check.changes) : null,
        check.problems.length ? h("div", {}, h("strong", { class: "bad" }, "These will be skipped:"), items(check.problems)) : null].filter(Boolean),
    });
    if (go && check.changes.length) await doing(button, () => post("/api/restore", { backup, apply: true }), "Settings restored");
  },

  update() {
    const file = h("input", { type: "file", accept: ".bin", "aria-label": "Update file" });
    const meter = h("div", { style: "width:0" });
    const bar = h("div", { class: "meter", hidden: true }, meter);
    const button = h("button", { onclick: () => this.upload(file, button, bar, meter) }, "Install update");
    return h("section", { class: "card" }, h("h2", {}, "Update"),
      h("p", { class: "dim small" }, "Choose firmware.bin for the controller, or littlefs.bin for these web pages. Everything turns off during an update."),
      file, bar, button);
  },

  async upload(file, button, bar, meter) {
    const chosen = file.files[0];
    if (!chosen) return toast("Choose a file first", true);
    const part = /littlefs|spiffs/i.test(chosen.name) ? "ui" : /firmware/i.test(chosen.name) ? "firmware" : "";
    if (!part) return toast("The file must be firmware.bin or littlefs.bin", true);
    if (!await ask({ title: `Install ${chosen.name}?`, yes: "Install", body: h("p", {}, "Everything turns off, then the controller restarts. Don't turn off its power.") })) return;
    // Log in first, so the file isn't sent twice.
    try {
      await request("GET", "/api/login", undefined, "json", 120000);
    } catch (e) {
      return toast(e.message, true);
    }
    button.disabled = true;
    bar.hidden = false;
    const data = new FormData();
    data.append("file", chosen);
    // fetch can't report progress, so this uses the older way.
    const x = new XMLHttpRequest();
    const end = (text, isError) => { button.disabled = false; bar.hidden = true; toast(text, isError); };
    x.upload.onprogress = (e) => { meter.style.width = `${(e.loaded / e.total) * 100}%`; };
    x.onload = () => {
      let why = "";
      try { why = JSON.parse(x.responseText).error || ""; } catch { /* no details */ }
      if (x.status === 200) { end("Update installed. Restarting..."); setTimeout(() => location.reload(), 9000); } else end(why || "The update failed", true);
    };
    x.onerror = () => end("The connection dropped, so nothing was installed. Try again.", true);
    x.open("POST", `/api/update?part=${part}`);
    x.setRequestHeader("X-Battery-Heater", "1");
    x.send(data);
  },

  async restart() {
    if (!await ask({ title: "Restart the controller?", yes: "Restart", body: h("p", {}, "Heating and fans stop for a few seconds.") })) return;
    await doing(null, () => post("/api/restart"), "Restarting...");
  },
  async eraseHistory() {
    if (!await ask({
      title: "Erase the history?", yes: "Erase history", danger: true, typed: "ERASE",
      body: h("p", {}, "This erases the temperature and power graphs, the energy for every hour and day, the energy totals, and the event log. Settings, probe places, and WiFi are kept. Heating and fans stop for a few seconds while it restarts."),
    })) return;
    await doing(null, () => post("/api/recordings/erase", { confirm: "ERASE" }), "Erasing and restarting...");
  },
  async factoryReset() {
    if (!await ask({
      title: "Erase all settings?", yes: "Erase everything", danger: true, typed: "ERASE",
      body: h("p", {}, "This erases every setting, probe place, WiFi name, and password. Everything stays off until it's set up again. The logs and energy totals are kept."),
    })) return;
    await doing(null, () => post("/api/factory-reset", { confirm: "ERASE" }), "Erasing. The heater's WiFi will come back without a password.");
  },
};
