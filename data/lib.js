// Small helpers shared by every page.
"use strict";

// Material Icons (Apache 2.0), drawn inline so nothing loads from the internet.
const ICONS = {
  home: "M10 20v-6h4v6h5v-8h3L12 3 2 12h3v8z",
  chart: "M3.500 18.490l6-6.010 4 4L22 6.920l-1.410-1.410-7.090 7.970-4-4L2 16.990z",
  bolt: "M11 21h-1l1-7H7.500c-.58 0-.57-.32-.38-.66.19-.34.05-.08.07-.12C8.480 10.940 10.420 7.540 13 3h1l-1 7h3.500c.49 0 .56.33.47.51l-.07.15C12.960 17.550 11 21 11 21z",
  tune: "M3 17v2h6v-2H3zM3 5v2h10V5H3zm10 16v-2h8v-2h-8v-2h-2v6h2zM7 9v2H3v2h4v2h2V9H7zm14 4v-2H11v2h10zm-6-4h2V7h4V5h-4V3h-2v6z",
  probe: "M15 13V5c0-1.660-1.340-3-3-3S9 3.340 9 5v8c-1.210.91-2 2.370-2 4 0 2.760 2.240 5 5 5s5-2.240 5-5c0-1.630-.79-3.090-2-4zm-4-8c0-.55.45-1 1-1s1 .45 1 1v6h-2V5z",
  battery: "M15.670 4H14V2h-4v2H8.330C7.600 4 7 4.600 7 5.330v15.330C7 21.400 7.600 22 8.330 22h7.330c.74 0 1.340-.6 1.340-1.330V5.330C17 4.600 16.400 4 15.670 4z",
  play: "M8 5v14l11-7z",
  list: "M3 13h2v-2H3v2zm0 4h2v-2H3v2zm0-8h2V7H3v2zm4 4h14v-2H7v2zm0 4h14v-2H7v2zM7 7v2h14V7H7z",
  wifi: "M1 9l2 2c4.970-4.970 13.030-4.970 18 0l2-2C16.930 2.930 7.080 2.930 1 9zm8 8l3 3 3-3c-1.650-1.660-4.340-1.660-6 0zm-4-4l2 2c2.760-2.760 7.240-2.760 10 0l2-2C15.140 9.140 8.870 9.140 5 13z",
  more: "M3 18h18v-2H3v2zm0-5h18v-2H3v2zm0-7v2h18V6H3z",
  warning: "M1 21h22L12 2 1 21zm12-3h-2v-2h2v2zm0-4h-2v-4h2v4z",
  urgent: "M12 2C6.480 2 2 6.480 2 12s4.480 10 10 10 10-4.480 10-10S17.520 2 12 2zm1 15h-2v-2h2v2zm0-4h-2V7h2v6z",
};

const SVG = "http://www.w3.org/2000/svg";
function svg(tag, attributes = {}, text) {
  const e = document.createElementNS(SVG, tag);
  for (const [k, v] of Object.entries(attributes)) e.setAttribute(k, v);
  if (text !== undefined) e.textContent = text;
  return e;
}
function icon(name) {
  const e = svg("svg", { viewBox: "0 0 24 24", class: "icon", "aria-hidden": "true" });
  e.append(svg("path", { d: ICONS[name] }));
  return e;
}

// h("p", {class: "dim", onclick: fn}, "text", otherElement). Text is never read as HTML.
function h(tag, options = {}, ...children) {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(options || {})) {
    if (v === undefined || v === null || v === false) continue;
    if (k.startsWith("on")) e[k] = v;
    else if (k === "value") e.value = v;
    else e.setAttribute(k, v === true ? "" : v);
  }
  e.append(...children.flat(Infinity).filter((c) => c !== null && c !== undefined && c !== false));
  return e;
}

