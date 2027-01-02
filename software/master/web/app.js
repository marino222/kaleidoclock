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
  drawRunning();
  if (remembered("night") !== (state.night ? "1" : "0")) { remember("night", state.night ? "1" : "0"); setTheme(); }
  $("nightNote").hidden = !(state.night && $("nightOn").checked);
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
    // Per dial the colors of the background and the hands, 4 hex digits each (RGB565)
    const css = h => { const c = parseInt(h, 16); return "#" + [(c >> 11) * 255 / 31, (c >> 5 & 63) * 255 / 63, (c & 31) * 255 / 31].map(v => Math.round(v).toString(16).padStart(2, "0")).join(""); };
    const all = look.colors.match(/.{4}/g).map(css);
    look.backs = all.filter((_, i) => i % 2 === 0);
    look.hands = all.filter((_, i) => i % 2);
    if (look.revision !== revision) loadSettings();      // another page, or USB, changed something
    from = to = [];
    showLook();
  });
  live.addEventListener("hands", e => takeHands(e.data));
  live.addEventListener("move", e => {
    const m = JSON.parse(e.data), list = lists[Motion.isDance(m.name) ? "choreographies" : "transitions"];
    list.feel.run(m.name, m.time, m.at - STEP_MS, m.total);   // the picture is that late
  });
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
  from = to.length === next.length ? between(progress()) : next;
  to = next;
  stepStart = performance.now();
  $("clock").classList.remove("old");
  $("liveNote").hidden = true;
  requestDraw();
  drawRunning();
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

// --- The clock in the middle (views.js) ---

const view = createFlatView($("live"));
view.onTap = i => tapped(i);
let editing = null;          // {width, height} while the arrangement is being set (arrange.js)

// The part of the look the picture needs. While the arrangement is being set, the
// grid is the one on the page, not yet the clock's.
function showLook() {
  const grid = editing || look || { width: 8, height: 3 };   // before the first message: the usual clock
  const count = grid.width * grid.height, { length, thick, backs, hands } = look || { length: 90, thick: 10, backs: ["#000000"], hands: ["#ffffff"] };
  const fill = colors => Array.from({ length: count }, (_, i) => colors[i] || colors[0]);   // while a larger grid is chosen
  view.setLook({ width: grid.width, height: grid.height, length, thick, backs: fill(backs), hands: fill(hands) });
  const other = !!look && (look.width !== 8 || look.height !== 3);
  $("sizeHint").hidden = !other;
  if (other) $("sizeHint").textContent = `No digits for ${look.width * look.height} displays yet. The hands end in a pattern.`;
}

// --- Light and dark. Each browser remembers its own choice: light, dark, like the
//     device, or like the clock: dark during the hours of its night mode ---

const deviceDark = matchMedia("(prefers-color-scheme: dark)");
const remembered = name => { try { return localStorage[name]; } catch { return undefined; } };   // not allowed on a sign-in page
const remember = (name, value) => { try { localStorage[name] = value; } catch { /* see above */ } };
const THEME_NOTES = { light: "", dark: "", device: "Light or dark as your phone or computer.",
                      clock: "Dark between the two times above, also if the night mode is off." };
function setTheme() {
  const wanted = remembered("theme") || "device";
  const dark = wanted === "dark" || (wanted === "device" && deviceDark.matches) || (wanted === "clock" && remembered("night") === "1");
  $("pageTheme").value = wanted;
  $("themeNote").textContent = THEME_NOTES[wanted];
  document.documentElement.dataset.theme = dark ? "dark" : "light";
  view.setTheme(dark);
}
$("pageTheme").onchange = () => { remember("theme", $("pageTheme").value); setTheme(); };
deviceDark.onchange = setTheme;
setTheme();

// --- Panels. The address remembers the open one: /#display. So "back" on a
//     phone closes it.

const PANELS = ["movement", "look", "display", "night", "arrange", "wifi", "developer"];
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
    showKind();
    if (name === "arrange") beginArrange();
    if (before === "arrange") endArrange();
  };
  const calm = matchMedia("(prefers-reduced-motion: reduce)").matches;
  if (!document.startViewTransition || calm || document.hidden) return change();
  const root = document.documentElement.classList;
  root.add("moving");
  const moving = showPanel.last = document.startViewTransition(change);
  moving.ready.catch(() => {});                      // cut short by the next one
  moving.finished.finally(() => { if (showPanel.last === moving) root.remove("moving"); });
}
addEventListener("hashchange", showPanel);
for (const a of document.querySelectorAll('a[href^="#"]')) a.onclick = () => { cameFromClock = true; };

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
  box.className = select.className.replace("choose", "choice");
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

