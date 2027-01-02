// The live picture of the clock, seen from the front, on a 2D canvas.
// Everything else stays inside this function: the page's scripts share globals.
const createFlatView = (() => {

// The real clock, in mm (mechanical/): from dial to dial, outer dial to the edge,
// corner of the case, radius of the opening and of the lit display.
const PITCH = 41, EDGE = 32, CORNER = 15, OPENING = 16.5, LIT = 16;
const HALF = 120;                     // hand widths are in pixels of a 240 px display
const TURN = 2 * Math.PI;

// A very fine grain for the matte case.
const grain = document.createElement("canvas");
grain.width = grain.height = 64;
for (let i = 0, g = grain.getContext("2d"); i < 900; i++) {
  g.fillStyle = i % 2 ? "rgb(255 255 255 / .03)" : "rgb(0 0 0 / .12)";
  g.fillRect(Math.random() * 64, Math.random() * 64, 1, 1);
}

// The hand's color mixed with the background, as the displays do it.
function mix(back, color, level) {
  const part = i => {
    const b = parseInt(back.slice(i, i + 2), 16), c = parseInt(color.slice(i, i + 2), 16);
    return Math.round(b + (c - b) * level / 255);
  };
  return `rgb(${part(1)} ${part(3)} ${part(5)})`;
}

// color: of this dial. With a gradient every dial has its own.
function drawHands(g, look, color, back, dial) {
  for (const [hand, level] of [[2, dial.l[1]], [0, dial.l[0]], [1, dial.l[0]]]) {
    if (level < 1) continue;         // the order of the slave: hand 3 lies at the bottom
    const length = look.length / 100 * HALF, angle = dial.a[hand] * Math.PI / 180;
    g.beginPath();
    g.moveTo(0, 0);
    g.lineTo(Math.sin(angle) * length, -Math.cos(angle) * length);
    g.lineWidth = look.thick;
    g.strokeStyle = mix(back, color, level);
    g.stroke();
  }
}

// A gradient from the top left to the lower right, where the light goes.
function slope(g, x, y, w, h, from, to) {
  const fill = g.createLinearGradient(x, y, x + w, y + h);
  fill.addColorStop(0, from);
  fill.addColorStop(1, to);
  return fill;
}

return canvas => {
  let look, dials = [], marks = null, dark = false;
  let frame = 0, seen = {};
  const still = document.createElement("canvas");    // all that does not move
  let stillFor = "", lit;                            // lit: the area of all displays

  const size = () => [(look.width - 1) * PITCH + 2 * EDGE, (look.height - 1) * PITCH + 2 * EDGE];
  const centre = i => [EDGE + i % look.width * PITCH, EDGE + Math.floor(i / look.width) * PITCH];
  const count = () => look.width * look.height;

  // Case, openings and glass. k: canvas pixels per mm.
  function drawStill(k) {
    const [w, h] = size(), g = still.getContext("2d");
    still.width = canvas.width;
    still.height = canvas.height;
    g.fillStyle = slope(g, 0, 0, still.width, still.height, dark ? "#242528" : "#2a2b2e", dark ? "#151618" : "#1a1b1d");
    g.fillRect(0, 0, still.width, still.height);
    g.fillStyle = g.createPattern(grain, "repeat");
    g.fillRect(0, 0, still.width, still.height);
    g.scale(k, k);

    g.beginPath();                                   // the bevel catches the light
    g.roundRect(.4, .4, w - .8, h - .8, CORNER - .4);
    g.lineWidth = .8;
    g.strokeStyle = slope(g, 0, 0, w * .6, h, dark ? "rgb(255 255 255 / .3)" : "rgb(255 255 255 / .24)", "rgb(255 255 255 / .04)");
    g.stroke();

    const disc = (x, y, r, fill) => { g.beginPath(); g.arc(x, y, r, 0, TURN); g.fillStyle = fill; g.fill(); };
    lit = new Path2D();
    for (let i = 0; i < count(); i++) {
      const [x, y] = centre(i);
      disc(x, y, OPENING, "#08080a");
      disc(x, y, LIT, marks ? "#000" : look.backs[i]);
      // The front plate stands 1 mm above the glass: a shadow at the top left
      const shade = g.createRadialGradient(x + 1.2, y + 1.6, LIT - 2.2, x + .5, y + .7, OPENING + .6);
      shade.addColorStop(0, "rgb(0 0 0 / 0)");
      shade.addColorStop(1, "rgb(0 0 0 / .6)");
      disc(x, y, OPENING, shade);
      disc(x, y, LIT, slope(g, x - LIT, y - LIT, 2 * LIT, 2 * LIT, "rgb(255 255 255 / .045)", "rgb(255 255 255 / 0)"));
      g.beginPath();                                 // and light on the lower right edge
      g.arc(x, y, OPENING, -.1, .6 * Math.PI);
      g.lineWidth = .4;
      g.strokeStyle = "rgb(255 255 255 / .13)";
      g.stroke();
      if (dials[i] === null && !marks) {             // a widget or the diagnostic screen
        g.beginPath();
        g.arc(x, y, LIT - .8, 0, TURN);
        g.lineWidth = 1.1;
        g.strokeStyle = "#5a5e64";
        g.stroke();
      }
      const px = x * k, py = y * k;
      lit.moveTo(px + LIT * k, py);
      lit.arc(px, py, LIT * k, 0, TURN);
    }
    if (!marks) return;
    g.fillStyle = "#f1f1ef";
    g.textAlign = "center";
    g.textBaseline = "middle";
    g.font = `600 ${PITCH * .46}px system-ui, sans-serif`;
    marks.forEach((text, i) => {
      const [x, y] = centre(i);
      if (text != null) g.fillText(text, x, y + 1, LIT * 1.6);
    });
  }

  function render() {
    frame = 0;
    const dense = Math.min(devicePixelRatio, 2);
    const cw = Math.round(canvas.clientWidth * dense), ch = Math.round(canvas.clientHeight * dense);
    if (!look || !cw || !ch) return;
    if (canvas.width !== cw || canvas.height !== ch) { canvas.width = cw; canvas.height = ch; }
    const g = canvas.getContext("2d"), k = cw / size()[0];
    const key = [cw, ch, look.width, look.height, look.backs, dark, marks, dials.map(d => +(d === null)).join("")].join();
    if (key !== stillFor) { stillFor = key; drawStill(k); }
    g.setTransform(1, 0, 0, 1, 0, 0);
    g.drawImage(still, 0, 0);
    if (marks) return;
    g.save();
    g.clip(lit);                                     // a thick hand ends where the display ends
    g.lineCap = "round";
    const scale = LIT * k / HALF;
    for (let i = 0; i < count(); i++) {
      if (!dials[i]) continue;
      const [x, y] = centre(i);
      g.setTransform(scale, 0, 0, scale, x * k, y * k);
      drawHands(g, look, look.hands[i], look.backs[i], dials[i]);
    }
    g.restore();
  }

  const draw = () => { frame ||= requestAnimationFrame(render); };
  new ResizeObserver(draw).observe(canvas);

  // The dial at a screen position, -1 = the case around them.
  function dialAt(clientX, clientY) {
    const box = canvas.getBoundingClientRect(), mm = size()[0] / box.width;
    const x = Math.floor(((clientX - box.left) * mm - EDGE) / PITCH + .5);
    const y = Math.floor(((clientY - box.top) * mm - EDGE) / PITCH + .5);
    return x >= 0 && y >= 0 && x < look.width && y < look.height ? y * look.width + x : -1;
  }

  // Setters compare with what is shown, so that nothing is drawn twice.
  const set = (name, take) => value => {
    const text = JSON.stringify(value);
    if (seen[name] === text) return;
    seen[name] = text;
    take(value);
    draw();
  };
  const view = {
    onTap: null,
    setLook: set("look", value => {
      look = value;
      // The stylesheet needs the shape of the case (size, shadow)
      const [w, h] = size(), root = document.documentElement.style;
      root.setProperty("--ratio", w / h);
      root.setProperty("--rx", CORNER / w * 100 + "%");
      root.setProperty("--ry", CORNER / h * 100 + "%");
    }),
    setDials: set("dials", value => dials = value),
    setMarks: set("marks", value => marks = value),
    setTheme: set("dark", value => dark = value),
  };
  canvas.onclick = e => { if (look) view.onTap?.(dialAt(e.clientX, e.clientY)); };
  return view;
};
})();
