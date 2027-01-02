// The live picture of the clock, in two kinds of view with the same interface:
// create3dView() with WebGL2, createFlatView() with a 2D canvas as the fallback.
// Everything else stays inside this function: the page's scripts share globals.
const [create3dView, createFlatView] = (() => {

const DIAL = 240;                        // the flat view draws in pixels of one display
const calm = () => matchMedia("(prefers-reduced-motion: reduce)").matches;
const pixels = n => Math.round(n * Math.min(devicePixelRatio, 2));

// Gives the canvas as many pixels as it covers. false: it is not shown.
function fit(canvas) {
  const w = pixels(canvas.clientWidth), h = pixels(canvas.clientHeight);
  if (canvas.width !== w || canvas.height !== h) { canvas.width = w; canvas.height = h; }
  return w > 0 && h > 0;
}

// What both views share: one redraw per frame, taps and drags, cleaning up.
// hit(x, y): the dial at a screen position, -1 = the case, null = beside the clock.
// turn: {start, move, end} if the clock can be turned.
function base(canvas, hit, render, turn) {
  const off = new AbortController(), on = (type, fn) => canvas.addEventListener(type, fn, { signal: off.signal });
  let frame = 0, down = null;
  const view = {
    onTap: null,
    draw() { frame ||= requestAnimationFrame(now => { frame = 0; render(now); }); },
    dialAt: (x, y) => hit(x, y) ?? -1,
    destroy() { off.abort(); sizes.disconnect(); cancelAnimationFrame(frame); },
  };
  const sizes = new ResizeObserver(view.draw);
  sizes.observe(canvas);

  on("pointerdown", e => {
    if (!e.isPrimary || e.button || hit(e.clientX, e.clientY) === null) return;
    down = { id: e.pointerId, x: e.clientX, y: e.clientY, lastX: e.clientX, lastY: e.clientY, time: e.timeStamp, moved: false };
    canvas.setPointerCapture(e.pointerId);
    turn?.start();
  });
  on("pointermove", e => {
    if (e.pointerId !== down?.id) return;
    if (!down.moved && Math.hypot(e.clientX - down.x, e.clientY - down.y) >= 6) down.moved = true;
    else if (down.moved) turn?.move(e.clientX - down.lastX, e.clientY - down.lastY, e.timeStamp);
    down.lastX = e.clientX;
    down.lastY = e.clientY;
  });
  const release = e => {
    if (e.pointerId !== down?.id) return;
    const tap = e.type === "pointerup" && !down.moved && e.timeStamp - down.time < 500;
    down = null;
    turn?.end(e.timeStamp);
    if (tap) view.onTap?.(view.dialAt(e.clientX, e.clientY));
  };
  on("pointerup", release);
  on("pointercancel", release);
  return { view, off };
}

// Setters compare with what is shown, so that nothing is drawn twice.
function setters(view, changed) {
  let seen = {};
  const set = name => value => {
    const text = JSON.stringify(value);
    if (seen[name] === text) return;
    seen[name] = text;
    changed(name, value);
    view.draw();
  };
  view.setLook = set("look");
  view.setDials = set("dials");
  view.setMarks = set("marks");
  view.setTheme = set("dark");
}

// A canvas with one square per dial, the text of the mark in its middle.
function writeMarks(g, marks, width, size, color) {
  g.fillStyle = color;
  g.textAlign = "center";
  g.textBaseline = "middle";
  g.font = `600 ${size * .55}px system-ui, sans-serif`;
  marks.forEach((text, i) => {
    if (text != null) g.fillText(text, (i % width + .5) * size, (Math.floor(i / width) + .53) * size, size * .7);
  });
}

// --- Flat ---

// The hand's color mixed with the background, as the displays do it.
function mix(back, color, level) {
  const part = i => {
    const b = parseInt(back.slice(i, i + 2), 16), c = parseInt(color.slice(i, i + 2), 16);
    return Math.round(b + (c - b) * level / 255);
  };
  return `rgb(${part(1)} ${part(3)} ${part(5)})`;
}

function drawDial(g, look, dial, marked) {
  g.beginPath();
  g.arc(0, 0, DIAL / 2 - 4, 0, 2 * Math.PI);
  g.fillStyle = marked ? "#000" : look.back;
  g.fill();
  if (marked) return;
  if (dial === null) {               // a widget or the diagnostic screen: only marked
    g.lineWidth = 8; g.strokeStyle = "#4a4d52"; g.stroke();
    return;
  }
  if (!dial) return;                 // nothing known yet
  g.lineCap = "round";
  for (const [hand, like, level] of [[2, 0, dial.l[1]], [0, 0, dial.l[0]], [1, 1, dial.l[0]]]) {
    if (level < 1) continue;         // the order of the slave: hand 3 lies at the bottom
    const length = look.lengths[like] / 100 * DIAL / 2, angle = dial.a[hand] * Math.PI / 180;
    g.beginPath();
    g.moveTo(0, 0);
    g.lineTo(Math.sin(angle) * length, -Math.cos(angle) * length);
    g.lineWidth = look.widths[like];
    g.strokeStyle = mix(look.back, look.colors[like], level);
    g.stroke();
  }
}

function createFlatView(canvas) {
  let look, dials = [], marks = null;

  // Where the grid lies on the canvas, in any unit: the size of one dial and the corner.
  const place = (w, h) => {
    const size = Math.min(w / look.width, h / look.height);
    return [size, (w - size * look.width) / 2, (h - size * look.height) / 2];
  };
  const hit = (clientX, clientY) => {
    if (!look) return null;
    const box = canvas.getBoundingClientRect(), [size, left, top] = place(box.width, box.height);
    const x = (clientX - box.left - left) / size, y = (clientY - box.top - top) / size;
    if (!(x >= 0 && y >= 0 && x < look.width && y < look.height)) return null;
    return Math.hypot(x % 1 - .5, y % 1 - .5) > .5 - 4 / DIAL ? -1 : Math.floor(y) * look.width + Math.floor(x);
  };
  const render = () => {
    if (!look || !fit(canvas)) return;
    const g = canvas.getContext("2d"), [size, left, top] = place(canvas.width, canvas.height), scale = size / DIAL;
    g.setTransform(1, 0, 0, 1, 0, 0);
    g.clearRect(0, 0, canvas.width, canvas.height);
    for (let i = 0; i < look.width * look.height; i++) {
      g.setTransform(scale, 0, 0, scale, left + (i % look.width + .5) * size, top + (Math.floor(i / look.width) + .5) * size);
      drawDial(g, look, dials[i], marks);
    }
    if (!marks) return;
    g.setTransform(1, 0, 0, 1, left, top);
    writeMarks(g, marks, look.width, size, "#f1f1ef");
  };
  const { view } = base(canvas, hit, render);
  setters(view, (name, value) => {
    if (name === "look") look = value;
    else if (name === "dials") dials = value;
    else if (name === "marks") marks = value;
  });
  view.front = () => {};
  return view;
}

// --- 3D. Units: 1 = 100 mm, the front at z = 0, x to the right, y up ---

const PITCH = .41, RADIUS = .162, RIM = RADIUS + .01;      // from dial to dial, display, opening
const EDGE = .315, DEPTH = .16, ROUND = .07, BEVEL = .018; // outer dial to edge, case
const LENS = 1 / Math.tan(.2);                             // a long lens: little distortion
const REST = [-.35, .14], MAX_PITCH = 1.2, REST_AFTER = 5000;

const VERTEX = `#version 300 es
in vec3 p, n; uniform mat4 view; out vec3 q, k;
void main() { q = p; k = n; gl_Position = view * vec4(p, 1); }`;

// The lights stay with the room: "light" turns the clock's directions into the
// space the lights are given in. Dial data is a texture, so that one shader
// serves every grid, also with few uniforms.
const FRAGMENT = `#version 300 es
precision highp float; precision highp sampler2D;
in vec3 q, k; out vec4 o;
uniform mat3 light; uniform vec3 eye, body, back, color[2];
uniform vec2 size, grid, res; uniform float kind, sky, fade, marked, cell, len[2], wid[2];
uniform sampler2D dials, text;
const vec3 L = normalize(vec3(-.42, .58, .70));
float env(vec3 r) { return mix(.25, 1., smoothstep(-.3, .9, r.y)) * .5 + 1.6 * (1. - smoothstep(0., .12, max(abs(r.x + .35) - .3, abs(r.y - .62) - .1))); }
vec3 srgb(vec3 c) { return pow(c * (2.51 * c + .03) / (c * (2.43 * c + .59) + .14), vec3(1. / 2.2)); }
vec3 shade(vec3 n, vec3 v, float rough) {
  n = light * n; v = light * v;
  vec3 h = normalize(L + v); float nl = max(dot(n, L), 0.), f = .04 + .96 * pow(1. - max(dot(n, v), 0.), 5.);
  float s = pow(max(dot(n, h), 0.), mix(400., 14., rough)) * mix(3., .22, rough);
  return srgb(body * (nl * .9 + sky * (.6 + .4 * n.y)) + nl * s * f * 6. + f * env(reflect(-v, n)) * sky * (1. - rough * .6));
}
float box(vec2 p, vec2 half_, float r) { vec2 d = abs(p) - half_ + r; return length(max(d, 0.)) + min(max(d.x, d.y), 0.) - r; }
float cover(vec2 u, float angle, int like, float px) {
  vec2 d = vec2(sin(angle), cos(angle));
  return clamp(.5 - (length(u - d * clamp(dot(u, d), 0., len[like])) - wid[like]) / px, 0., 1.);
}
void main() {
  float w = length(fwidth(q.xy));
  if (kind > .5) {                              // the shadow on the wall, faded at the canvas edges
    vec2 border = min(gl_FragCoord.xy, res - gl_FragCoord.xy) / (.07 * min(res.x, res.y));
    float a = .42 * fade * (1. - smoothstep(-.12, .34, box(q.xy - vec2(.1, -.16), size - .12, 0.)));
    o = vec4(0, 0, 0, a * clamp(min(border.x, border.y), 0., 1.)); return; }
  vec3 v = normalize(eye - q), n = normalize(k), c = shade(n, v, .55);
  if (n.z > .999) {                             // the front: openings with a display behind
    vec2 at = clamp(floor(q.xy / ${PITCH} + grid / 2.), vec2(0), grid - 1.), s = q.xy - (at - (grid - 1.) / 2.) * ${PITCH};
    float r = length(s);
    vec2 t = s - v.xy / max(v.z, .25) * .012;   // the same view ray on the display, 1.2 mm behind
    vec2 u = t / ${RADIUS}; float px = w / ${RADIUS};
    ivec2 i = ivec2(at.x, grid.y - 1. - at.y);
    vec3 f = back;
    if (marked > .5) {
      f = vec3(.945) * textureLod(text, (vec2(i) + vec2(u.x, -u.y) * .5 + .5) / grid, log2(max(px * cell * .5, 1.))).a;
    } else {
      vec4 d = texelFetch(dials, i, 0);
      if (d.w < 0.) {                           // no clock here: a grey ring
        f = mix(f, vec3(.29, .30, .32), clamp(.5 - (abs(length(u) - .967) - .033) / px, 0., 1.));
      } else {
        float l3 = floor(d.w / 256.), l12 = d.w - l3 * 256.;
        if (l3 > 0.) f = mix(f, mix(back, color[0], l3 / 255.), cover(u, d.z, 0, px));
        if (l12 > 0.) {
          f = mix(f, mix(back, color[0], l12 / 255.), cover(u, d.x, 0, px));
          f = mix(f, mix(back, color[1], l12 / 255.), cover(u, d.y, 1, px));
        }
      }
    }
    vec3 m = light * v;                         // the glass mirrors a little of the room
    float glare = (.04 + .5 * pow(1. - max(v.z, 0.), 5.)) * env(vec3(-m.xy, m.z)) * sky * .5;
    f += (1. - f) * min(1., .02 + srgb(vec3(glare)).x);
    f = mix(f, shade(normalize(vec3(-t, .35 * ${RADIUS})), v, .6) * .85, smoothstep(${RADIUS}, ${RADIUS} + w, length(t)));
    c = mix(c, shade(normalize(vec3(-s / max(r, 1e-4), 1.)), v, .4), 1. - smoothstep(${RIM}, ${RIM} + .006, r));
    c = mix(c, f, 1. - smoothstep(${RIM} - w, ${RIM}, r));
  } else if (n.z < -.999) {                     // the back cover: a seam and the cable outlet
    c = shade(n, v, .75);
    float e = box(q.xy, size - .07, .04);
    c *= 1. - .65 * (1. - smoothstep(.002, .002 + w, abs(e)));
    c += .06 * (1. - smoothstep(.002, .002 + w, abs(e + .006)));
    vec2 p = q.xy - vec2(0, .15 - size.y); float r = length(p);
    c = mix(c, shade(normalize(vec3(-p / max(r, 1e-4), -1.)), v, .5), 1. - smoothstep(.06 - w, .06, r));
    c = mix(c, vec3(.015), 1. - smoothstep(.042 - w, .042, r));
  }
  o = vec4(c, 1);
}`;

// Triangles of the case (position, normal), then the two of the wall.
function mesh(hx, hy) {
  const ring = [], v = [];             // the outline: direction and corner
  for (let c = 0; c < 4; c++) for (let i = 0; i <= 12; i++) {
    const a = (c + i / 12) * Math.PI / 2;
    ring.push([Math.cos(a), Math.sin(a), c === 1 || c === 2 ? -1 : 1, c > 1 ? -1 : 1]);
  }
  const profile = [];                  // front to back: [inset, z, normal outwards, normal z]
  for (const back of [false, true]) for (let i = 0; i <= 5; i++) {
    const a = (back ? 5 - i : i) / 5 * Math.PI / 2, inset = BEVEL * (1 - Math.sin(a)), z = BEVEL * (1 - Math.cos(a));
    profile.push([inset, back ? z - DEPTH : -z, Math.sin(a), back ? -Math.cos(a) : Math.cos(a)]);
  }
  const push = ([x, y, sx, sy], [inset, z, out, nz]) =>
    v.push(sx * (hx - ROUND) + x * (ROUND - inset), sy * (hy - ROUND) + y * (ROUND - inset), z, x * out, y * out, nz);
  ring.forEach((a, i) => {
    const b = ring[(i + 1) % ring.length];
    for (const [end, z, nz] of [[profile[0], 0, 1], [profile.at(-1), -DEPTH, -1]]) {
      v.push(0, 0, z, 0, 0, nz);
      push(a, end); push(b, end);
    }
    for (let j = 1; j < profile.length; j++) {
      const p = profile[j - 1], q = profile[j];
      push(a, p); push(a, q); push(b, q); push(a, p); push(b, q); push(b, p);
    }
  });
  for (const [x, y] of [[-1, -1], [1, -1], [1, 1], [-1, -1], [1, 1], [-1, 1]]) {
    v.push(x * (hx + .8), y * (hy + .8), -DEPTH, 0, 0, 1);
  }
  return new Float32Array(v);
}

// The camera's axes (right, up, towards the eye) in the clock's coordinates.
function axes(yaw, pitch) {
  const cy = Math.cos(yaw), sy = Math.sin(yaw), cp = Math.cos(pitch), sp = Math.sin(pitch);
  return [[cy, 0, -sy], [-sy * sp, cp, -cy * sp], [sy * cp, sp, cy * cp]];
}
const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const wrap = a => Math.atan2(Math.sin(a), Math.cos(a));

function compile(gl) {
  const program = gl.createProgram();
  for (const [type, source] of [[gl.VERTEX_SHADER, VERTEX], [gl.FRAGMENT_SHADER, FRAGMENT]]) {
    const shader = gl.createShader(type);
    gl.shaderSource(shader, source);
    gl.compileShader(shader);
    gl.attachShader(program, shader);
    gl.deleteShader(shader);
  }
  gl.linkProgram(program);
  return gl.getProgramParameter(program, gl.LINK_STATUS) ? program : null;
}

function create3dView(canvas) {
  let gl, program;
  try {
    gl = canvas.getContext("webgl2");
    program = gl && compile(gl);
  } catch { /* blocked */ }
  if (!program) return null;
  gl.useProgram(program);

  const at = {};
  for (const name of "view light eye body back color size grid res kind sky fade marked cell len wid dials text".split(" ")) {
    at[name] = gl.getUniformLocation(program, name);
  }
  const buffer = gl.createBuffer();
  gl.bindBuffer(gl.ARRAY_BUFFER, buffer);
  for (const [name, offset] of [["p", 0], ["n", 12]]) {
    const slot = gl.getAttribLocation(program, name);
    gl.enableVertexAttribArray(slot);
    gl.vertexAttribPointer(slot, 3, gl.FLOAT, false, 24, offset);
  }
  const textures = [0, 1].map(unit => {
    const texture = gl.createTexture();
    gl.activeTexture(gl.TEXTURE0 + unit);
    gl.bindTexture(gl.TEXTURE_2D, texture);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, unit ? gl.LINEAR_MIPMAP_LINEAR : gl.NEAREST);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, unit ? gl.LINEAR : gl.NEAREST);
    return texture;
  });
  gl.uniform1i(at.dials, 0);
  gl.uniform1i(at.text, 1);
  gl.enable(gl.BLEND);
  gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
  gl.enable(gl.DEPTH_TEST);

  let look, dials = [], marks = null, dark = false;
  let hx = 0, hy = 0, vertices = 0;

  // The two textures follow the grid: one texel, or one square of text, per dial.
  function uploadDials() {
    const { width, height } = look, data = new Float32Array(width * height * 4), rad = Math.PI / 180;
    for (let i = 0; i < width * height; i++) {
      const d = dials[i];
      if (d === null) data[i * 4 + 3] = -1;
      else if (d) data.set([d.a[0] * rad, d.a[1] * rad, d.a[2] * rad, Math.round(d.l[0]) + 256 * Math.round(d.l[1])], i * 4);
    }
    gl.activeTexture(gl.TEXTURE0);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA32F, width, height, 0, gl.RGBA, gl.FLOAT, data);
  }
  function uploadMarks() {
    gl.uniform1f(at.marked, marks ? 1 : 0);
    if (!marks) return;
    const { width, height } = look, cell = Math.min(128, Math.floor(2048 / Math.max(width, height)));
    const page = document.createElement("canvas");
    page.width = width * cell;
    page.height = height * cell;
    writeMarks(page.getContext("2d"), marks, width, cell, "#fff");
    gl.activeTexture(gl.TEXTURE1);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, page);
    gl.generateMipmap(gl.TEXTURE_2D);
    gl.uniform1f(at.cell, cell);
  }
  function takeLook(next) {
    const grown = !look || next.width !== look.width || next.height !== look.height;
    look = next;
    const rgb = c => [1, 3, 5].map(i => parseInt(c.slice(i, i + 2), 16) / 255);
    gl.uniform3fv(at.back, rgb(look.back));
    gl.uniform3fv(at.color, [...rgb(look.colors[0]), ...rgb(look.colors[1])]);
    // In radii of the display: the end of the line, and half its width
    gl.uniform1fv(at.len, look.lengths.map(l => l / 100));
    gl.uniform1fv(at.wid, look.widths.map(w => w / DIAL));
    if (!grown) return;
    hx = (look.width - 1) / 2 * PITCH + EDGE;
    hy = (look.height - 1) / 2 * PITCH + EDGE;
    const data = mesh(hx, hy);
    vertices = data.length / 6;
    gl.bufferData(gl.ARRAY_BUFFER, data, gl.STATIC_DRAW);
    gl.uniform2f(at.size, hx, hy);
    gl.uniform2f(at.grid, look.width, look.height);
    uploadDials();
    uploadMarks();
  }

  // --- The camera. It steps back as far as the turned case needs, and never
  //     comes closer than at rest: an edge-on clock must not jump at the eye.

  let [yaw, pitch] = REST;
  const needed = (rot, aspect) => {
    let far = 0;
    for (const x of [-hx, hx]) for (const y of [-hy, hy]) for (const z of [-DEPTH / 2, DEPTH / 2]) {
      const p = [x, y, z];
      far = Math.max(far, dot(rot[2], p) + Math.max(Math.abs(dot(rot[0], p)) / aspect, Math.abs(dot(rot[1], p))) * LENS / .9);
    }
    return far;
  };
  function camera(aspect) {
    const rot = axes(yaw, pitch), distance = Math.max(needed(axes(...REST), aspect), needed(rot, aspect));
    const eye = rot[2].map(x => x * distance);
    eye[2] -= DEPTH / 2;                 // the clock turns about its middle
    return { rot, distance, eye };
  }

  // The first thing a ray from the eye hits: a dial on the front, the case or nothing.
  function hit(clientX, clientY) {
    const area = canvas.getBoundingClientRect();
    if (!look || !area.width || !area.height) return null;
    const aspect = area.width / area.height, { rot, eye } = camera(aspect);
    const x = ((clientX - area.left) / area.width * 2 - 1) * aspect / LENS, y = (1 - (clientY - area.top) / area.height * 2) / LENS;
    const ray = [0, 1, 2].map(i => rot[0][i] * x + rot[1][i] * y - rot[2][i]);
    let enter = 0, leave = Infinity;
    [[-hx, hx], [-hy, hy], [-DEPTH, 0]].forEach(([low, high], i) => {
      const a = (low - eye[i]) / ray[i], b = (high - eye[i]) / ray[i];
      enter = Math.max(enter, Math.min(a, b));
      leave = Math.min(leave, Math.max(a, b));
    });
    if (enter > leave) return null;
    const [px, py, pz] = eye.map((e, i) => e + ray[i] * enter);
    if (pz < -1e-6) return -1;
    const { width, height } = look;
    const column = Math.floor(px / PITCH + width / 2), row = Math.floor(py / PITCH + height / 2);
    if (column < 0 || row < 0 || column >= width || row >= height) return -1;
    const inside = Math.hypot(px - (column - (width - 1) / 2) * PITCH, py - (row - (height - 1) / 2) * PITCH) <= RIM;
    return inside ? (height - 1 - row) * width + column : -1;
  }

  // --- Turning: by hand, on with some inertia, later back to rest ---

  let speed = null;                // [yaw, pitch] per second while it spins on
  let glide = null;                // an eased way to a pose
  let front = false, held = false, moved = 0, before = 0, rest = 0;
  const clamp = p => Math.max(-MAX_PITCH, Math.min(MAX_PITCH, p));

  function turnTo([toYaw, toPitch]) {
    speed = glide = null;
    const way = [wrap(toYaw - yaw), toPitch - pitch];
    if (calm()) { yaw += way[0]; pitch += way[1]; }
    else if (Math.abs(way[0]) + Math.abs(way[1]) > 1e-3) glide = { start: performance.now(), from: [yaw, pitch], way };
    view.draw();
  }
  const turn = {
    start() {
      clearTimeout(rest);
      if (front) return;
      held = true;
      speed = glide = null;
      moved = 0;
    },
    move(dx, dy, time) {
      if (!held || front) return;
      const y = -dx * .009, p = clamp(pitch + dy * .007) - pitch, dt = Math.max(time - moved, 16) / 1000;
      yaw += y;
      pitch += p;
      const last = moved && time - moved < 80 ? speed : null;
      speed = [y / dt, p / dt].map((s, i) => last ? (s + last[i]) / 2 : s);
      moved = time;
      view.draw();
    },
    end(time) {
      held = false;
      if (front) return;
      if (calm() || time - moved > 80) speed = null;
      before = performance.now();
      clearTimeout(rest);
      rest = setTimeout(turnTo, REST_AFTER, REST);
      view.draw();
    },
  };

  function move(now) {
    if (speed && !held) {
      const dt = Math.max(0, Math.min(.05, (now - before) / 1000)), keep = Math.exp(-dt / .3);
      yaw += speed[0] * dt;
      pitch = clamp(pitch + speed[1] * dt);
      speed = speed.map(s => s * keep);
      if (Math.hypot(...speed) < .03) speed = null;
    }
    before = now;
    if (glide) {
      const t = Math.max(0, Math.min(1, (now - glide.start) / 1000)), eased = t * t * (3 - 2 * t);
      [yaw, pitch] = glide.from.map((from, i) => from + glide.way[i] * eased);
      if (t === 1) glide = null;
    }
  }

  function render(now) {
    move(now);
    if (!look || !fit(canvas) || gl.isContextLost()) return;
    const w = gl.drawingBufferWidth, h = gl.drawingBufferHeight, aspect = w / h;
    const { rot, distance, eye } = camera(aspect);
    const reach = Math.hypot(hx, hy) + 1, near = Math.max(.1, distance - reach), far = distance + reach + 1;
    const matrix = [];                   // column by column
    for (let c = 0; c < 4; c++) {
      const x = c < 3 ? rot[0][c] : rot[0][2] * DEPTH / 2, y = c < 3 ? rot[1][c] : rot[1][2] * DEPTH / 2;
      const z = c < 3 ? rot[2][c] : rot[2][2] * DEPTH / 2 - distance;
      matrix.push(x * LENS / aspect, y * LENS, z * (far + near) / (near - far) + (c === 3 ? 2 * far * near / (near - far) : 0), -z);
    }
    gl.viewport(0, 0, w, h);
    gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    gl.uniformMatrix4fv(at.view, false, matrix);
    // At rest the lights are given in the clock's own coordinates
    const still = axes(...REST), light = [];
    for (let c = 0; c < 3; c++) for (let r = 0; r < 3; r++) light.push(still.reduce((sum, axis, i) => sum + axis[r] * rot[i][c], 0));
    gl.uniformMatrix3fv(at.light, false, light);
    gl.uniform3fv(at.eye, eye);
    gl.uniform2f(at.res, w, h);
    gl.uniform3fv(at.body, dark ? [.014, .0145, .016] : [.011, .011, .012]);
    gl.uniform1f(at.sky, dark ? .55 : 1);
    // The shadow goes as the clock turns away: gone from about 70 degrees on
    const fade = Math.max(0, Math.min(1, (rot[2][2] - .3) / .35));
    if (fade) {
      gl.uniform1f(at.fade, fade);
      gl.uniform1f(at.kind, 1);
      gl.depthMask(false);
      gl.drawArrays(gl.TRIANGLES, vertices - 6, 6);
      gl.depthMask(true);
    }
    gl.uniform1f(at.kind, 0);
    gl.drawArrays(gl.TRIANGLES, 0, vertices - 6);
    if (glide || (speed && !held)) view.draw();
  }

  const { view, off } = base(canvas, hit, render, turn);
  setters(view, (name, value) => {
    if (name === "look") takeLook(value);
    else if (name === "dials") { dials = value; if (look) uploadDials(); }
    else if (name === "marks") { marks = value; if (look) uploadMarks(); }
    else dark = value;
  });
  view.front = on => {
    if (on === front) return;
    front = on;
    held = false;
    clearTimeout(rest);
    turnTo(on ? [0, 0] : REST);
  };

  // The page still scrolls if the finger starts beside the clock.
  canvas.addEventListener("touchstart", e => {
    if (!front && hit(e.touches[0].clientX, e.touches[0].clientY) !== null) e.preventDefault();
  }, { passive: false, signal: off.signal });
  canvas.addEventListener("webglcontextlost", e => { e.preventDefault(); view.onLost?.(); }, { signal: off.signal });

  const stop = view.destroy;
  view.destroy = () => {
    stop();
    clearTimeout(rest);
    gl.deleteBuffer(buffer);
    gl.deleteProgram(program);
    for (const texture of textures) gl.deleteTexture(texture);
    gl.getExtension("WEBGL_lose_context")?.loseContext();
  };
  return view;
}

return [create3dView, createFlatView];
})();
