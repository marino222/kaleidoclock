const $ = id => document.getElementById(id);
const VERSION = "{{VERSION}}";      // filled in by tools/gzip_web.py
const OTHER = "\n";                 // no network can have this name
const JOIN_TIMEOUT = 35000;         // the clock gives up after 30 s (wifi_link.h)

const browserZone = Intl.DateTimeFormat().resolvedOptions().timeZone;
const posixOf = {};
for (const [posix, names] of Object.entries(ZONES)) for (const n of names.split(" ")) posixOf[n] = posix;

let state = null;       // the last answer of /api/state
let joinStart = 0;      // when "Connect" was pressed, 0 = not waiting
let joinName = "";
let joinFailed = false;
let silent = false;      // the clock did not answer last time

const post = (path, values) => fetch(path, {
  method: "POST", headers: { "X-Kaleidoclock": "1" }, body: new URLSearchParams(values)
}).then(async r => { if (!r.ok) throw new Error(await r.text()); });

// A short message at the bottom. stay: until the next one.
let noteTimer = 0;
function note(text, bad, stay) {
  clearTimeout(noteTimer);
  if (text) $("note").textContent = text;
  $("note").className = text ? (bad ? "on bad" : "on") : "";
  if (text && !stay) noteTimer = setTimeout(note, bad ? 6000 : 2200);
}

// --- State, asked again and again. The phone may lose the clock for a moment
//     when its access point changes the channel: then the next answer counts.

async function refresh() {
  try {
    const r = await fetch("/api/state", { signal: AbortSignal.timeout(4000) });
    const first = !state;
    state = await r.json();
    renew(state.page);
    draw();
    if (first && !location.hash && state.wifi !== "connected") state.ssid ? location.hash = "wifi" : startGuide();
    if (silent) { silent = false; note(""); }
  } catch { silent = true; note("No answer from the clock. Trying again …", true, true); }
  setTimeout(refresh, 1000);
}

// The browser keeps this page (web_ui.cpp), so it may be older than the clock's
// firmware. Then it loads itself again, once per version.
function renew(version) {
  if (version === VERSION || VERSION[0] === "{") return;   // "{": looked at without the clock
  try {
    if (sessionStorage.renewed === version) return;
    sessionStorage.renewed = version;
  } catch { return; }                                       // could go on forever
  location.reload();
}

function draw() {
  $("time").textContent = state.time ? state.time.slice(11) : "--:--:--";
  $("forget").hidden = !state.ssid;
  if (joinStart && state.wifi === "connected" && state.ssid === joinName) joinStart = 0;
  if (joinStart && Date.now() - joinStart > JOIN_TIMEOUT) { joinStart = 0; joinFailed = true; }
  $("join").querySelector("button").disabled = joinStart > 0;
  $("status").textContent = statusText();
  $("sayWifi").textContent = state.wifi === "connected" ? state.ssid : "Not connected";
  drawZone();
}

function statusText() {
  if (joinStart) return `Connecting to "${joinName}" …`;
  if (state.wifi === "connected") {
    const at = `Connected to "${state.ssid}". The clock's address: http://${state.address}`;
    return state.ap ? `${at} – join your own Wi-Fi again to open it.` : at;
  }
  if (joinFailed) return `Could not connect to "${joinName}". Check the password and try again.`;
  return state.ssid ? `Looking for "${state.ssid}" …` : "Choose your Wi-Fi.";
}

// --- Wi-Fi ---

// Only while its tab is open: for a search the clock's radio leaves its channel,
// and every live view stutters.
let scanning = false;
async function scan() {
  if ($("page-wifi").hidden) { scanning = false; return; }
  scanning = true;
  try {
    const r = await (await fetch("/api/scan")).json();
    if (r.running) { setTimeout(scan, 1500); return; }
    scanning = false;
    const list = $("network");
    list.replaceChildren(...r.networks.map(n => new Option(n.open ? `${n.ssid} (open)` : n.ssid, n.ssid)),
                         new Option("Other network …", OTHER));
    if (state?.ssid && r.networks.some(n => n.ssid === state.ssid)) list.value = state.ssid;
    list.onchange();
  } catch { setTimeout(scan, 3000); }
}

$("network").onchange = () => { $("otherBox").hidden = $("network").value !== OTHER; };
$("show").onchange = () => { $("password").type = $("show").checked ? "text" : "password"; };

