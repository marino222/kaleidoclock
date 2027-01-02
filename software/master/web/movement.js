// The "Movement" panel: how the hands move (createFeel) and which movements the
// clock picks from (createTiles). Both exist twice, for the transitions and for
// the choreographies. Motion moves the hands like the firmware.
const [createFeel, createTiles, Motion] = (() => {

const calm = () => matchMedia("(prefers-reduced-motion: reduce)").matches;
const clamp = (x, low, high) => Math.min(high, Math.max(low, x));

// --- The movement. A port of the firmware, which is the original. Change the
//     C++ first, then this. Names are the same as there ---

// digits.cpp, mechanical style: both hands in steps of 90 degrees.
// "--" = an unused dial, it rests at 225. Per digit 2 x 3 dials, row by row.
const DIGITS = ["12 32 02 02 01 03", "-- 22 -- 02 -- 00", "11 32 12 30 01 33", "11 32 11 02 11 03",
                "22 22 01 02 -- 00", "12 33 01 32 11 03", "12 33 01 32 01 03", "11 32 -- 02 -- 00",
                "12 32 12 32 01 03", "12 32 01 02 11 03"].map(d => d.split(" ").map(
                  dial => dial === "--" ? [225, 225] : [dial[0] * 90, dial[1] * 90]));

// The 24 dials of "HH:MM", row by row.
function digits(time) {
  const [hour, minute] = time.split(":").map(Number);
  const shown = [hour / 10 | 0, hour % 10, minute / 10 | 0, minute % 10];
  return Array.from({ length: 24 }, (_, i) => DIGITS[shown[i % 8 >> 1]][(i >> 3) * 2 + i % 2]);
}

// transitions.cpp: waveOrder(), lineShift(), plan(). transitions.h: LINE_DEG
const LINE_DEG = [45, 225];

function waveOrder(name, x, y) {
  return name === "right" ? x / 7 : Math.hypot(x - 3.5, y - 1) / Math.hypot(3.5, 1);
}

const lineShift = (name, x, y) => name === "wave" ? (x * -45 + y * -20) % 360 : 0;

// When the dial starts and how long it moves, then per hand: direction
// (0 = shortest, 1 = clockwise, -1 = against it) and extra turns.
function plan(name, x, y, durationMs) {
  let start = 0, ms = durationMs;
  if (name === "right" || name === "centre") {
    const own = Math.floor(Math.fround(durationMs * Math.fround(0.6)));
    start = Math.floor((durationMs - own) * waveOrder(name, x, y));
    ms = Math.min(own, durationMs - start);
  }
  return { start, ms, lines: name === "line" || name === "wave",
           turns: name === "direct" ? 0 : name === "wave" ? 2 : 1,
           direction: k => name === "direct" ? 0 : name === "oppose" && k === 1 ? -1 : 1 };
}

// choreographies.cpp. x and y on the 8 x 3 dials. A dial's first hand is the
// replica's hour hand: our hand 1, or hand 2 where a digit is "swapped" (digits.cpp).
const DANCES = ["waves", "circle", "spiral", "loom", "star"];
const GO_SHARE = 0.22, COLUMN_LAG = 400 / 30, CIRCLE_LAG = 10;
const SWAPPED = [0b111111, 0b001000, 0b001100, 0b101000, 0b001000, 0b001001, 0b001101, 0b001010, 0b001111, 0b001111];

function swapped(time, i) {
  const digit = +time.split(":").map(part => part.padStart(2, "0")).join("")[i % 8 >> 1];
  return SWAPPED[digit] >> ((i >> 3) * 2 + i % 2) & 1;
}

const whole = deg => (Math.round(deg) + 720) % 360;

function figure(name, x, y) {
  const middle = Math.atan2(3.5 - x, y - 1) * 180 / Math.PI;       // 0 = up, clockwise
  if (name === "waves") return [180, 0];
  if (name === "circle") { const away = 70 + 15 * waveOrder("centre", x, y); return [whole(middle - away), whole(middle + away)]; }
  if (name === "spiral") return [whole(middle), whole(middle)];
  if (name === "loom") return [90, y % 2 ? 90 : 270];
  const deg = x % 2 ? (y === 1 ? 315 : 225) : (y === 1 ? 45 : 135);
  return [deg, deg];
}

// The turn to the time: how far the first dial has turned when this one starts, the
// directions of the first and the second hand, extra turns.
function turnOf(name, x, y) {
  const circle = Math.max(0, Math.hypot(x - 3.5, y - 1) - .5) * CIRCLE_LAG;
  if (name === "waves") return [x * COLUMN_LAG, [1, 1], 1];
  if (name === "circle") return [circle, [1, -1], 1];
  if (name === "spiral") return [circle, [1, 1], 1];
  if (name === "loom") return [0, y === 2 ? [1, -1] : [-1, 1], 1];
  return [0, x % 2 ? [-1, 1] : [1, -1], 2];
}

// When every hand turns to the time. Every hand has the same speed: see choreographies.h.
function course(name, feel, to, toTime, durationMs, holdMs) {
  const goMs = Math.floor((durationMs - holdMs) * GO_SHARE), turnMs = durationMs - holdMs - goMs;
  const endMs = Math.floor(endingMs(feel, turnMs)), feelMs = turnMs - endMs;
  const rampMs = feelMs * (feel.speedup / 100 + brakeShare(feel)) / 2;
  let longest = 0;
  const dials = to.map((target, i) => {
    const x = i % 8, y = i >> 3, shape = figure(name, x, y), [lag, ways, turns] = turnOf(name, x, y);
    return target.map((deg, k) => {
      const part = k ^ swapped(toTime, i), travel = travelFor(ways[part], turns, shape[part], deg);
      const beyond = feel.ending === "swing" ? endingSize(feel, travel) : 0;
      longest = Math.max(longest, lag + Math.abs(travel) + beyond);
      return { from: shape[part], travel, lag, way: Math.abs(travel) + beyond };
    });
  });
  const perMs = longest / (feelMs - rampMs);
  for (const h of dials.flat()) {
    h.startMs = goMs + holdMs + Math.floor(h.lag / perMs);
    h.ownMs = Math.floor(h.way / perMs + rampMs) + endMs;
  }
  return { goMs, feelMs, dials };
}

// All 24 dials at `now` ms.
function dance(name, feel, from, to, toTime, now, durationMs, holdMs) {
  const { goMs, feelMs, dials } = course(name, feel, to, toTime, durationMs, holdMs);
  return dials.map((hands, i) => hands.map((hand, k) => {
    const ms = now - hand.startMs;
    if (ms < 0) {
      const travel = travelFor(0, 0, from[i][k], hand.from);
      return wrap(from[i][k] + travel * stepper(Math.min(1, now / goMs), travel));
    }
    return wrap(withFeel(feel, false, 0, hand.travel, 0, hand.from, to[i][k], ms, hand.ownMs, feelMs));
  }));
}

// Who moves from when to when, in ms of the whole movement: [start, duration], each
// one once. For the dots on the diagram.
function spans(name, feel, toTime, durationMs, holdMs) {
  const all = DANCES.includes(name)
    ? course(name, feel, digits(toTime), toTime, durationMs, holdMs).dials.flat().map(h => [h.startMs, h.ownMs])
    : Array.from({ length: 24 }, (_, i) => { const p = plan(name, i % 8, i >> 3, durationMs); return [p.start, p.ms]; });
  return [...new Map(all.map(s => [s.map(ms => Math.round(ms / 20)).join(), s])).values()];
}

// clock_animator.cpp: curves and endings
const easeInOut = p => p < 0.5 ? 4 * p * p * p : 1 - (-2 * p + 2) ** 3 / 2;
const stepper = (p, way) => {
  const share = Math.sqrt(Math.abs(way) / 180);
  if (p >= share) return 1;
  p /= share;
  return p < 0.5 ? 2 * p * p : 1 - 2 * (1 - p) ** 2;
};
const rampWay = x => x * x * x * (1 - x / 2);

function upAndDown(p, up, down) {
  const way = 1 - (up + down) / 2;
  if (p < up) return up * rampWay(p / up) / way;
  if (p <= 1 - down) return (p - up / 2) / way;
  return 1 - down * rampWay((1 - p) / down) / way;
}

const SWING_MS = 900, SWING_BEAT = 550, SWING_DECAY = 4.5, BOUNCE_MS = 790, BOUNCE1_MS = 450;

const endingMs = (feel, durationMs) => feel.ending === "smooth" ? 0
  : Math.min(feel.ending === "swing" ? SWING_MS : BOUNCE_MS, durationMs * 0.45);

const endingSize = (feel, way) => feel.ending === "smooth" ? 0 : Math.min(feel.size, Math.abs(way) * 0.25);

function endingAt(ending, x) {
  if (x >= 1) return 0;
  if (ending === "swing") {
    const t = x * SWING_MS / 1000, w = 2 * Math.PI * 1000 / SWING_BEAT;
    return Math.exp(-SWING_DECAY * t) * (Math.cos(w * t) + SWING_DECAY / w * Math.sin(w * t)) * (1 - x * x * x * x);
  }
  let t = x * BOUNCE_MS, ms = BOUNCE1_MS, size = 1;
  while (t > ms && size > 0.01) { t -= ms; ms /= 2; size /= 4; }
  const u = Math.min(t / ms, 1);
  return -size * 4 * u * (1 - u);
}

const wrap = deg => (deg % 360 + 360) % 360;
const shortest = deg => wrap(deg) > 180 ? wrap(deg) - 360 : wrap(deg);

function travelFor(direction, turns, from, to) {
  const cw = wrap(to - from), ccw = cw > 0 ? cw - 360 : 0, turn = 360 * turns;
  if (direction > 0) return cw + turn;
  if (direction < 0) return ccw - turn;
  return cw <= 180 ? cw + turn : ccw - turn;
}

const brakeShare = feel => feel.ending === "bounce" ? 0 : feel.brake / 100;
// share: of the time that the percents of feel count from (Motion::feelMs).
const feelWay = (feel, p, share = 1) => upAndDown(p, feel.speedup / 100 * share, brakeShare(feel) * share);

const JOIN_TIME = 0.35;

function lineUp(feel, turn, line, from, to, p) {
  let beside = 0;
  if (p < JOIN_TIME) beside = shortest(from - line) * (1 - easeInOut(p / JOIN_TIME));
  if (p > 1 - JOIN_TIME) beside = shortest(to - line) * easeInOut((p - 1 + JOIN_TIME) / JOIN_TIME);
  return line + turn * feelWay(feel, p) + beside;
}

// withFeel(): one hand at `ms` of its segment of `total` ms.
function withFeel(feel, lines, turn, travel, line, from, to, ms, total, feelMs) {
  if (ms >= total) return to;
  const way = lines ? turn : travel;
  const size = endingSize(feel, way) * (way < 0 ? -1 : 1);
  const wayMs = total - endingMs(feel, total);
  if (ms >= wayMs) return to + size * endingAt(feel.ending, (ms - wayMs) / (total - wayMs));
  const beyond = feel.ending === "swing" ? size : 0;
  if (lines) return lineUp(feel, turn, line, from, to + beyond, ms / wayMs);
  return from + (travel + beyond) * feelWay(feel, ms / wayMs, feelMs ? feelMs / wayMs : 1);
}

// The 24 dials at x01 (0..1) of the change from fromTime to toTime ("10:42").
// feel: {speedup, brake, ending, size}. holdMs: the pause of a choreography.
// Returns [deg of hand 1, of hand 2].
function angles(name, feel, fromTime, toTime, x01, durationMs, holdMs) {
  const from = digits(fromTime), to = digits(toTime), now = x01 * durationMs;
  if (DANCES.includes(name)) return dance(name, feel, from, to, toTime, now, durationMs, holdMs);
  return from.map((dial, i) => {
    const x = i % 8, y = i >> 3, p = plan(name, x, y, durationMs), ms = now - p.start;
    return dial.map((deg, k) => {
      if (ms < 0) return deg;
      const direction = p.direction(k), target = to[i][k];
      return wrap(withFeel(feel, p.lines, 360 * p.turns * (direction || 1),
                           p.lines ? 0 : travelFor(direction, p.turns, deg, target),
                           LINE_DEG[k] + lineShift(name, x, y), deg, target, ms, p.ms));
    });
  });
}

const motion = { digits, figure, swapped, waveOrder, lineShift, plan, feelWay, endingMs, endingAt, angles, spans, isDance: name => DANCES.includes(name) };

// --- How the hands move ---

// The two kinds of movement: finished styles, the limits of the duration, and how
// long the hands turn to the time, in ms. The curve is for that part.
const KINDS = {
transitions: { min: 3, max: 20, maxRamps: 100, turnMs: v => v.duration * 1000, styles: [
  ["Calm",    { duration: 14, speedup: 50, brake: 50, ending: "smooth" }],
  ["Even",    { duration: 8,  speedup: 10, brake: 10, ending: "smooth" }],
  ["Brisk",   { duration: 4,  speedup: 20, brake: 40, ending: "swing",  size: 6 }],
  ["Playful", { duration: 6,  speedup: 60, brake: 0,  ending: "bounce", size: 12 }]] },
choreographies: { min: 12, max: 45, maxRamps: 50, turnMs: v => (v.duration - v.hold) * 1000 * (1 - GO_SHARE), styles: [
  ["Original", { duration: 35, hold: 1, speedup: 15, brake: 15, ending: "smooth" }],
  ["Calm",     { duration: 45, hold: 3, speedup: 25, brake: 25, ending: "smooth" }],
  ["Brisk",    { duration: 20, hold: 1, speedup: 15, brake: 20, ending: "swing",  size: 6 }],
  ["Playful",  { duration: 24, hold: 1, speedup: 25, brake: 0,  ending: "bounce", size: 12 }]] } };
const ENDINGS = [["smooth", "Smooth"], ["swing", "Swing past"], ["bounce", "Bounce"]];
const TURN = 360;        // the diagram shows a hand that turns once
const STEP = 5;          // percent

const seconds = s => `${Math.round(s * 10) / 10} s`;

function element(tag, props, ...children) {
  const e = document.createElement(tag);
  for (const [key, value] of Object.entries(props)) e.setAttribute(key, value);
  e.append(...children);
  return e;
}

// A row of buttons of which one is marked, as in style.css.
function choice(label, options, pick) {
  const box = element("div", { class: "choice", role: "radiogroup", "aria-label": label });
  for (const [value, text] of options) {
    const b = element("button", { type: "button", role: "radio" }, text);
    b.onclick = () => pick(value);
    box.append(b);
  }
  return { box, mark: value => options.forEach((o, i) => box.children[i].setAttribute("aria-checked", o[0] === value)) };
}

// The speed of a hand at `ms` of `total`, in degrees per second. Below 0: backwards.
function speed(v, total, ms) {
  const wayMs = total - endingMs(v, total);
  const size = endingSize(v, TURN);
  if (ms >= wayMs) {
    const span = total - wayMs;
    if (!span) return 0;
    const a = clamp((ms - wayMs) / span, 0, 0.999), b = a + 0.001;
    return size * (endingAt(v.ending, b) - endingAt(v.ending, a)) / (0.001 * span / 1000);
  }
  const p = ms / wayMs, up = v.speedup / 100, down = brakeShare(v);
  const x = p < up ? p / up : p > 1 - down ? (1 - p) / down : 1;
  const top = (TURN + (v.ending === "swing" ? size : 0)) / (1 - (up + down) / 2) / (wayMs / 1000);
  return top * x * x * (3 - 2 * x);
}

// kind: a key of KINDS.
function createFeel(root, kind, onChange) {
  const { min, max, maxRamps, turnMs, styles: STYLES } = KINDS[kind], dances = kind === "choreographies";
  const v = { duration: dances ? 35 : 8, hold: 1, speedup: 10, brake: 10, ending: "smooth", size: 6 };
  let mine = {}, before = null;   // changed here, and not yet reported
  let held = false;               // a finger or mouse is on a control
  let later = {};                 // what set() brought meanwhile
  let low = 0, high = 1;          // speeds at the bottom and the top of the diagram
  let frame = 0;
  let running = null;             // {name, time, from, total}: what the clock does now
  let shownName = "";             // the choreography on the diagram. "": the diagram is for all

  const styles = choice("Finished styles", STYLES.map(([name]) => [name, name]),
                        name => { change(STYLES.find(s => s[0] === name)[1]); commit(); });
  const endings = choice("Ending", ENDINGS, ending => { change({ ending }); commit(); });

  const NS = "http://www.w3.org/2000/svg";
  const svg = document.createElementNS(NS, "svg");
  svg.setAttribute("viewBox", "0 0 1000 1000");
  svg.setAttribute("preserveAspectRatio", "none");
  svg.setAttribute("aria-hidden", "true");
  svg.innerHTML = '<path class="mv-area"/><path class="mv-zero"/><path class="mv-line"/>';
  const [area, zero, line] = svg.children;
  const handle = label => element("div", { class: "mv-handle", role: "slider", tabindex: 0, "aria-label": label });
  const handles = { speedup: handle("Speeding up"), brake: handle("Braking") };
  const dots = element("div", { class: "mv-dots" });
  const plot = element("div", { class: "mv-plot" }, svg, dots, handles.speedup, handles.brake);
  const upText = element("span", {}), brakeText = element("span", {});
  const end = element("span", {});
  const chart = element("div", { class: "mv-chart" },
    element("div", { class: "mv-words" }, upText, brakeText), plot,
    element("div", { class: "mv-words" }, element("span", {}, "0 s"), element("span", {}, dances ? "the turn to the time" : "speed over time"), end));

  function slider(key, title, min, max, unit) {
    const out = element("output", {});
    const input = element("input", { type: "range", id: `mv-${kind}-${key}`, min, max });
    const box = element("div", {}, element("label", { class: "slider", for: input.id }, element("span", {}, title), out), input);
    input.oninput = () => change({ [key]: +input.value });
    input.onchange = commit;
    input.onpointerdown = () => { held = true; };
    input.onpointerup = input.onpointercancel = commit;
    return { box, show() {
      input.value = v[key];
      input.style.setProperty("--part", (v[key] - min) / (max - min) * 100 + "%");
      out.textContent = v[key] + unit;
    } };
  }
  const duration = slider("duration", "Duration", min, max, " s");
  const hold = slider("hold", "Pause on the figure", 0, 5, " s");
  const size = slider("size", "How far", 3, 20, "°");

  root.classList.add("mv-feel");
  root.replaceChildren(styles.box, chart, duration.box, ...(dances ? [hold.box] : []),
                       element("span", { class: "field" }, "Ending"), endings.box, size.box);

  function change(values) {
    before ||= { ...v };
    Object.assign(v, values);
    Object.assign(mine, values);
    paint();
  }

  // Reports what really changed, once per release.
  function commit() {
    held = false;
    const changed = Object.fromEntries(Object.entries(mine).filter(([key, value]) => before[key] !== value));
    Object.assign(v, later, mine);
    mine = {}; later = {}; before = null;
    paint();
    if (Object.keys(changed).length) onChange(changed);
  }

  const wayMs = () => turnMs(v) - endingMs(v, turnMs(v));
  const left = ms => ms / turnMs(v) * 100;                            // percent of the width
  const top = s => (high - s) / (high - low) * 100;                   // percent of the height
  const place = (e, ms, s) => { e.style.left = left(ms) + "%"; e.style.top = top(s) + "%"; };

  function paint() {
    const total = turnMs(v), way = wayMs(), up = v.speedup / 100, down = brakeShare(v);
    // Sampled: the corners of the way exactly, then the ending densely.
    const times = [];
    for (let i = 0; i <= 20; i++) times.push(way * up * i / 20, way * (up + (1 - up - down) * i / 20), way * (1 - down + down * i / 20));
    times[times.length - 1] = way - 0.01;
    if (total > way) for (let i = 0; i <= 120; i++) times.push(way + (total - way) * i / 120);
    const points = times.sort((a, b) => a - b).map(ms => [ms, speed(v, total, Math.min(ms, total - 0.01))]);
    points.push([total, 0]);
    const plateau = speed(v, total, way * (up + 1 - down) / 2);
    low = Math.min(-0.12 * plateau, ...points.map(p => p[1] * 1.08));
    high = Math.max(plateau * 1.22, ...points.map(p => p[1] * 1.08));
    const d = points.map(([ms, s]) => `${(left(ms) * 10).toFixed(1)} ${(top(s) * 10).toFixed(1)}`).join("L");
    const base = (top(0) * 10).toFixed(1);
    line.setAttribute("d", "M" + d);
    area.setAttribute("d", `M0 ${base}L${d}L1000 ${base}Z`);
    zero.setAttribute("d", `M0 ${base}H1000`);

    const corners = { speedup: way * up, brake: way * (1 - down) };
    for (const [key, h] of Object.entries(handles)) {
      const s = way * v[key] / 100 / 1000;
      place(h, corners[key], plateau);
      h.setAttribute("aria-valuemin", 0);
      h.setAttribute("aria-valuemax", v.ending === "bounce" ? maxRamps : maxRamps - v[key === "brake" ? "speedup" : "brake"]);
      h.setAttribute("aria-valuenow", v[key]);
      h.setAttribute("aria-valuetext", `${h.getAttribute("aria-label")}: ${seconds(s)}`);
    }
    handles.brake.hidden = v.ending === "bounce";
    upText.textContent = `speeds up ${seconds(way * up / 1000)}`;
    brakeText.textContent = v.ending === "bounce" ? "no braking" : `brakes ${seconds(way * down / 1000)}`;
    end.textContent = seconds(total / 1000);
    styles.mark(STYLES.find(([, s]) => Object.keys(s).every(
      key => (key === "size" && s.ending === "smooth") || s[key] === v[key]))?.[0]);
    endings.mark(v.ending);
    duration.show();
    hold.show();
    size.show();
    size.box.hidden = v.ending === "smooth";
  }

  // A handle to a percentage. With bounce there is no braking, so a long
  // speeding up shortens the stored braking: both together stay within maxRamps.
  function moveTo(key, percent) {
    const other = key === "speedup" ? "brake" : "speedup";
    const bounce = v.ending === "bounce";
    const value = clamp(Math.round(percent / STEP) * STEP, 0, bounce ? maxRamps : maxRamps - v[other]);
    change(bounce && value + v.brake > maxRamps ? { [key]: value, brake: maxRamps - value } : { [key]: value });
  }

  let drag = null;
  for (const [key, h] of Object.entries(handles)) {
    h.onpointerdown = e => {
      if (!e.isPrimary || e.button) return;
      e.preventDefault();
      h.setPointerCapture(e.pointerId);
      h.focus({ preventScroll: true });
      const a = handles.speedup.getBoundingClientRect(), b = handles.brake.getBoundingClientRect();
      // Two handles on one spot: the first move decides which one is meant.
      const both = !handles.brake.hidden && Math.abs(a.x - b.x) < 14;
      const box = h.getBoundingClientRect();
      drag = { id: e.pointerId, key: both ? null : key, x: e.clientX, off: e.clientX - box.x - box.width / 2 };
      held = true;
    };
    h.onpointermove = e => {
      if (e.pointerId !== drag?.id) return;
      if (!drag.key) {
        if (Math.abs(e.clientX - drag.x) < 4) return;
        drag.key = e.clientX < drag.x ? "speedup" : "brake";
      }
      const box = plot.getBoundingClientRect();
      const percent = (e.clientX - drag.off - box.x) / box.width * turnMs(v) * 100 / wayMs();
      moveTo(drag.key, drag.key === "speedup" ? percent : 100 - percent);
    };
    h.onpointerup = h.onpointercancel = h.onlostpointercapture = e => {
      if (e.pointerId !== drag?.id) return;
      drag = null;
      commit();
    };
    // Left and right move the handle. Up and down change the value.
    h.onkeydown = e => {
      const right = key === "speedup" ? STEP : -STEP;
      const add = { ArrowRight: right, ArrowLeft: -right, ArrowUp: STEP, ArrowDown: -STEP,
                    PageUp: 20, PageDown: -20, Home: -100, End: 100 }[e.key];
      if (add === undefined) return;
      e.preventDefault();
      moveTo(key, v[key] + add);
    };
    h.onkeyup = h.onblur = () => { if (!drag) commit(); };
  }

  paint();
  return {
    set(values) {
      if (held || before) { Object.assign(later, values); return; }
      Object.assign(v, values);
      paint();
      follow();
    },
    get: () => ({ ...v }),
    // The diagram is for this choreography now.
    show(name) { shownName = name; follow(); },
    // The clock makes a movement to `time`. It is at `at` of `total` ms.
    run(name, time, at, total) { running = { name, time, from: performance.now() - at, total }; follow(); },
  };

  // One dot per hand, or per group of hands that move at the same time. Each one is
  // where its hand is now: speeding up, turning evenly, braking or in the ending.
  function follow() {
    cancelAnimationFrame(frame);
    dots.replaceChildren();
    if (!running || (shownName && running.name !== shownName)) return;
    const { name, time, from, total } = running;
    const shape = { ...v, duration: total / 1000 }, whole = turnMs(shape), end = endingMs(shape, whole);
    const list = motion.spans(name, shape, time, total, v.hold * 1000);
    const marks = list.map(() => element("div", { class: "mv-dot", hidden: "" }));
    dots.append(...marks);
    const move = now => {
      const at = now - from;
      if (at >= total) { dots.replaceChildren(); return; }
      list.forEach(([start, own], i) => {
        // Transitions with a wave: each dial does the whole curve in its own, shorter time.
        // Choreographies: speeding up and braking take as long for everyone.
        const ms = at - start, dances = !!shownName, way = own - endingMs(shape, own);
        marks[i].hidden = ms < 0 || ms >= own;
        if (marks[i].hidden) return;
        let on = ms / own * whole;
        if (dances) {
          const up = (whole - end) * v.speedup / 100, rest = (whole - end) * (1 - brakeShare(v)), ownRest = own - (whole - rest);
          on = ms < up ? ms : ms >= ownRest ? ms + whole - own : up + (ms - up) / (ownRest - up) * (rest - up);
        } else if (end) on = ms < way ? ms / way * (whole - end) : whole - end + (ms - way) / (own - way) * end;
        on *= turnMs(v) / whole;
        place(marks[i], on, speed(v, turnMs(v), Math.min(on, turnMs(v) - 0.01)));
      });
      frame = requestAnimationFrame(move);
    };
    move(performance.now());
  }
}

// --- Which ones: a moving picture of each ---

const TILES = { transitions: [["direct", "Direct"], ["turn", "Full turn"], ["oppose", "Opposing"], ["line", "Line up"],
               ["right", "Left to right"], ["centre", "From the centre"], ["wave", "Wave field"]],
choreographies: [["waves", "Waves"], ["circle", "Circle"], ["spiral", "Spiral"], ["loom", "Loom"], ["star", "Star"]] };
const REST_MS = 1200, HOLD_MS = 900;
const FIRST = 10 * 60 + 42;     // the picture starts at 10:42
const clockTime = m => `${Math.floor(m / 60) % 24}:${m % 60}`;

// The case and the dials do not move: drawn once per size, then copied.
const backs = new Map();
function back(width) {
  let canvas = backs.get(width);
  if (canvas) return canvas;
  canvas = element("canvas", {});
  canvas.width = width;
  canvas.height = Math.round(width * 3.3 / 8.3);
  const g = canvas.getContext("2d"), cell = width / 8.3;
  g.fillStyle = "#1b1c1e";
  g.fillRect(0, 0, canvas.width, canvas.height);
  g.fillStyle = "#000";
  for (let i = 0; i < 24; i++) {
    g.beginPath();
    g.arc((i % 8 + .65) * cell, ((i >> 3) + .65) * cell, cell * .47, 0, 2 * Math.PI);
    g.fill();
  }
  backs.set(width, canvas);
  return canvas;
}

function draw(canvas, dials) {
  if (!canvas.width) return;
  const g = canvas.getContext("2d"), cell = canvas.width / 8.3, length = cell * .42;
  g.drawImage(back(canvas.width), 0, 0);
  g.beginPath();
  dials.forEach((dial, i) => {
    const x = (i % 8 + .65) * cell, y = ((i >> 3) + .65) * cell;
    for (const deg of dial) {
      g.moveTo(x, y);
      g.lineTo(x + Math.sin(deg * Math.PI / 180) * length, y - Math.cos(deg * Math.PI / 180) * length);
    }
  });
  g.strokeStyle = "#fff";
  g.lineWidth = cell * .11;
  g.lineCap = "round";
  g.stroke();
}

function createTiles(root, kind, { onToggle, onPlay }) {
  const MOVE_MS = kind === "choreographies" ? 14000 : 3500;
  const plain = { speedup: 10, brake: 10, ending: "smooth", size: 6 };
  let on = false, frame = 0, drawn = 0, epoch = performance.now();

  const tiles = TILES[kind].map(([name, title]) => {
    const canvas = element("canvas", { "aria-hidden": "true" });
    const pick = element("button", { type: "button", class: "mv-pick", "aria-pressed": "true" },
                         canvas, element("span", {}, title));
    const play = element("button", { type: "button", class: "mv-play", "aria-label": `Play ${title}` });
    play.innerHTML = '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M8 5.5v13l10.5-6.5z"/></svg>';
    const box = element("div", { class: "mv-tile" }, pick, play);
    const tile = { name, feel: plain, canvas, pick, box, seen: false, played: 0 };
    pick.onclick = () => {
      const included = t => t.pick.getAttribute("aria-pressed") === "true";
      if (included(tile) && tiles.filter(included).length === 1) {    // the last one stays
        box.classList.remove("mv-no");
        void box.offsetWidth;                                         // starts the shake again
        box.classList.add("mv-no");
        return;
      }
      pick.setAttribute("aria-pressed", !included(tile));
      onToggle(tiles.filter(included).map(t => t.name));
    };
    box.onanimationend = () => box.classList.remove("mv-no");
    tile.play = play.onclick = () => {
      if (calm()) { tile.played = performance.now(); start(); }
      onPlay(name);
    };
    return tile;
  });
  root.classList.add("mv-tiles");
  root.replaceChildren(...tiles.map(t => t.box));

  function picture(tile, now) {
    let minute = FIRST, x = kind === "choreographies" ? .24 : .5;    // the still picture: a figure, or halfway
    if (!calm()) {
      const t = now - epoch;
      minute += Math.floor(t / (MOVE_MS + REST_MS));
      x = Math.min(1, t % (MOVE_MS + REST_MS) / MOVE_MS);
    } else if (tile.played) {
      x = (now - tile.played) / MOVE_MS;
      if (x >= 1) { tile.played = 0; x = .24; }
    }
    draw(tile.canvas, angles(tile.name, tile.feel, clockTime(minute), clockTime(minute + 1), clamp(x, 0, 1), MOVE_MS, HOLD_MS));
  }

  const running = () => on && !document.hidden && tiles.some(t => t.seen && (!calm() || t.played));

  function loop(now) {
    frame = 0;
    if (now - drawn >= 32) {                      // 30 pictures per second at most
      drawn = now;
      for (const t of tiles) if (t.seen && (!calm() || t.played)) picture(t, now);
    }
    if (running()) frame = requestAnimationFrame(loop);
  }
  const start = () => { if (!frame && running()) frame = requestAnimationFrame(loop); };
  const still = t => picture(t, performance.now());

  const views = new IntersectionObserver(entries => {
    for (const e of entries) {
      const t = tiles.find(t => t.canvas === e.target);
      t.seen = e.isIntersecting;
      if (t.seen) still(t);
    }
    start();
  });
  const sizes = new ResizeObserver(entries => {
    for (const { target } of entries) {
      const width = Math.round(target.clientWidth * Math.min(devicePixelRatio, 2));
      if (!width) continue;
      target.width = width;
      target.height = Math.round(width * 3.3 / 8.3);
      still(tiles.find(t => t.canvas === target));
    }
  });
  for (const t of tiles) { views.observe(t.canvas); sizes.observe(t.canvas); }
  document.addEventListener("visibilitychange", start);
  matchMedia("(prefers-reduced-motion: reduce)").addEventListener("change", () => { tiles.forEach(still); start(); });

  return {
    set(names) { for (const t of tiles) t.pick.setAttribute("aria-pressed", names.includes(t.name)); },
    play(name) { tiles.find(t => t.name === name).play(); },
    // name: only for this one
    feel({ speedup, brake, ending, size }, name) {
      for (const t of tiles) if (!name || t.name === name) t.feel = { speedup, brake, ending, size };
      tiles.filter(t => t.seen).forEach(still);
    },
    show(show) { on = show; start(); },
  };
}

return [createFeel, createTiles, motion];
})();
