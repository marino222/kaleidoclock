// The arrangement: tells the clock how its displays are wired, by tapping.
//
// The ADDR chain always starts in a corner and runs along the first row. So two
// taps say everything: where display 1 is (the corner) and where display 2 is
// (the direction). The real displays show the two numbers meanwhile. They are
// right even when the stored arrangement is wrong (notice::showNumbers).

// The clocks that exist, width x height. The firmware refuses other sizes.
const SIZES = [[8, 3], [6, 8], [12, 6], [6, 12]];
let first = -1, second = -1;     // tapped dials, -1 = not yet

// The "rows" of /api/layout: how many displays each row has.
const rowsOf = ({ width, height }, vertical) =>
  Array(vertical ? width : height).fill(vertical ? height : width).join(" ");

// One button per size, with a small drawing of its grid.
for (const [width, height] of SIZES) {
  const b = document.createElement("button");
  const dots = Array.from({ length: width * height }, (_, i) => `<circle cx="${i % width + .5}" cy="${Math.floor(i / width) + .5}" r=".4"/>`);
  b.innerHTML = `<svg viewBox="0 0 ${width} ${height}" style="width:${width * 5}px;height:${height * 5}px" aria-hidden="true">${dots.join("")}</svg>` +
                `<b>${width} × ${height}</b><span>${width * height} displays</span>`;
  b.setAttribute("role", "radio");
  b.onclick = () => { editing = { width, height }; restartArrange(); };
  $("sizeBox").append(b);
  $("gridSize").append(new Option(`${width} × ${height}, ${width * height} displays`, `${width}x${height}`));
}

function beginArrange() {
  const known = look && SIZES.some(([w, h]) => w === look.width && h === look.height);
  editing = known ? { width: look.width, height: look.height } : { width: 8, height: 3 };
  restartArrange();
  test({ do: "numbers", on: 1 }, "The displays show 1 and 2.");
}

function endArrange() {
  editing = null;
  view.setMarks(null);
  showLook();
  post("/api/test", { do: "numbers", on: 0 }).catch(() => {});   // they also end by themselves
}

function restartArrange() {
  first = second = -1;
  showLook();
  drawArrange();
}

const beside = (a, b) => {       // "across", "down" or "" if b is no neighbour of a
  const w = editing.width, dx = Math.abs(a % w - b % w), dy = Math.abs(Math.floor(a / w) - Math.floor(b / w));
  return dx === 1 && dy === 0 ? "across" : dx === 0 && dy === 1 ? "down" : "";
};

function isCorner(i) {
  const { width: w, height: h } = editing, x = i % w, y = Math.floor(i / w);
  return (x === 0 || x === w - 1) && (y === 0 || y === h - 1);
}

function tapArrange(i) {
  if (i < 0 || (second >= 0)) return;
  if (first < 0) {
    if (!isCorner(i)) { note("Display 1 is always in a corner. Is the size right?", true); return; }
    first = i;
  } else {
    if (i === first) { first = -1; drawArrange(); return; }      // changed their mind
    if (!beside(first, i)) { note("Display 2 is always right next to display 1.", true); return; }
    second = i;
  }
  drawArrange();
}

// The values of /api/layout.
function arrangement() {
  const { width: w, height: h } = editing, x = first % w, y = Math.floor(first / w);
  const down = beside(first, second) === "down";
  const right = x === w - 1, bottom = y === h - 1;
  return { rows: rowsOf(editing, down), vertical: +down,
           row0last: +(down ? right : bottom), pos0last: +(down ? bottom : right) };
}

// The number of every display, as it follows from the two taps.
function numbersOf({ vertical, row0last, pos0last }) {
  const { width: w, height: h } = editing;
  return Array.from({ length: w * h }, (_, i) => {
    const x = i % w, y = Math.floor(i / w), row = vertical ? x : y, pos = vertical ? y : x;
    const rows = vertical ? w : h, length = vertical ? h : w;
    return String((row0last ? rows - 1 - row : row) * length + (pos0last ? length - 1 - pos : pos) + 1);
  });
}

function drawArrange() {
  const { width, height } = editing;
  const done = second >= 0;
  SIZES.forEach(([w, h], i) => $("sizeBox").children[i].setAttribute("aria-checked", w === width && h === height));
  $("noTime").hidden = width === 8 && height === 3;
  $("arrangeSay").textContent = done ? "These are the numbers of all displays. Number 1 and 2 have to match the real ones."
    : first < 0 ? "Look at the real clock: where is the 1? Tap that display here."
    : "And where is the 2?";
  $("turnBox").hidden = $("arrangeSave").hidden = !done;
  $("arrangeAgain").hidden = first < 0;
  view.setMarks(done ? numbersOf(arrangement())
    : Array.from({ length: width * height }, (_, i) => i === first ? "1" : first >= 0 && beside(first, i) || first < 0 && isCorner(i) ? "?" : null));
}

$("arrangeAgain").onclick = restartArrange;
$("turn").onclick = async () => {
  const rotation = (Number($("rotation").value) + 1) % 4;
  if (await send("/api/display", { rotation }, "Turned.")) { $("rotation").value = rotation; showChoices(); }
};
$("arrangeSave").onclick = async () => {
  if (!await send("/api/layout", arrangement())) return;
  loadSettings();
  if (guiding) nextStep(); else closePanel();
};