$("join").onsubmit = async event => {
  event.preventDefault();
  const name = $("network").value === OTHER ? $("other").value : $("network").value;
  const password = $("password").value;
  if (!name) { $("status").textContent = "Choose a network first."; return; }
  if (password && password.length < 8) { $("status").textContent = "The password needs at least 8 characters."; return; }
  try {
    await post("/api/zone", { zone: posixOf[$("zone").value] });
    await post("/api/wifi", { ssid: name, password });
    joinName = name; joinStart = Date.now(); joinFailed = false;
    draw();
  } catch { $("status").textContent = "The clock refused this. Try again."; }
};

// The first press asks, the second one does it. Phones block confirm() on a sign-in page.
$("forget").onclick = async () => {
  const b = $("forget");
  if (!b.dataset.sure) {
    b.dataset.sure = "1"; b.textContent = "Press again to erase the Wi-Fi";
    setTimeout(() => { delete b.dataset.sure; b.textContent = "Forget Wi-Fi"; }, 4000);
    return;
  }
  try { await post("/api/forget", {}); } catch { /* the connection may end before the answer */ }
};

// --- Time zone ---

$("zone").append(...Object.keys(posixOf).sort().map(n => new Option(n.replaceAll("_", " "), n)));

let zoneShown = "";     // the clock's zone as last drawn
function drawZone() {
  if (state.zone === zoneShown) return;
  zoneShown = state.zone;
  // A new clock: suggest the browser's zone. It is sent together with the Wi-Fi.
  const suggest = !state.ssid || posixOf[browserZone] === state.zone;
  const name = suggest && posixOf[browserZone] ? browserZone : (ZONES[state.zone] || "").split(" ")[0];
  $("zone").value = name;
  $("zoneNote").textContent = name ? "" : `Set by hand: ${state.zone}`;
}
$("zone").onchange = async () => {
  try { await post("/api/zone", { zone: posixOf[$("zone").value] }); note("Saved."); }
  catch { $("zoneNote").textContent = "Not saved. Try again."; }
};

// --- Live replica: /api/live sends where the hands are, ~20 times per second
//     (replica.h). Between two messages the page moves them on by itself, so
//     the picture is as smooth as the displays.

const STEP_MS = 60;          // the way from one message to the next, a bit more than their distance
const SILENCE_MS = 7000;     // no message for this long: connect again. Longer than the 5 s
                             // the clock's web server may wait for another connection

let live = null;             // the open connection
let liveHeard = 0;           // when the last message came, or the connection was opened
let look = null;             // grid size, colors and sizes of the hands
let revision = -1;           // the clock's count of changes that this page shows
let from = [], to = [];      // per dial: {a: [3 angles], l: [2 levels]}, or null = no clock there
let stepStart = 0;
let drawing = false;         // a frame is already requested

function openLive() {
  live = new EventSource("/api/live");
  liveHeard = performance.now();
  live.addEventListener("look", e => {
    look = JSON.parse(e.data);
    if (look.revision !== revision) loadSettings();      // another page, or USB, changed something
    from = to = [];
    showLook();
  });
  live.addEventListener("hands", e => takeHands(e.data));
  live.onerror = () => {
    $("clock").classList.add("old");
    if (live?.readyState !== EventSource.CLOSED) return;
    $("liveNote").textContent = "No live view. The clock serves two open pages at most.";
    $("liveNote").hidden = false;
  };
}

function closeLive() {
  live?.close();
  live = null;
  $("clock").classList.add("old");
}

// A hidden page gives its place to others. The browser's own reconnect is not
// enough: after a restart of the clock it can hang for minutes.
function checkLive() {
  if (live && (document.hidden || performance.now() - liveHeard > SILENCE_MS)) closeLive();
  if (!live && !document.hidden) openLive();
}
document.addEventListener("visibilitychange", () => { checkLive(); if (!document.hidden) loadSettings(); });
setInterval(checkLive, 1000);

// 13 hex digits per dial: 3 angles in tenths of a degree, 2 levels (replica.cpp).
function takeHands(text) {
  liveHeard = performance.now();
  if (!look) return;
  const next = text.match(/.{13}/g).map(d => d[0] === "-" ? null : {
    a: [0, 3, 6].map(i => parseInt(d.slice(i, i + 3), 16) / 10),
    l: [9, 11].map(i => parseInt(d.slice(i, i + 2), 16)) });
  noticeMovement(next);
  from = to.length === next.length ? between(progress()) : next;
  to = next;
  stepStart = performance.now();
  $("clock").classList.remove("old");
  $("liveNote").hidden = true;
  requestDraw();
}

