// The "Movement" panel. Which movements run (level, gallery), how they feel
// (character, pace), and under "Advanced" the values of each one.
const Movement = (() => {

// As in movements.h. Seconds: the default duration. size: how far it bounces, in
// degrees, chosen for the speed at which the hands arrive. It swings 1 degree more.
const LIST = {
  waves:  { title: "Waves",         long: true, seconds: 35, size: 3 },
  circle: { title: "Circle",        long: true, seconds: 35, size: 3 },
  spiral: { title: "Spiral",        long: true, seconds: 35, size: 3 },
  loom:   { title: "Loom",          long: true, seconds: 35, size: 3 },
  star:   { title: "Star",          long: true, seconds: 45, size: 3 },
  turn:   { title: "Full turn",     seconds: 12, size: 5 },
  oppose: { title: "Opposing",      seconds: 12, size: 5 },
  line:   { title: "Line up",       seconds: 16, size: 3 },
  right:  { title: "Left to right", seconds: 16, size: 6 },
  centre: { title: "From centre",   seconds: 16, size: 6 },
  wave:   { title: "Wave field",    seconds: 18, size: 4 },
  direct: { title: "Direct",        seconds: 5,  size: 5 } };
const NAMES = Object.keys(LIST);
const LONG = NAMES.filter(n => LIST[n].long), SHORT = NAMES.filter(n => !LIST[n].long);

const LEVELS = { lively: LONG, calm: SHORT.filter(n => n !== "direct"), time: ["direct"] };
const LEVEL_NOTES = { lively: "Only choreographies. Each minute, the clock picks another one at random.",
                      calm: "Only transitions. Each minute, the clock picks another one at random.",
                      time: "The hands take the shortest way to the new time.",
                      mix: "Your own choice. Each minute, the clock picks one of them at random." };

// Speeding up and braking in %, of the transitions and of the choreographies.
const CHARACTERS = {
  soft:    { short: [40, 40], long: [15, 15], ending: "smooth", note: "Starts and stops gently." },
  even:    { short: [12, 12], long: [6, 6],   ending: "smooth", note: "Keeps the same speed almost all the way." },
  brisk:   { short: [10, 12], long: [6, 6],   ending: "swing",  note: "Starts quickly and swings a little past the time." },
  playful: { short: [40, 0],  long: [15, 0],  ending: "bounce", note: "Hits the time and bounces back a little." } };
const ENDING_NOTES = { smooth: "The hands stop exactly at the time.", swing: "The hands turn a bit too far and swing until they stand.",
                       bounce: "The hands hit the time like a wall and bounce off." };
const PACES = ["Very slow", "Slow", "Normal", "Fast", "Very fast"], PACE_SHARE = [1.5, 1.25, 1, .75, .5];

const SLIDERS = { mvDuration: "duration", mvHold: "hold", mvSpeedup: "speedup", mvBrake: "brake", mvSize: "size" };

let each = {};              // name -> { duration, hold, speedup, brake, ending, size }
let mix = [];
let selected = "waves";     // the one that Advanced shows

const maxRamps = name => LIST[name].long ? 50 : 100;
const running = () => $("level").value === "mix" ? mix : LEVELS[$("level").value];
const seconds = name => clamp(Math.round(each[name].duration * PACE_SHARE[$("pace").value]), ...(LIST[name].long ? [12, 45] : [3, 20]));
const clamp = (x, low, high) => Math.min(high, Math.max(low, x));

function feelOf(name) {
  const c = CHARACTERS[$("character").value], [speedup, brake] = LIST[name].long ? c.long : c.short;
  return { speedup, brake, ending: c.ending, size: LIST[name].size + (c.ending === "swing") };
}
const fresh = name => ({ duration: LIST[name].seconds, hold: LIST[name].long ? 1 : 0, ...feelOf(name) });

// The values of some movements, as /api/movements reads them.
const valuesOf = names => names.map(n => { const v = each[n]; return [n, v.duration, v.hold, v.speedup, v.brake, v.ending, v.size].join(); }).join(" ");
const save = (values, text) => send("/api/movements", values, text);
const saveEach = names => save({ values: valuesOf(names) });

// --- The gallery ---

// A still picture: the figure of a choreography, or a transition halfway.
function picture(name) {
  const canvas = document.createElement("canvas"), cell = 50;
  canvas.width = cell * 8.3;
  canvas.height = cell * 3.3;
  const g = canvas.getContext("2d");
  const dials = Array.from({ length: 24 }, (_, i) => LIST[name].long ? Motion.figure(name, i % 8, i >> 3) : null);
  const halfway = Motion.angles(name, { speedup: 40, brake: 40, ending: "smooth", size: 5 }, "10:42", "20:36", .5, 8000, 0);
  g.lineWidth = cell * .11;
  g.lineCap = "round";
  for (let i = 0; i < 24; i++) {
    const x = (i % 8 + .65) * cell, y = ((i >> 3) + .65) * cell;
    g.beginPath();
    g.arc(x, y, cell * .47, 0, 2 * Math.PI);
    g.fill();
    g.beginPath();
    for (const deg of dials[i] || halfway[i]) {
      g.moveTo(x, y);
      g.lineTo(x + Math.sin(deg * Math.PI / 180) * cell * .42, y - Math.cos(deg * Math.PI / 180) * cell * .42);
    }
    g.strokeStyle = "#fff";
    g.stroke();
  }
  return canvas;
}

const tiles = {};
for (const [box, names] of [["choreographies", LONG], ["transitions", SHORT]]) {
  for (const name of names) {
    const tile = document.createElement("div"), pick = document.createElement("button"), tick = document.createElement("button");
    const title = document.createElement("span");
    title.textContent = LIST[name].title;
    tile.className = "mv-tile";
    pick.className = "mv-pick";
    pick.append(picture(name), title);
    pick.setAttribute("aria-label", `Play ${LIST[name].title}`);
    tick.className = "mv-tick";
    tick.setAttribute("aria-label", `${LIST[name].title} is part of the mix`);
    tile.append(pick, tick);
    $(box).append(tile);
    tiles[name] = tile;
    // In the own mix a tap on the picture also adds it.
    pick.onclick = async () => {
      selected = name;
      if ($("level").value === "mix" && !mix.includes(name)) await changeMix([...mix, name]);
      show();
      play(name);
    };
    // A tick turns the other levels into the own mix.
    tick.onclick = () => {
      const now = running();
      if (now.length === 1 && now[0] === name) { note("At least one movement stays."); return; }
      changeMix(now.includes(name) ? now.filter(n => n !== name) : [...now, name]);
    };
  }
}

function changeMix(names) {
  mix = names;
  $("level").value = "mix";
  show();
  return save({ level: "mix", mix: mix.join(" ") });
}

const play = name => { endPreview(); return send("/api/play", { name }, `${LIST[name].title} plays as soon as the hands rest.`); };

// The clock makes this movement for the next `ms`: its tile shows it.
let playing = 0;
function mark(name, ms) {
  clearTimeout(playing);
  for (const n of NAMES) tiles[n].classList.toggle("now", n === name);
  if (name) playing = setTimeout(mark, ms, "");
}

// --- Preview: after a change of the feel, the picture of the clock makes the
//     movement with it, only on this page. Of a choreography only the turn to the
//     time, or it would take too long ---

let previewing = 0;         // the animation frame, 0 = the picture is live

function preview(name) {
  endPreview();
  const calm = matchMedia("(prefers-reduced-motion: reduce)").matches;
  const time = state?.time?.slice(11, 16), before = between(progress());
  if (calm || !time || look?.width !== 8 || look.height !== 3 || before.length !== 24) return;
  const [hour, minute] = time.split(":").map(Number), next = (hour * 60 + minute + 1) % 1440;
  const until = `${Math.floor(next / 60)}:${next % 60}`, v = each[name], ms = seconds(name) * 1000;
  const skip = LIST[name].long ? .58 * ms : 0;
  const at = t => t < ms ? Motion.angles(name, v, time, until, t / ms, ms, v.hold * 1000) : Motion.digits(until);
  const start = performance.now(), into = glide(before.map(d => d?.a), at(skip));
  $("liveNote").textContent = `Preview of ${LIST[name].title}. Tap its picture to play it on the clock.`;
  $("liveNote").hidden = false;

  let back = null, backStart = 0;
  const step = now => {
    const t = skip + Math.max(0, now - start - (skip ? 0 : into.ms));
    const dials = back ? between(progress()).map(d => d?.a || [0, 0]) : at(t);
    const shown = back ? back.move(dials, now - backStart) : into.move(dials, now - start);
    view.setDials(shown.map(a => ({ a: [...a, a[0]], l: [255, 0] })));
    if (!back && t > ms + 1500) {                         // rest, then return to what the clock shows
      back = glide(shown, between(progress()).map(d => d?.a));
      backStart = now;
    } else if (back && now - backStart > back.ms) return endPreview();
    previewing = requestAnimationFrame(step);
  };
  previewing = requestAnimationFrame(step);
}

function endPreview() {
  if (!previewing) return;
  cancelAnimationFrame(previewing);
  previewing = 0;
  $("liveNote").hidden = true;
  requestDraw();
}

// From where the hands are into a movement, without a jump: the distance at the
// start fades out. Slow enough that no hand rushes.
function glide(from, to) {
  const off = to.map((dial, i) => [0, 1].map(k => dial && from[i] ? turn(dial[k], from[i][k]) : 0));
  const farthest = Math.max(...off.flat().map(Math.abs)), ms = farthest > 1 ? Math.max(500, farthest * 11) : 0;
  return { ms, move: (dials, t) => {
    const rest = ms && t < ms ? 1 - Motion.gentle(Math.max(0, t) / ms) : 0;
    return dials.map((dial, i) => [0, 1].map(k => ((dial[k] + off[i][k] * rest) % 360 + 360) % 360));
  } };
}

// --- The controls ---

$("level").onchange = () => { show(); save({ level: $("level").value }); };
$("character").onchange = () => {
  for (const n of NAMES) Object.assign(each[n], feelOf(n));       // duration and pause stay
  show();
  save({ character: $("character").value, values: valuesOf(NAMES) });
  preview(selected);
};
$("pace").oninput = show;
$("pace").onchange = () => { save({ pace: $("pace").value }); preview(selected); };
$("which").append(...NAMES.map(n => new Option(LIST[n].title, n)));
$("which").onchange = () => { selected = $("which").value; show(); };

for (const [id, key] of Object.entries(SLIDERS)) {
  $(id).oninput = () => {
    const v = each[selected];
    v[key] = +$(id).value;
    // Speeding up and braking share the time.
    if (key === "speedup") v.brake = Math.min(v.brake, maxRamps(selected) - v.speedup);
    if (key === "brake") v.speedup = Math.min(v.speedup, maxRamps(selected) - v.brake);
    show();
  };
  $(id).onchange = () => { saveEach([selected]); preview(selected); };
}
$("mvEnding").onchange = () => { each[selected].ending = $("mvEnding").value; show(); saveEach([selected]); preview(selected); };

// Everything but the duration. Speeding up and braking count half for the
// choreographies, and how far fits the speed of each one.
$("mvAll").onclick = () => {
  const from = each[selected];
  for (const n of NAMES) {
    const share = maxRamps(n) / maxRamps(selected);
    each[n] = { ...from, duration: each[n].duration, hold: LIST[n].long ? (LIST[selected].long ? from.hold : each[n].hold) : 0,
                speedup: Math.floor(from.speedup * share), brake: Math.floor(from.brake * share),
                size: clamp(Math.round(from.size * LIST[n].size / LIST[selected].size), 3, 20) };
  }
  show();
  save({ values: valuesOf(NAMES) }, "All movements feel like this now.");
};
$("mvReset").onclick = () => { each[selected] = fresh(selected); show(); saveEach([selected]); preview(selected); };
$("mvResetAll").onclick = () => {
  for (const n of NAMES) each[n] = fresh(n);
  show();
  save({ values: valuesOf(NAMES) }, "All movements are back to their defaults.");
};

// True if all movements still have the feel of the chosen character.
const hasCharacter = () => NAMES.every(n => {
  const v = each[n], f = feelOf(n);
  return v.speedup === f.speedup && v.brake === f.brake && v.ending === f.ending && (v.ending === "smooth" || v.size === f.size);
});

function show() {
  if (!each[selected]) return;
  const level = $("level").value, chosen = running(), v = each[selected], { long } = LIST[selected];
  for (const n of NAMES) {
    tiles[n].classList.toggle("on", chosen.includes(n));
    tiles[n].lastChild.setAttribute("aria-pressed", chosen.includes(n));
  }
  $("levelNote").textContent = LEVEL_NOTES[level];
  $("galleryNote").textContent = level === "mix" ? "Tap a picture to play it on the clock and add it. Tap ✓ to remove it."
    : "Tap a picture to play it on the clock. Tap + or ✓ to make your own mix.";
  const whole = hasCharacter();
  $("characterNote").textContent = whole ? CHARACTERS[$("character").value].note
    : "You changed single movements under Advanced. Pick one to set all alike again.";
  $("paceOut").textContent = PACES[$("pace").value];
  showPart("pace");

  $("which").value = selected;
  $("whichNote").hidden = !long;
  [$("mvDuration").min, $("mvDuration").max] = long ? [12, 45] : [3, 20];
  $("mvSpeedup").max = v.ending === "bounce" || !long ? maxRamps(selected) : 50;
  $("mvBrake").max = maxRamps(selected);
  for (const [id, key] of Object.entries(SLIDERS)) { $(id).value = v[key]; showValue(id); }
  $("durationNote").textContent = "From the first move until the hands stand." +
    ($("pace").value === "2" ? "" : ` With your pace: ${seconds(selected)} s.`);
  $("holdBox").hidden = !long;
  $("brakeBox").hidden = v.ending === "bounce";
  $("mvEnding").value = v.ending;
  $("endingNote").textContent = ENDING_NOTES[v.ending];
  $("farBox").hidden = v.ending === "smooth";
  showChoices();
  if (!whole) for (const b of $("character").nextSibling.children) b.setAttribute("aria-checked", false);
  $("sayMovement").textContent = $("level").selectedOptions[0].text + (whole ? `, ${$("character").selectedOptions[0].text.toLowerCase()}` : "");
}

return {
  // s: "movements" of /api/settings
  set(s) {
    for (const [name, duration, hold, speedup, brake, ending, size] of s.values.split(" ").map(text => text.split(","))) {
      each[name] = { duration: +duration, hold: +hold, speedup: +speedup, brake: +brake, ending, size: +size };
    }
    mix = s.mix.split(" ");
    for (const id of ["level", "character", "pace"]) $(id).value = s[id];
    show();
  },
  show, mark, endPreview,
  isPreviewing: () => previewing !== 0,
  playAny() { const names = running(); play(names[Math.floor(Math.random() * names.length)]); },
};
})();