// Changes an element's content to match, reusing what's already there. A button keeps
// its focus, and a press isn't lost because a number beside it changed.
function show(element, ...children) {
  matchChildren(element, h("div", {}, ...children));
}
function matchChildren(old, next) {
  const before = [...old.childNodes], after = [...next.childNodes];
  after.forEach((n, i) => {
    const o = before[i];
    if (!o) old.append(n);
    else if (o.nodeName !== n.nodeName || (o.id || "") !== (n.id || "")) o.replaceWith(n);
    else matchNode(o, n);
  });
  before.slice(after.length).forEach((o) => o.remove());
}
const HANDLERS = ["onclick", "onchange", "oninput"];
function matchNode(o, n) {
  if (o.nodeType === Node.TEXT_NODE) {
    if (o.data !== n.data) o.data = n.data;
    return;
  }
  for (const { name } of [...o.attributes]) {
    // An opened section stays open, and a button being worked on stays blocked.
    if (!n.hasAttribute(name) && name !== "open" && name !== "disabled") o.removeAttribute(name);
  }
  for (const { name, value } of [...n.attributes]) if (o.getAttribute(name) !== value) o.setAttribute(name, value);
  for (const k of HANDLERS) o[k] = n[k];
  matchChildren(o, n);
  if (o.nodeName === "SELECT") o.value = n.value;
}

const $ = (id) => document.getElementById(id);

// ---- talking to the controller ----

// A change may need the device password. The browser then asks for it (user name admin) while
// the request waits, so changes get longer to answer.
async function request(method, path, body, type = "json", wait = type === "text" ? 30000 : method === "GET" ? 8000 : 120000) {
  const stop = new AbortController();
  const timer = setTimeout(() => stop.abort(), wait);
  let reply;
  try {
    reply = await fetch(path, {
      method,
      signal: stop.signal,
      headers: body === undefined ? {} : { "Content-Type": "application/json" },
      body: body === undefined ? undefined : JSON.stringify(body),
    });
    if (reply.ok) return await reply[type]();
  } catch {
    const e = new Error("Can't reach the controller. Check your WiFi.");
    e.offline = true;
    throw e;
  } finally {
    clearTimeout(timer);
  }
  const data = await reply.json().catch(() => ({}));
  if (reply.status === 401) data.error = "That needs the heater's password. User name: admin";
  const e = new Error(data.error || `The controller answered with error ${reply.status}`);
  e.data = data;
  throw e;
}
const get = (path) => request("GET", path);
const getText = (path) => request("GET", path, undefined, "text");
const post = (path, body = {}) => request("POST", path, body);
const put = (path, body) => request("PUT", path, body);

// Stopping is safe to ask for twice, so a lost request is sent again instead of waited for.
async function stopTests() {
  for (let tries = 4; ; tries--) {
    try {
      return await request("POST", "/api/outputs/stop", {}, "json", 2500);
    } catch (e) {
      if (!e.offline || tries <= 1) throw e;
    }
  }
}

// Runs something a button started. Shows the result, and blocks double presses.
async function doing(button, work, message) {
  if (button) button.disabled = true;
  const slow = setTimeout(() => toast("Still waiting for the controller..."), 1500);
  try {
    const result = await work();
    clearTimeout(slow);
    if (message) toast(message);
    return result;
  } catch (e) {
    clearTimeout(slow);
    toast(e.message, true);
  } finally {
    if (button) button.disabled = false;
  }
}

let toastTimer;
function toast(text, isError = false) {
  const t = $("toast");
  t.textContent = text;
  t.className = isError ? "error" : "";
  t.hidden = false;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => { t.hidden = true; }, isError ? 7000 : 3500);
}

// Asks before something important. Resolves to true or false.
function ask({ title, body, yes, danger, typed }) {
  const d = $("dialog");
  return new Promise((resolve) => {
    const confirmButton = h("button", { class: danger ? "danger" : "primary", value: "yes", disabled: !!typed }, yes);
    const input = typed && h("input", {
      "aria-label": `Type ${typed} to confirm`, autocomplete: "off", autocapitalize: "characters",
      oninput: () => { confirmButton.disabled = input.value !== typed; },
    });
    d.replaceChildren(h("form", { method: "dialog", class: "stack" },
      h("h2", {}, title), ...[body].flat(), typed && h("p", {}, "Type ", h("strong", {}, typed), " to confirm."), input || null,
      h("div", { class: "row" }, confirmButton, h("button", { value: "no", formnovalidate: true }, "Cancel"))));
    d.returnValue = "no";
    d.onclose = () => resolve(d.returnValue === "yes");
    d.showModal();
  });
}