const progress = () => Math.min(1, (performance.now() - stepStart) / STEP_MS);

// Degrees from one angle to another the shortest way, -180..180.
const turn = (from, to) => ((to - from) % 360 + 540) % 360 - 180;

// The dials at p (0..1) between the last two messages.
const between = p => to.map((t, i) => {
  const f = from[i];
  if (!t || !f) return t;
  return { a: t.a.map((end, k) => f.a[k] + turn(f.a[k], end) * p),
           l: t.l.map((end, k) => f.l[k] + (end - f.l[k]) * p) };
});

function requestDraw() {
  if (drawing) return;
  drawing = true;
  requestAnimationFrame(drawLive);
}

function drawLive() {
  drawing = false;
  const p = progress();
  view.setDials(between(p));
  if (p < 1) requestDraw();
}

// --- The clock in the middle: 3D (views.js), or flat where that is not possible
//     or not wanted. Both do the same, so the rest of the page doesn't care.

let view = null;
let editing = null;          // {width, height} while the arrangement is being set (arrange.js)

function setView(solid) {
  const canvas = document.createElement("canvas");   // a canvas is 3D or flat for good
  canvas.id = "live";
  $("live").replaceWith(canvas);
  view?.destroy();
  $("clock").classList.add("solid");                 // its size counts from the start
  view = solid ? create3dView(canvas) : null;
  $("clock").classList.toggle("solid", !!view);
  $("solid").setAttribute("aria-pressed", !!view);
  if (view) view.onLost = () => setView(false);
  else if (solid) { setView(false); return; }        // no WebGL here
  else view = createFlatView(canvas);
  view.onTap = tapped;
  view.setTheme(document.documentElement.dataset.theme === "dark");
  showLook();
  if (to.length) view.setDials(to);
  facing();
}

// The part of the look the picture needs. While the arrangement is being set, the
// grid is the one on the page, not yet the clock's.
function showLook() {
  const grid = editing || look || { width: 8, height: 3 };   // before the first message: the usual clock
  if (!view) return;
  document.documentElement.style.setProperty("--w", grid.width);
  document.documentElement.style.setProperty("--h", grid.height);
  const plain = { back: "#000000", colors: ["#ffffff", "#ffffff"], lengths: [90, 90], widths: [10, 10] };
  view.setLook({ ...(look || plain), width: grid.width, height: grid.height });
}

// To the front where the right dial has to be hit.
const facing = () => view.front(shown === "developer" || shown === "arrange");

const stored = (key, value) => { try { return value === undefined ? localStorage[key] : localStorage[key] = value; } catch { /* not allowed on a sign-in page */ } };
$("solid").onclick = () => { const on = !$("clock").classList.contains("solid"); stored("view", on ? "3d" : "flat"); setView(on); };

// The dot on the diagram runs while the clock changes the minute. Play first
// goes back one minute: that is not the movement.
let lastChange = 0, moving = false, backFirst = false;
function noticeMovement(next) {
  const now = performance.now();
  const same = to.length === next.length && next.every((d, i) => !d || !to[i] || d.a.every((a, k) => Math.abs(turn(a, to[i].a[k])) < .05));
  if (!same) {
    if (!moving && to.length === next.length) {
      const left = 60 - Number(state?.time?.slice(17) || 0);
      if (backFirst && left > feel.get().duration + 2) backFirst = false;
      else { backFirst = false; feel.run(feel.get().duration * 1000); }
    }
    moving = true;
    lastChange = now;
  } else if (now - lastChange > 300) moving = false;
}

// --- Light and dark: like the device, until the button says otherwise ---

const deviceDark = matchMedia("(prefers-color-scheme: dark)");
function setTheme(wanted) {
  const device = deviceDark.matches ? "dark" : "light";
  try { wanted && wanted !== device ? localStorage.theme = wanted : wanted && localStorage.removeItem("theme"); } catch { /* not allowed on a sign-in page */ }
  const saved = stored("theme");
  document.documentElement.dataset.theme = wanted || saved || device;
  view?.setTheme(document.documentElement.dataset.theme === "dark");
}
$("theme").onclick = () => setTheme(document.documentElement.dataset.theme === "dark" ? "light" : "dark");
deviceDark.onchange = () => setTheme();
setTheme();