// The two kinds of movement, each with its tiles and its curve (movement.js). The
// page shows the kind that the clock uses. The keys are also the API's names.
const play = name => send("/api/play", { name }, "Plays as soon as the hands rest.");
function createList(kind, tilesBox, feelBox) {
  const path = "/api/" + kind;
  const list = { ticked: [] };     // names of the chosen ones
  list.tiles = createTiles($(tilesBox), kind, {
    onToggle: names => { list.ticked = names; send(path, { ticked: names.join(" ") }); },
    onPlay: name => { if (list.choose) list.choose(name); play(name); },
  });
  const feelOf = s => ({ duration: s.duration, hold: s.hold, speedup: s.speedup, brake: s.brake, ending: s.ending, size: s.size });
  list.setTicked = s => { list.ticked = s.ticked.split(" "); list.tiles.set(list.ticked); };
  if (kind === "transitions") {             // one feel for all of them
    list.feel = createFeel($(feelBox), kind, changed => { send(path, changed); list.tiles.feel(list.feel.get()); });
    list.set = s => { list.setTicked(s); list.feel.set(feelOf(s)); list.tiles.feel(list.feel.get()); };
    return list;
  }
  // Every choreography has its own. #dance says which one the diagram shows.
  const feels = {}, names = [...$("dance").options].map(o => o.value);
  list.feel = createFeel($(feelBox), kind, changed => {
    const name = $("dance").value;
    Object.assign(feels[name], changed);
    list.tiles.feel(feels[name], name);
    send(path, { name, ...changed });
  });
  list.choose = name => { $("dance").value = name; showChoices(); list.feel.set(feels[name]); list.feel.show(name); };
  $("dance").onchange = () => list.choose($("dance").value);
  $("danceAll").onclick = async () => {
    const { hold, ...rest } = list.feel.get();
    if (await send(path, { hold, ...rest }, "All five move like this now.")) loadSettings();
  };
  list.set = s => {
    list.setTicked(s);
    for (const name of names) { feels[name] = feelOf(s[name]); list.tiles.feel(feels[name], name); }
    list.choose($("dance").value);
  };
  return list;
}
const lists = { transitions: createList("transitions", "tiles", "feel"),
                choreographies: createList("choreographies", "danceTiles", "danceFeel") };

function showKind() {
  const kind = $("kind").value;
  for (const [name, { tiles }] of Object.entries(lists)) {
    $(name).hidden = name !== kind;
    tiles.show(shown === "movement" && name === kind);
  }
  $("kindNote").textContent = (kind === "transitions" ? "The hands go straight to the new time."
    : "The hands form a figure first. Then they turn to the new time.") + " The clock picks one of the chosen at random.";
}
$("kind").onchange = () => { showKind(); send("/api/kind", values("kind")); };

const UNITS = { width: " px", length: " %", brightness: " %", nightBright: " %", speed: " °/s", deg1: "°", deg2: "°" };
const showValue = id => {
  const e = $(id);
  $(id + "Out").textContent = e.value + UNITS[id];
  e.style.setProperty("--part", (e.value - e.min) / (e.max - e.min) * 100 + "%");
};
for (const id in UNITS) {
  $(id).addEventListener("input", () => showValue(id));
  showValue(id);
}

async function loadSettings() {
  try {
    const s = await (await fetch("/api/settings")).json();
    if (document.querySelector("input[type=range]:active")) { setTimeout(loadSettings, 500); return; }   // not under a finger
    revision = s.revision;
    lists.transitions.set(s);
    lists.choreographies.set(s.choreographies);
    for (const id of ["kind", "style", "hands", "hands2", "back", "back2", "gradient", "width", "length",
                      "brightness", "rotation", "vertical"]) $(id).value = s[id];
    $("nightOn").checked = s.night.on;
    $("nightFrom").value = s.night.from;
    $("nightTo").value = s.night.to;
    $("nightBright").value = s.night.brightness;
    $("nightCalm").checked = s.night.calm;
    for (const id in UNITS) showValue(id);
    nameSides();
    $("row0last").value = s.row0last;
    $("pos0last").value = s.pos0last;
    showGrid(s);
    showKind();
    showChoices();
    markLook();
    sayValues();
  } catch { setTimeout(loadSettings, 3000); }
}