// One choice out of a few. `current` is a value from `options`, a list of [value, label].
function choice(label, options, current, onPick) {
  return h("div", { class: "choice", role: "group", "aria-label": label },
    options.map(([value, text]) => h("button", {
      type: "button", "aria-pressed": String(value === current), onclick: (e) => onPick(value, e.currentTarget),
    }, text)));
}

// A drop-down for the time a graph covers.
const RANGES = {
  "30m": ["30 minutes", 1800, 180], "1h": ["1 hour", 3600, 180], "3h": ["3 hours", 10800, 180], "6h": ["6 hours", 21600, 360],
  "12h": ["12 hours", 43200, 540], "24h": ["24 hours", 86400, 900], "48h": ["2 days", 172800, 1800], "7d": ["7 days", 604800, 5400],
  "14d": ["14 days", 1209600, 10800], "30d": ["30 days"], "1y": ["1 year"],
};  // name, seconds, and the longest space between readings (seconds) that still counts as unbroken
// Each page's time range is kept in this browser. Storage can be blocked, for example in a private window.
function savedRange(page, otherwise) {
  try {
    const key = localStorage.getItem(`range-${page}`);
    return RANGES[key] ? key : otherwise;
  } catch (e) {
    return otherwise;
  }
}

function saveRange(page, key) {
  try { localStorage.setItem(`range-${page}`, key); } catch (e) { /* it just won't be remembered */ }
}

function rangePicker(page, keys, current, onPick) {
  const pick = (key) => { saveRange(page, key); onPick(key); };
  return h("select", { class: "range", "aria-label": "Time range", onchange: (e) => pick(e.currentTarget.value) },
    keys.map((k) => h("option", { value: k, selected: k === current }, RANGES[k][0])));
}

// ---- wording ----

const temp = (f, digits = 0) => (f === null || f === undefined ? "--" : `${Number(f).toFixed(digits)}°`);
const signed = (f) => `${f > 0 ? "+" : f < 0 ? "−" : ""}${Math.abs(f).toFixed(1)}°`;
const fixed = (v, digits) => (v === null || v === undefined ? "--" : Number(v).toFixed(digits));

function duration(seconds) {
  const s = Math.max(0, Math.round(seconds));
  if (s < 60) return `${s} s`;
  if (s < 3600) return s % 60 && s < 600 ? `${Math.floor(s / 60)} min ${s % 60} s` : `${Math.round(s / 60)} min`;
  if (s < 86400) return `${Math.floor(s / 3600)} h ${Math.round((s % 3600) / 60)} min`;
  return `${Math.floor(s / 86400)} d ${Math.round((s % 86400) / 3600)} h`;
}
function clock(epoch) {
  if (!epoch) return "time not known";
  const d = new Date(epoch * 1000);
  const time = d.toLocaleTimeString([], { hour: "numeric", minute: "2-digit" });
  return d.toDateString() === new Date().toDateString() ? time
    : `${d.toLocaleDateString([], { month: "short", day: "numeric" })}, ${time}`;
}

// Batteries are named by zone and position, both counted from 0 here: (0, 1) is "1-2".
const batteryNumber = (zone, position) => `${zone + 1}-${position + 1}`;
const PLACES = {
  p1: "Plate 1", p2: "Plate 2", p3: "Plate 3", p4: "Plate 4",
  b1: "Battery 1-1", b2: "Battery 1-2", b3: "Battery 2-1", b4: "Battery 2-2",
  b5: "Battery 3-1", b6: "Battery 3-2", b7: "Battery 4-1", b8: "Battery 4-2",
  airA: "Box A air", airB: "Box B air",
};
const OUTPUTS = { z1: "Zone 1", z2: "Zone 2", z3: "Zone 3", z4: "Zone 4", fan1: "Fan 1", fan2: "Fan 2", buzzer: "Buzzer", spare: "Spare output" };

// CSV text to a list of {column: number or null}.
function parseCsv(text) {
  const [head, ...lines] = text.trim().split("\n");
  const names = head.split(",");
  return lines.filter(Boolean).map((line) => {
    const cells = line.split(",");
    return Object.fromEntries(names.map((n, i) => [n, cells[i] === "" || cells[i] === undefined ? null : Number(cells[i])]));
  });
}
