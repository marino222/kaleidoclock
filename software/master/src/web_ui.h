#pragma once

// Web UI: one page, served on port 80. Core 0 only.
//
// Serves the page, the Wi-Fi setup, the time zone, the live view and the master
// update. All other settings are in web_api. Calls the same functions as
// usb_cmd. http_server handles one request inside poll(). So everything is still
// changed from one task only, and no module on core 0 needs a lock.
//
//   GET  /            the page (web/, one file). The browser keeps it
//   GET  /api/state   version of the page, Wi-Fi state, network name, local time,
//                     time zone (JSON)
//   GET  /api/scan    networks in range. Starts a scan, the page asks again
//   POST /api/wifi    ssid, password -> wifi_link::join()
//   POST /api/forget  -> wifi_link::forget()
//   GET  /api/live    the live replica: an open connection -> replica
//   POST /api/zone    POSIX TZ line -> settings::setTimeZone()
//   POST /api/update  a new master firmware -> master_update. Not from the page:
//                     sent by PlatformIO, with the clock's password (X-Password)
// At home also under http://kaleidoclock.local.
// The page finds the browser's time zone and translates it into the TZ line.
// The master only ever sees the TZ line.
//
// While the AP is open, a DNS server answers every name with the clock's own
// address, so phones open the page by themselves (captive portal).
//
// No login. No answer ever contains a password. Every POST needs the header
// "X-Kaleidoclock: 1", which our page sends. Without it, any website open in a
// browser at home could send commands to the clock.

namespace web_ui {

// Called once by main.cpp, after wifi_link::begin().
void begin();

// Handles at most one request. A slow browser can hold up core 0 for a moment,
// never core 1. An update runs completely inside one call. Called in the control task loop.
void poll();

}  // namespace web_ui
