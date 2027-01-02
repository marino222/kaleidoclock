// How the hands move: a port of the firmware, which is the original. For the
// previews and the small pictures. Change the C++ first, then this. Names are the
// same as there.
const Motion = (() => {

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

// clock_animator.cpp: curves and endings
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

const JOIN_TIME = 0.4;
const gentle = p => p * p * p * (p * (6 * p - 15) + 10);

function lineUp(feel, turn, line, from, to, p) {
  let beside = 0;
  if (p < JOIN_TIME) beside = shortest(from - line) * (1 - gentle(p / JOIN_TIME));
  if (p > 1 - JOIN_TIME) beside = shortest(to - line) * gentle((p - 1 + JOIN_TIME) / JOIN_TIME);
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

return { digits, figure, angles, gentle };
})();
