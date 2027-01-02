// The guide for a new clock: displays, time zone, Wi-Fi. It only leads through
// the panels that are there anyway.
//
// The Wi-Fi comes last: once the clock has joined it, its own access point
// closes, and the phone loses this page.

const STEPS = [["arrange", "Displays"], ["zone", "Time zone"], ["wifi", "Wi-Fi"]];
let guiding = false;
let step = 0;

function startGuide() {
  guiding = true;
  step = 0;
  showStep();
}

function nextStep() {
  step++;
  if (step < STEPS.length) showStep(); else endGuide();
}

function endGuide() {
  guiding = false;
  showBoxes();
}

// Time zone and Wi-Fi share a panel. In the guide only one of the two is shown.
function showBoxes() {
  const name = guiding ? STEPS[step][0] : "";
  document.body.classList.toggle("guide", guiding);
  $("wifiBox").hidden = name === "zone";
  $("zoneBox").hidden = name === "wifi";
  $("zoneNext").hidden = name !== "zone";
  $("keepWifi").hidden = name !== "wifi" || state?.wifi !== "connected";
  $("title-wifi").textContent = name === "zone" ? "Time zone" : name === "wifi" ? "Wi-Fi" : "Wi-Fi and time";
  for (const p of document.querySelectorAll(".steps")) {
    p.hidden = !guiding;
    p.replaceChildren(...STEPS.map(([, title], i) => {
      const e = document.createElement("span");
      e.textContent = title;
      e.className = i === step ? "now" : i < step ? "done" : "";
      return e;
    }));
  }
}

function showStep() {
  const panel = STEPS[step][0] === "arrange" ? "arrange" : "wifi";
  if (location.hash === "#" + panel) $("panel").scrollTop = 0;
  else location.replace("#" + panel);       // "back" leaves the guide instead of stepping through it
  showBoxes();
}

$("zoneNext").onclick = () => $("zone").onchange().then(nextStep);
$("keepWifi").onclick = () => closePanel();
$("guide").onclick = startGuide;
addEventListener("hashchange", () => { if (guiding && !["#arrange", "#wifi"].includes(location.hash)) endGuide(); });

showBoxes();
setView(stored("view") !== "flat");
showPanel();
refresh();
loadSettings();
checkLive();