// --- Panels. The address remembers the open one: /#display. So "back" on a
//     phone closes it.

const PANELS = ["movement", "look", "display", "arrange", "wifi", "developer"];
let shown = "";             // the open panel
let cameFromClock = false;  // opened on this page: closing is one step back

function showPanel() {
  const name = PANELS.includes(location.hash.slice(1)) ? location.hash.slice(1) : "";
  if (name === shown) return;
  const before = shown;
  shown = name;
  const change = () => {
    document.body.classList.toggle("open", name !== "");
    for (const p of PANELS) $("page-" + p).hidden = p !== name;
    $("panel").scrollTop = 0;
    if (name) $("title-" + name).focus({ preventScroll: true });
    else document.querySelector(`#stage [href="#${before}"]`)?.focus({ preventScroll: true });
    if (name === "wifi" && !scanning) scan();
    tiles.show(name === "movement");
    if (name === "arrange") beginArrange();
    if (before === "arrange") endArrange();
    facing();
  };
  const calm = matchMedia("(prefers-reduced-motion: reduce)").matches;
  if (document.startViewTransition && !calm && !document.hidden) document.startViewTransition(change).ready.catch(() => {});   // cut short by the next one
  else change();
}
addEventListener("hashchange", showPanel);
for (const a of document.querySelectorAll("#stage a, #panel a")) a.onclick = () => { cameFromClock = true; };

function closePanel() {
  if (cameFromClock) { cameFromClock = false; history.back(); }
  else { history.replaceState(null, "", location.pathname); showPanel(); }
}
for (const b of document.querySelectorAll(".close")) b.onclick = closePanel;
addEventListener("keydown", e => { if (e.key === "Escape" && shown) closePanel(); });

// A <select class="choose"> with few options looks like a row of buttons. The
// select stays and holds the value.
for (const select of document.querySelectorAll(".choose")) {
  const box = document.createElement("div");
  box.className = "choice";
  box.setAttribute("role", "radiogroup");
  box.setAttribute("aria-label", select.getAttribute("aria-label"));
  for (const o of select.options) {
    const b = document.createElement("button");
    b.textContent = o.text;
    b.setAttribute("role", "radio");
    b.onclick = () => { select.value = o.value; select.dispatchEvent(new Event("change")); showChoices(); };
    box.append(b);
  }
  select.after(box);
  select.hidden = true;
}
function showChoices() {
  for (const select of document.querySelectorAll(".choose")) {
    [...select.nextSibling.children].forEach((b, i) => b.setAttribute("aria-checked", i === select.selectedIndex));
  }
}

// --- Settings: read once, and again when the page comes back to the front ---

const play = name => { backFirst = true; return send("/api/play", { name }, "Plays as soon as the hands rest."); };
let ticked = [];            // names of the chosen transitions
const tiles = createTiles($("tiles"), {
  onToggle: names => { ticked = names; send("/api/transitions", { ticked: names.join(" ") }); },
  onPlay: play,
});
const feel = createFeel($("feel"), changed => { send("/api/transitions", changed); tiles.feel(feel.get()); });

const UNITS = { width: " px", length: " %", brightness: " %" };
const showValue = id => {
  const e = $(id);
  $(id + "Out").textContent = e.value + UNITS[id];
  e.style.setProperty("--part", (e.value - e.min) / (e.max - e.min) * 100 + "%");
};
for (const id in UNITS) $(id).addEventListener("input", () => showValue(id));

async function loadSettings() {
  try {
    const s = await (await fetch("/api/settings")).json();
    if (document.querySelector("input[type=range]:active")) { setTimeout(loadSettings, 500); return; }   // not under a finger
    revision = s.revision;
    ticked = s.ticked.split(" ");
    tiles.set(ticked);
    feel.set({ duration: s.duration, speedup: s.speedup, brake: s.brake, ending: s.ending, size: s.size });
    tiles.feel(feel.get());
    for (const id of ["style", "hands", "back", "width", "length",
                      "brightness", "rotation", "rows", "vertical", "viewx", "viewy"]) $(id).value = s[id];
    for (const id in UNITS) showValue(id);
    nameSides();
    $("row0last").value = s.row0last;
    $("pos0last").value = s.pos0last;
    showGrid();
    showChoices();
    sayValues();
  } catch { setTimeout(loadSettings, 3000); }
}

