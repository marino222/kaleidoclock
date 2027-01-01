#pragma once
#include <stdint.h>

// Wi-Fi: joins the home network, or opens the clock's own access point for the
// setup. Core 0 only.
//
// Access point (AP) rules, counted from power-on:
//   no network stored            AP at once
//   no connection for 3 min      AP, while it keeps trying the stored network
//   join() without success       AP after 30 s: the user is there and can try again
//   forget()                     AP at once
//   connected once               otherwise no AP until the next power-on.
//                                A lost connection is retried silently
// So a new router password needs no USB: unplug the clock, plug it in, wait.
//
// Keeps its own values in NVS, apart from `settings`: the passwords never
// appear in settings::get(), `info` or the web UI. They are not encrypted.
//
// Not named "wifi": wifi.h and the library's WiFi.h are the same file on
// Windows and macOS.

namespace wifi_link {

constexpr uint32_t AP_AFTER_MS      = 180000;   // a router may boot slower than the clock
constexpr uint32_t JOIN_TIMEOUT_MS  = 30000;    // join() without success: open the AP
constexpr uint32_t AP_LINGER_MS     = 30000;    // the AP stays open this long after a success,
                                                // so the phone still sees the result
constexpr uint8_t  MAX_SSID         = 32;       // bytes, limits of the Wi-Fi standard
constexpr uint8_t  MAX_PASSWORD     = 63;
constexpr uint8_t  MIN_PASSWORD     = 8;        // or empty: an open network
constexpr uint8_t  AP_PASSWORD_LEN  = 10;

enum State : uint8_t {
    STATE_CONNECTING = 0,   // trying the stored network
    STATE_CONNECTED  = 1,
    STATE_AP         = 2    // setup: AP open. Keeps trying a stored network
};

// Starts to connect, or opens the AP. Makes the AP password at the first start
// of a new clock: random, without characters that look alike (0 O, 1 l I).
// Called once by main.cpp, after settings::begin().
void begin();

// Connects, retries, opens and closes the AP. Never waits for the network, but
// switching the radio over can take some 100 ms.
// Called in the control task loop.
void poll();

State state();

// True while the AP is open: in STATE_AP, and for AP_LINGER_MS in STATE_CONNECTED.
bool apOpen();

// Stores the network and connects to it, instead of the old one. An open AP
// closes AP_LINGER_MS after that worked. Without success within JOIN_TIMEOUT_MS
// the AP opens, or stays open, for another try.
// False if a length is outside the limits above.
bool join(const char* ssid, const char* password);

// Erases the stored network and opens the AP.
void forget();

// Valid until the next call of poll().
const char* ssid();         // the stored network, "" if none
const char* apName();       // "Kaleidoclock"
const char* apPassword();   // for the displays and master_update. Never for usb_cmd or web_ui
const char* address();      // own IP address, "" without a connection

}  // namespace wifi_link
