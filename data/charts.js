// The two kinds of graph, drawn as SVG. Both redraw to fit the screen, and show exact
// values where you point, touch, or use the arrow keys.
"use strict";

const charts = (() => {
  const LEFT = 38, RIGHT = 8, TOP = 8, BOTTOM = 22;

  // About `count` round numbers covering low to high.
  function ticks(low, high, count) {
    const rough = (high - low) / count || 1;
    const power = 10 ** Math.floor(Math.log10(rough));
    const step = [1, 2, 5, 10].map((m) => m * power).find((s) => s >= rough);
    const list = [];
    for (let v = Math.ceil(low / step - 1e-9) * step; v <= high + step * 1e-6; v += step) list.push(Number(v.toFixed(6)));
    return list;
  }

  function timeTicks(from, to, width) {
    const HOURS = [1 / 12, 1 / 6, 1 / 4, 1 / 2, 1, 2, 3, 6, 12, 24, 48, 96, 168];
    const step = (HOURS.find((x) => ((to - from) / 3600 / x) * 62 < width) || 168) * 3600;
    const midnight = new Date(from * 1000).setHours(0, 0, 0, 0) / 1000;
    const list = [];
    for (let t = midnight; t <= to; t += step) if (t >= from) list.push(t);
    return list.map((t) => [t, new Date(t * 1000).toLocaleString([], step < 86400
      ? (step < 3600 ? { hour: "numeric", minute: "2-digit" } : { hour: "numeric" }) : { month: "short", day: "numeric" })]);
  }

  // Sets up the drawing area, redrawing, and the box that shows exact values.
  function frame(label, height, draw) {
    const tip = h("div", { class: "tip", hidden: true });
    const drawing = svg("svg", { height, role: "img", "aria-label": label, tabindex: 0 });
    const root = h("div", { class: "chart" }, drawing, tip);
    let picture = null, at = -1;

    function redraw() {
      const width = root.clientWidth;
      if (!width) return;
      drawing.replaceChildren();
      drawing.setAttribute("viewBox", `0 0 ${width} ${height}`);
      picture = draw(drawing, width, height);
      hide();
    }
    function hide() {
      at = -1;
      tip.hidden = true;
      if (picture) picture.mark(-1);
    }
    function point(index) {
      if (!picture || !picture.count) return;
      at = Math.max(0, Math.min(picture.count - 1, index));
      const x = picture.mark(at);
      tip.replaceChildren(...picture.describe(at));
      tip.hidden = false;
      const room = root.clientWidth - tip.offsetWidth;
      const beside = x + 14 > room ? x - tip.offsetWidth - 14 : x + 14;
      tip.style.left = `${Math.max(0, Math.min(room, beside))}px`;
    }
    const follow = (e) => {
      if (picture) point(picture.nearest(e.clientX - drawing.getBoundingClientRect().left));
    };
    drawing.onpointermove = drawing.onpointerdown = follow;
    drawing.onpointerleave = drawing.onblur = hide;
    drawing.onkeydown = (e) => {
      const step = { ArrowLeft: -1, ArrowRight: 1 }[e.key];
      if (!step) return;
      e.preventDefault();
      point(at < 0 ? (step > 0 ? 0 : Infinity) : at + step);
    };
    new ResizeObserver(redraw).observe(root);
    return root;
  }

  function yAxis(out, low, high, y, width, unit) {
    for (const v of ticks(low, high, 4)) {
      out.append(svg("line", { class: "gridline", x1: LEFT, x2: width - RIGHT, y1: y(v), y2: y(v) }),
        svg("text", { x: LEFT - 6, y: y(v) + 4, "text-anchor": "end" }, `${v}${unit}`));
    }
  }

  const tipRow = (color, name, value, line) => h("div", {},
    h("span", {}, h("span", { class: line ? "swatch line" : "swatch", style: `background:${color}` }), name),
    h("strong", { class: "num" }, value));

  // rows: [{time, ...}]. series: [{key, name, color, dashed}]. duty: a 0-100 column drawn as a strip.
  function lines({ label, rows, series, duty, dutyName, from, to, gap, height: tall = 190, unit = "°", digits = 1, least = 2 }) {
    const values = rows.flatMap((r) => series.map((s) => r[s.key]).filter((v) => v !== null && v !== undefined));
    if (!values.length) return h("p", { class: "dim" }, "Nothing recorded in this time.");
    const spare = Math.max(least, (Math.max(...values) - Math.min(...values)) * 0.08);
    const low = Math.min(...values) - spare, high = Math.max(...values) + spare;
    const strip = duty ? 12 : 0;

    return frame(label, tall + strip, (out, width, height) => {
      const bottom = height - BOTTOM - strip;
      const x = (t) => LEFT + ((t - from) / (to - from)) * (width - LEFT - RIGHT);
      const y = (v) => bottom - ((v - low) / (high - low)) * (bottom - TOP);
      yAxis(out, low, high, y, width, unit);
      for (const [t, text] of timeTicks(from, to, width - LEFT)) {
        if (x(t) < LEFT + 8 || x(t) > width - 22) continue;
        out.append(svg("text", { x: x(t), y: height - 5, "text-anchor": "middle" }, text));
      }
      if (duty) {
        out.append(svg("rect", { x: LEFT, y: bottom + 4, width: width - LEFT - RIGHT, height: 6, fill: "var(--raised)", rx: 2 }));
        rows.forEach((r, i) => {
          if (!r[duty]) return;
          const next = rows[i + 1];
          const end = next && next.time - r.time <= gap ? next.time : r.time + gap / 3;
          const x1 = Math.max(LEFT, x(r.time)), x2 = Math.min(width - RIGHT, x(end));
          out.append(svg("rect", { x: x1, y: bottom + 4, width: Math.max(1, x2 - x1), height: 6, fill: "var(--heat)", opacity: 0.35 + r[duty] / 154 }));
        });
      }
      for (const s of series) {
        let path = "", last = null;
        for (const r of rows) {
          if (r[s.key] === null || r[s.key] === undefined) { last = null; continue; }
          path += `${last === null || r.time - last > gap ? "M" : "L"}${x(r.time).toFixed(1)} ${y(r[s.key]).toFixed(1)}`;
          last = r.time;
        }
        out.append(svg("path", { d: path, fill: "none", stroke: s.color, "stroke-width": 2, "stroke-linejoin": "round", "stroke-linecap": "round", "stroke-dasharray": s.dashed ? "2 5" : "none" }));
      }
      const cursor = svg("g");
      out.append(cursor);
      return {
        count: rows.length,
        nearest: (px) => {
          let best = 0;
          rows.forEach((r, i) => { if (Math.abs(x(r.time) - px) < Math.abs(x(rows[best].time) - px)) best = i; });
          return best;
        },
        mark: (i) => {
          cursor.replaceChildren();
          if (i < 0) return 0;
          const px = x(rows[i].time);
          cursor.append(svg("line", { class: "axis", x1: px, x2: px, y1: TOP, y2: bottom }));
          for (const s of series) {
            if (rows[i][s.key] === null || s.dashed) continue;
            cursor.append(svg("circle", { cx: px, cy: y(rows[i][s.key]), r: 4, fill: s.color, stroke: "var(--card)", "stroke-width": 2 }));
          }
          return px;
        },
        describe: (i) => [
          h("strong", {}, clock(rows[i].time)),
          ...series.map((s) => tipRow(s.color, s.name, rows[i][s.key] === null || rows[i][s.key] === undefined ? "--" : `${rows[i][s.key].toFixed(digits)}${unit}`, true)),
          ...(duty ? [tipRow("var(--heat)", dutyName, `${rows[i][duty] ?? 0}%`)] : []),
        ],
      };
    });
  }

  // rows: [{time, ...}], one per bar. series are stacked from the bottom.
  function bars({ label, rows, series, unit, title, axisLabel }) {
    const totals = rows.map((r) => series.reduce((sum, s) => sum + (r[s.key] || 0), 0));
    const high = Math.max(...totals, 0);
    if (!high) return h("p", { class: "dim" }, "Nothing recorded in this time.");
    const top = high * 1.05;

    return frame(label, 240, (out, width, height) => {
      const bottom = height - BOTTOM;
      const slot = (width - LEFT - RIGHT) / rows.length;
      const thick = Math.min(28, Math.max(1, slot - (slot > 6 ? 2 : 0)));
      const x = (i) => LEFT + slot * (i + 0.5);
      const y = (v) => bottom - (v / top) * (bottom - TOP);
      yAxis(out, 0, top, y, width, "");
      const every = Math.ceil(64 / slot);
      rows.forEach((r, i) => {
        if (i % every === 0 && x(i) > LEFT + 12 && x(i) < width - 20) {
          out.append(svg("text", { x: x(i), y: height - 5, "text-anchor": "middle" }, axisLabel(r)));
        }
        let sum = 0;
        for (const s of series) {
          const v = r[s.key] || 0;
          const tall = y(sum) - y(sum + v);
          sum += v;
          if (tall < 0.3) continue;
          const space = tall > 4 && slot > 6 ? 1.5 : 0;  // keeps neighbors apart
          out.append(svg("rect", { x: x(i) - thick / 2, y: y(sum) + space, width: thick, height: tall - space, fill: s.color, rx: slot > 6 ? 2 : 0 }));
        }
      });
      out.append(svg("line", { class: "axis", x1: LEFT, x2: width - RIGHT, y1: bottom, y2: bottom }));
      const cursor = svg("rect", { y: TOP, height: bottom - TOP, width: slot, fill: "#fff", opacity: 0 });
      out.append(cursor);
      return {
        count: rows.length,
        nearest: (px) => Math.floor((px - LEFT) / slot),
        mark: (i) => {
          cursor.setAttribute("opacity", i < 0 ? 0 : 0.08);
          if (i >= 0) cursor.setAttribute("x", x(i) - slot / 2);
          return i < 0 ? 0 : x(i);
        },
        describe: (i) => [
          h("strong", {}, title(rows[i])),
          ...series.filter((s) => rows[i][s.key] > 0).map((s) => tipRow(s.color, s.name, `${rows[i][s.key].toFixed(2)} ${unit}`)),
          h("div", {}, h("span", {}, "Total"), h("strong", { class: "num" }, `${totals[i].toFixed(2)} ${unit}`)),
        ],
      };
    });
  }

  const legend = (series) => h("div", { class: "legend" }, series.map((s) =>
    h("span", {}, h("span", { class: s.line ? "swatch line" : "swatch", style: `background:${s.color}` }), s.name)));

  return { lines, bars, legend };
})();