// The values next to the clock.
function sayValues() {
  $("sayMovement").textContent = `${ticked.length} ${ticked.length === 1 ? "movement" : "movements"}, ${feel.get().duration} s`;
  $("sayLook").textContent = $("style").selectedOptions[0].text;
  $("sayDisplay").textContent = `${$("brightness").value} %`;
  $("styleNote").textContent = $("style").value === "closed"
    ? "A third hand closes the gaps in 3, 4, 6, 8 and 9. Unused dials go dark."
    : "Two hands per dial, as in a real clock. Some digits have a small gap.";
}

// Sends values. If the clock refuses them, the page shows what really applies.
async function send(path, values, text = "Saved.") {
  try { await post(path, values); note(text); sayValues(); return true; }
  catch (e) { note(`Not done: ${e.message}.`, true); loadSettings(); return false; }
}

const values = (...ids) => Object.fromEntries(ids.map(id => [id, $(id).value]));

$("style").onchange = () => send("/api/style", values("style"));
// Only the changed value: this page may not know what another one has just set.
for (const id of ["hands", "back", "width", "length"]) $(id).onchange = () => send("/api/look", values(id));
$("lookReset").onclick = async () => {
  await send("/api/look", { hands: "#ffffff", back: "#000000", width: 10, length: 90 });
  loadSettings();
};
for (const id of ["brightness", "rotation"]) $(id).onchange = () => send("/api/display", values(id));

// --- Arrangement in detail (Developer): what "first" and "last" mean depends on the direction ---

function nameSides() {
  const rows = ["at the top", "at the bottom"], columns = ["at the left", "at the right"];
  const down = $("vertical").value === "1";
  for (const [id, names] of [["row0last", down ? columns : rows], ["pos0last", down ? rows : columns]]) {
    const was = $(id).value || "0";
    $(id).replaceChildren(...names.map((n, i) => new Option(n, i)));
    $(id).value = was;
  }
}

function showGrid() {
  const rows = $("rows").value.trim().split(/[\s,]+/).map(Number);
  const ok = rows.every(n => Number.isInteger(n) && n > 0);
  const size = ok ? [Math.max(...rows), rows.length] : [];
  if ($("vertical").value === "1") size.reverse();
  $("gridNote").textContent = !ok ? "Only numbers, for example: 8 8 8"
    : `${size[0]} wide, ${size[1]} high.` + (size[0] === 8 && size[1] === 3 ? "" : " The time needs 8 × 3.");
}
$("vertical").onchange = () => { nameSides(); showGrid(); };
$("rows").oninput = showGrid;
$("detail").onsubmit = async event => {
  event.preventDefault();
  const rows = $("rows").value.trim().split(/[\s,]+/).join(" ");
  if (await send("/api/layout", { rows, ...values("vertical", "row0last", "pos0last") })) loadSettings();
};

// --- Developer ---

const test = (values, text) => send("/api/test", values, text);
$("backToTime").onclick = async () => {
  if (await test({ do: "diag", on: 0 })) test({ do: "time" }, "Back to the time.");
};
$("diagOn").onclick  = () => test({ do: "diag", on: 1 }, "Diagnostic screen on.");
$("diagOff").onclick = () => test({ do: "diag", on: 0 }, "Diagnostic screen off.");
$("wave").onclick = () => test({ do: "wave", speed: $("speed").value }, "The wave runs until “Back to the time”.");
$("move").onclick = () => test({ do: "move", ...values("deg1", "deg2") }, "The hands stay there until “Back to the time”.");
$("view").onclick = () => send("/api/view", { x: $("viewx").value, y: $("viewy").value }, "Shown until the next restart.");

// A tap on the clock. i: the dial, or -1. By keyboard there is no dial.
function tapped(i) {
  if (shown === "arrange") { tapArrange(i); return; }
  if (!look || !to.length) return;
  if (shown !== "developer") {
    if (ticked.length) play(ticked[Math.floor(Math.random() * ticked.length)]);
    return;
  }
  if (i < 0) return;
  const x = i % look.width, y = Math.floor(i / look.width);
  const on = to[i] ? 1 : 0;                        // a dial without a clock: switch it back
  test({ do: "diag", x, y, on }, `Diagnostic screen ${on ? "on" : "off"}: column ${x}, row ${y}.`);
}
$("clock").onclick = event => { if (event.detail === 0) tapped(-1); };   // the keyboard. Taps: view.onTap
