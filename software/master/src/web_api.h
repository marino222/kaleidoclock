#pragma once
#include <WebServer.h>

// What the web page can read and set, apart from Wi-Fi, time zone and the live
// view (web_ui). Core 0 only. Calls the same functions as usb_cmd.
//
//   GET  /api/settings     everything below as JSON
//   POST /api/transitions  ticked (names, separated by spaces), duration, speedup, brake,
//                          ending, size
//   POST /api/play         name -> clock_engine::play()
//   POST /api/look         hands, back (colors), length, width
//   POST /api/style        style: mechanical or closed
//   POST /api/display      brightness, rotation
//   POST /api/layout       rows ("8 8 8"), vertical, row0last, pos0last (0 or 1)
//   POST /api/view         x, y                 development: settings::setView()
//   POST /api/test         do: time, wave (speed), move (deg1, deg2), diag (on; x and y,
//                          or all dials without them), numbers (on): notice::showNumbers()
// In transitions, look and display every value may be left out: it stays as it is.
// Answers: 200 "ok", or 400 with the reason. Nothing is changed then.

namespace web_api {

// Every POST needs this header, see web_ui.h.
constexpr const char* OWN_HEADER = "X-Kaleidoclock";

// False, and answered, if the request does not come from our page.
bool fromOurPage(WebServer& server);

// Adds the addresses above to the server. Called once by web_ui::begin().
void begin(WebServer& server);

}  // namespace web_api
