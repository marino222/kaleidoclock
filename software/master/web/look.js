// The "Look" panel: colors, gradients, digits and the size of the hands.
// The clock has one direction for both gradients. Hands or background without a
// gradient have the same color at both ends.
const Look = (() => {

// Finished looks: hands, background. With a gradient also its direction and the two
// colors at its end. Width and length stay as they are.
const LOOKS = [["Classic", "#ffffff", "#000000"], ["Sage", "#fffaf0", "#76967c"],
               ["Lilac", "#3a2d5c", "#d9ccf2"], ["Apricot", "#ffc7a6", "#21120f"],
               ["Sunset", "#ffc49b", "#160f1c", "right", "#c9a6ff", "#160f1c"],
               ["Aurora", "#b6f2d0", "#0b1420", "diagonal", "#a9c4ff", "#0b1420"],
               ["Mist", "#2f3350", "#f6cfd8", "right", "#2f3350", "#c3d6f5"],
               ["Meadow", "#24402f", "#f3ecc0", "diagonal", "#24402f", "#b5dcc0"]]
  .map(([name, hands, back, gradient = "none", hands2 = hands, back2 = back]) => ({ name, hands, back, gradient, hands2, back2 }));
const COLORS = ["hands", "hands2", "back", "back2"];
const SIDES = ["hands", "back"];
const NEW_END = { hands: "#c9a6ff", back: "#3b4f7a" };      // the end of a gradient that was just added
const DIRECTIONS = { right: "From the left to the right.", down: "From the top to the bottom.",
                     diagonal: "From the top left to the lower right.", centre: "From the centre outwards." };
const blends = { hands: false, back: false };               // has a gradient

const gradient = () => blends.hands || blends.back ? $("direction").value : "none";
const values = () => ({ ...Object.fromEntries(COLORS.map(id => [id, $(id).value])), gradient: gradient() });
const save = (sent, text) => send("/api/look", sent, text);

LOOKS.forEach(({ name, ...look }, i) => {
  const b = document.createElement("button"), sloped = look.gradient === "diagonal" ? 1 : 0;
  const blend = (id, from, to) => `<linearGradient id="look-${id}${i}" gradientUnits="userSpaceOnUse" x1="4" y1="${sloped * 4}" x2="36" y2="${sloped * 36}"><stop stop-color="${from}"/><stop offset="1" stop-color="${to}"/></linearGradient>`;
  b.innerHTML = `<svg viewBox="0 0 40 40" aria-hidden="true">${blend("back", look.back, look.back2)}${blend("hand", look.hands, look.hands2)}<circle cx="20" cy="20" r="19" fill="url(#look-back${i})"/><path d="M6 20h14v-14M20 20l10 10" stroke="url(#look-hand${i})"/></svg>${name}`;
  b.setAttribute("role", "radio");
  b.onclick = () => { take(look); show(); save(look); };
  $("looks").append(b);
});

function take(look) {
  for (const id of COLORS) $(id).value = look[id];
  for (const side of SIDES) blends[side] = look.gradient !== "none" && look[side] !== look[side + "2"];
  if (look.gradient !== "none") $("direction").value = look.gradient;
}

for (const side of SIDES) {
  for (const id of [side, side + "2"]) {
    $(id).oninput = () => { if (!blends[side]) $(side + "2").value = $(side).value; show(); };
    $(id).onchange = () => save(blends[side] ? { [id]: $(id).value } : { [side]: $(side).value, [side + "2"]: $(side).value });
  }
  const blend = on => () => {
    blends[side] = on;
    $(side + "2").value = on ? NEW_END[side] : $(side).value;
    show();
    save(values());                       // all of it: without a gradient the other ends mean nothing
  };
  $(side + "Add").onclick = blend(true);
  $(side + "One").onclick = blend(false);
}
$("direction").onchange = () => { show(); save({ gradient: gradient() }); };
$("travels").onchange = () => save({ travels: +$("travels").checked }, $("travels").checked ? "Saved. Tap the clock to see it." : "Saved.");
$("style").onchange = () => { show(); send("/api/style", { style: $("style").value }); };
for (const id of ["width", "length"]) $(id).onchange = () => save({ [id]: $(id).value });

// The clock stores 5 or 6 bits per color, so what comes back is a little different.
const near = (a, b) => [1, 3, 5].every(i => Math.abs(parseInt(a.slice(i, i + 2), 16) - parseInt(b.slice(i, i + 2), 16)) < 8);

function show() {
  const now = values();
  LOOKS.forEach((look, i) => $("looks").children[i].setAttribute("aria-checked",
    look.gradient === now.gradient && COLORS.every(id => near(now[id], look[id]))));
  for (const side of SIDES) {
    const on = blends[side], [from, to] = [now[side], now[side + "2"]];
    $(side + "Bar").style.background = on ? `linear-gradient(to right, ${from}, ${to})` : from;
    $(side + "2").hidden = $(side + "One").hidden = !on;
    $(side + "Add").hidden = on;
  }
  $("travelsBox").hidden = !blends.hands;
  $("directionBox").hidden = now.gradient === "none";
  $("directionNote").textContent = DIRECTIONS[$("direction").value];
  $("styleNote").textContent = $("style").value === "closed"
    ? "A third hand closes the gaps in 3, 4, 6, 8 and 9. Unused dials go dark."
    : "Two hands per dial, as in a real clock. Some digits have a small gap.";
  showChoices();
  const look = [...$("looks").children].findIndex(b => b.getAttribute("aria-checked") === "true");
  $("sayLook").textContent = look < 0 ? "Your own colors" : LOOKS[look].name;
}

return {
  // s: /api/settings
  set(s) {
    take(s);
    $("travels").checked = s.travels;
    $("style").value = s.style;
    for (const id of ["width", "length"]) { $(id).value = s[id]; showValue(id); }
    show();
  },
};
})();
