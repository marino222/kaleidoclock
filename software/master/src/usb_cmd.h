#pragma once

// Text commands over USB (Serial, 115200). Core 0 only.
//
// One line per command, ended with Enter. Every command gets exactly one reply
// line: "ok", the requested values, or "error <reason>". Nothing else is
// printed, so a script can read the replies line by line.
//
// usb_cmd only calls settings, clock_engine and widget_engine (exception: diag,
// see below). The web UI (web_api) calls the same functions.
//
// Slice 1 commands (the full set is in README.md, USB commands):
//   layout v first first 3 3 3 3 3 3 3 3
//                           rows h/v, row 0 first/last, pos 0 first/last, then
//                           the nodes per row. Only the sizes of settings::isSize()
//   rotation 1              display rotation 0..3
//   brightness 70           0..100 %
//   repeat 5                repeat period P in seconds
//   info                    all settings in one line
//
// Slice 2 commands. Curves: linear, ease (ease-in-out), bounce. Ramp and
// curve are optional: without them a change happens at once.
//   wave 90 [ms curve]      wave test pattern, hand 1 at 90 degrees/s. wave 0 stops
//   move 90 180 [ms curve]  all hands to 90 and 180 degrees
//   time                    back to the time
//   style closed            digits closed (third hand) or mechanical (two hands)
//   level lively            which movements run at the minute change: lively
//                           (the choreographies), calm (the transitions except
//                           direct), time (only direct) or mix (your own)
//   mix waves line          the movements of the mix, one or more: direct turn
//                           oppose line right centre wave waves circle spiral
//                           loom star
//   pace 2                  0..4, very slow .. very fast
//   movement line 16 0 40 40 smooth 3   changes one movement: seconds for all of
//                           it, seconds of pause on the figure, speeding up and
//                           braking in %, the ending (smooth swing bounce), its
//                           size in degrees
//   travels 1               1 = the hands' gradient moves once through the clock
//                           with every minute change, 0 = it stands still
//   play line               shows a movement now
//   look ffffff 000000 90 10  color of the hands and the background, length in %,
//                           width in px. Ends a gradient
//   gradient right 000000 ffffff   from the colors of look to these two (hands,
//                           background): right down diagonal centre. Or: none
//   night 22:00 07:00 10 1  night mode: from, to, brightness in %, 1 = calm
//                           movement. Or: night on, night off
//   view 6 0                development: the array shows the grid from x = 6, y = 0
//                           on. Not stored (settings::setView)
//
// Slice 3: one node at a time, by its grid position.
//   diag 1 0 1 / diag all 0 diagnostic screen on (1) or off (0)
//   text 1 0 22°C           text widget. The text is the rest of the line, spaces included
//   clock 1 0               that node back to the clock
//
// usb_cmd calls settings, clock_engine and widget_engine. The one exception:
// diag goes to mailbox::setDiagMode() directly. It is neither a setting nor
// content, and a module of its own would hold one line.
//
// Slice 4: the slave update. Sent by software/slave/tools/bus_update.py.
//   u <size> <crc>          replies "ready", then reads <size> raw bytes (the
//                           gzip image). No byte for 2 s: "error timeout".
//                           Then "crc ok", "round 1/3" .. "round 3/3",
//                           "install", "done". Errors: "error size",
//                           "error memory", "error crc".
// Wi-Fi. The quotes are needed: names and passwords may contain spaces.
//   wifi "name" "password"  joins this network. Open network: ""
//                           A " inside one of them works only on the setup page
//   forget                  erases it and opens the access point
//   zone CET-1CEST,M3.5.0,M10.5.0/3   time zone as a POSIX TZ line
//
// From "ready" to "done" every other command gets "busy". The clock keeps
// running during the upload and stops for the rounds, the install and the wait.

namespace usb_cmd {

// Opens Serial. Called once by main.cpp.
void begin();

// Reads what arrived and runs every complete line. Never waits for input.
// Called in a loop by the control task on core 0.
void poll();

}  // namespace usb_cmd