// The values next to the clock.
function sayValues() {
  const kind = $("kind").value, { ticked } = lists[kind];
  $("sayMovement").textContent = `${ticked.length} ${ticked.length === 1 ? kind.slice(0, -1).replace("ie", "y") : kind}`;
  $("sayLook").textContent = $("style").selectedOptions[0].text;
  $("sayDisplay").textContent = `${$("brightness").value} %` + ($("nightOn").checked ? `, night from ${$("nightFrom").value}` : "");
  $("nightSay").textContent = $("nightOn").checked ? `Every night from ${$("nightFrom").value} until ${$("nightTo").value}, in the clock's local time.`
    : "Darker and calmer during the hours you choose.";
  $("nightBox").hidden = !$("nightOn").checked;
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
for (const id of ["hands", "hands2", "back", "back2", "width", "length"]) $(id).onchange = () => { markLook(); send("/api/look", values(id)); };
// The first time a gradient would end in the color it starts with: then it gets a visible end.
$("gradient").onchange = () => {
  const sent = ["gradient"];
  if ($("gradient").value !== "none" && $("hands").value === $("hands2").value && $("back").value === $("back2").value) {
    [$("hands2").value, $("back2").value] = ["#d3c1ff", $("back").value];
    sent.push("hands2", "back2");
  }
  markLook();
  send("/api/look", values(...sent));
};

// Finished colors: hands, background. With a gradient also its direction and the
// two colors at its end. Width and length stay as they are.
const LOOKS = [["Classic", "#ffffff", "#000000"], ["Sage", "#fffaf0", "#76967c"],
               ["Lilac", "#3a2d5c", "#d9ccf2"], ["Apricot", "#ffc7a6", "#21120f"],
               ["Sunset", "#ffc49b", "#160f1c", "right", "#c9a6ff", "#160f1c"],
               ["Aurora", "#b6f2d0", "#0b1420", "diagonal", "#a9c4ff", "#0b1420"],
               ["Mist", "#2f3350", "#f6cfd8", "right", "#2f3350", "#c3d6f5"],
               ["Meadow", "#24402f", "#f3ecc0", "diagonal", "#24402f", "#b5dcc0"]]
  .map(([name, hands, back, gradient = "none", hands2 = hands, back2 = back]) => ({ name, hands, back, gradient, hands2, back2 }));
LOOKS.forEach(({ name, ...look }, i) => {
  const b = document.createElement("button"), sloped = look.gradient === "diagonal" ? 1 : 0;
  const blend = (id, from, to) => `<linearGradient id="look-${id}${i}" gradientUnits="userSpaceOnUse" x1="4" y1="${sloped * 4}" x2="36" y2="${sloped * 36}"><stop stop-color="${from}"/><stop offset="1" stop-color="${to}"/></linearGradient>`;
  b.innerHTML = `<svg viewBox="0 0 40 40" aria-hidden="true">${blend("back", look.back, look.back2)}${blend("hand", look.hands, look.hands2)}<circle cx="20" cy="20" r="19" fill="url(#look-back${i})"/><path d="M6 20h14v-14M20 20l10 10" stroke="url(#look-hand${i})"/></svg>${name}`;
  b.setAttribute("role", "radio");
  b.onclick = () => { for (const id in look) $(id).value = look[id]; showChoices(); markLook(); send("/api/look", look); };
  $("looks").append(b);
});

// The clock stores 5 or 6 bits per color, so what comes back is a little different.
function markLook() {
  const near = (a, b) => [1, 3, 5].every(i => Math.abs(parseInt(a.slice(i, i + 2), 16) - parseInt(b.slice(i, i + 2), 16)) < 8);
  const shows = $("gradient").value;
  const ids = shows === "none" ? ["hands", "back"] : ["hands", "back", "hands2", "back2"];
  LOOKS.forEach((look, i) =>
    $("looks").children[i].setAttribute("aria-checked", look.gradient === shows && ids.every(id => near($(id).value, look[id]))));
  for (const e of document.querySelectorAll(".blend")) e.hidden = shows === "none";
}
for (const id of ["brightness", "rotation"]) $(id).onchange = () => send("/api/display", values(id));

// --- Night ---

const sendNight = (values, text) => send("/api/night", values, text);
$("nightOn").onchange = () => sendNight({ on: +$("nightOn").checked });
$("nightCalm").onchange = () => sendNight({ calm: +$("nightCalm").checked });
$("nightBright").onchange = () => sendNight({ brightness: $("nightBright").value });
for (const [id, name] of [["nightFrom", "from"], ["nightTo", "to"]]) $(id).onchange = () => {
  if ($("nightFrom").value === $("nightTo").value) { note("The two times must differ.", true); loadSettings(); return; }
  if ($(id).value) sendNight({ [name]: $(id).value });
};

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

// The stored rows say the size. The picker for a part of the grid has one
// button for each place.
function showGrid(s) {
  const rows = s.rows.split(" ").map(Number);
  let width = Math.max(...rows), height = rows.length;
  if (s.vertical) [width, height] = [height, width];
  $("gridSize").value = `${width}x${height}`;
  if (!$("gridSize").value) $("gridSize").value = "8x3";
  $("part").style.setProperty("--columns", width);
  $("part").replaceChildren(...Array.from({ length: width * height }, (_, i) => {
    const x = i % width, y = Math.floor(i / width), b = document.createElement("button");
    b.setAttribute("aria-label", `Column ${x}, row ${y}`);
    b.setAttribute("aria-pressed", x === s.viewx && y === s.viewy);
    b.onclick = async () => {
      if (await send("/api/view", { x, y }, "Shown until the next restart.")) loadSettings();
    };
    return b;
  }));
}
$("vertical").onchange = nameSides;
$("detail").onsubmit = async event => {
  event.preventDefault();
  const [width, height] = $("gridSize").value.split("x").map(Number);
  const rows = rowsOf({ width, height }, $("vertical").value === "1");
  if (await send("/api/layout", { rows, ...values("vertical", "row0last", "pos0last") })) loadSettings();
};

// --- Developer ---

const test = (values, text) => send("/api/test", values, text);

// What the clock does instead of showing the time. test: /api/state. A dial
// without a clock (null) shows the diagnostic screen or a widget.
function drawRunning() {
  const screens = to.filter(d => d === null).length;
  const parts = [{ wave: "Wave running", move: "Hands at fixed angles" }[state?.test],
                 screens && `Diagnostic screen on ${screens} ${screens === 1 ? "display" : "displays"}`].filter(Boolean);
  const text = parts.length ? parts.join(". ") + "." : "The clock shows the time.";
  if ($("running").textContent !== text) $("running").textContent = text;   // read aloud only when new
  $("backToTime").disabled = !parts.length;
}
$("backToTime").onclick = async () => {
  if (await test({ do: "diag", on: 0 })) test({ do: "time" }, "Back to the time.");
};
$("diagOn").onclick  = () => test({ do: "diag", on: 1 }, "Diagnostic screen on.");
$("diagOff").onclick = () => test({ do: "diag", on: 0 }, "Diagnostic screen off.");
$("wave").onclick = () => test({ do: "wave", speed: $("speed").value }, "The wave runs until “Back to the time”.");
$("move").onclick = () => test({ do: "move", ...values("deg1", "deg2") }, "The hands stay there until “Back to the time”.");

// A tap on the clock. i: the dial, or -1. By keyboard there is no dial.
function tapped(i) {
  if (shown === "arrange") { tapArrange(i); return; }
  if (!look || !to.length) return;
  if (shown !== "developer") {
    const kind = $("kind").value, { ticked } = lists[kind];
    if (ticked.length) lists[kind].tiles.play(ticked[Math.floor(Math.random() * ticked.length)]);
    return;
  }
  if (i < 0) return;
  const x = i % look.width, y = Math.floor(i / look.width);
  const on = to[i] ? 1 : 0;                        // a dial without a clock: switch it back
  test({ do: "diag", x, y, on }, `Diagnostic screen ${on ? "on" : "off"}: column ${x}, row ${y}.`);
}
$("clock").onclick = event => { if (event.detail === 0) tapped(-1); };   // the keyboard. Taps: view.onTap
