#pragma once

// Decides what is on screen (core 1). The views draw it.
//
// Owns the display. status_view, clock_face and widget_view get it through
// their begin(). Priority, highest first:
//
//   0. Firmware update  "Update" with progress bar, "ready", "failed" or "too big".
//                       Above the version error: a node on an old protocol is
//                       exactly the one being updated
//   1. Version error    "Protocol vX, expected vY"
//   2. No address       dot, after 5 s "No address"
//   3. Diagnostic mode  "Node #s", row, pos, lost, skipped
//   4. Mode             clock (once angles arrived) or widget, whichever init came last
//   5. Nothing yet      dot, after 5 s the dot and the firmware version
//
// The 5 s start at boot, or when the address is lost (start_screen.h). Both
// dots are the same screen: nothing is redrawn between them.

namespace renderer {

// Starts the display. Call after core 0 has set the ready flag.
void begin();

// Takes the mailbox and draws what changed, as in phase 3.2:
// text screens only when they change, the clock and a ring on every new angle.
// Pauses 200 µs if nothing changed. Returns after one pass.
void draw();

}  // namespace renderer
