#include "notice.h"

#include <Arduino.h>
#include <WiFi.h>
#include "clock_engine.h"
#include "grid_map.h"
#include "settings.h"
#include "time_source.h"
#include "widget_engine.h"
#include "wifi_link.h"

namespace notice {

namespace {

constexpr uint32_t    NO_TIME_AFTER_MS = 30000;          // since power-on
constexpr uint32_t    NUMBERS_MS       = 600000;
constexpr const char* AP_ADDRESS       = "192.168.4.1";  // the ESP32's own address in its AP
constexpr const char* AP_PAGE          = "http://192.168.4.1";

enum Kind : uint8_t {
    KIND_NONE,
    KIND_SETUP,       // AP open: how to join
    KIND_JOINED,      // a phone is in the AP: how to open the page
    KIND_CONNECTED,   // the setup worked
    KIND_NO_WIFI,
    KIND_NO_TIME,     // Wi-Fi is there, but no NTP answer
    KIND_NUMBERS,
    KIND_UPDATING
};

// What the nodes without a text of their own show.
enum Rest : uint8_t { REST_CLOCK, REST_RING, REST_DARK };

Kind     shown       = KIND_NONE;
Rest     shownRest   = REST_CLOCK;
uint8_t  usedNodes   = 0;      // the first n nodes carry the notice
uint8_t  gridWidth   = 0;
uint8_t  gridHeight  = 0;
uint16_t revision    = 0;      // of the settings, when the notice was drawn
bool     numbers     = false;
uint32_t numbersMs   = 0;      // when they were switched on

// The n-th node from the top left, row by row. On a small array that shows a part
// of a large grid (settings::setView), from the top left of that part.
mailbox::GridPos nodeAt(uint8_t n) {
    const mailbox::GridPos view = settings::view();
    return {uint8_t((n % gridWidth + view.x) % gridWidth), uint8_t((n / gridWidth + view.y) % gridHeight)};
}

// The table in the header. The first match wins.
Kind wantedKind() {
    if (numbers && millis() - numbersMs > NUMBERS_MS) numbers = false;
    if (numbers) return KIND_NUMBERS;
    const wifi_link::State wifi = wifi_link::state();
    if (wifi == wifi_link::STATE_AP) return WiFi.softAPgetStationNum() > 0 ? KIND_JOINED : KIND_SETUP;
    if (wifi == wifi_link::STATE_CONNECTED && wifi_link::apOpen()) return KIND_CONNECTED;

    if (!clock_engine::isWaiting() || millis() < NO_TIME_AFTER_MS) return KIND_NONE;
    return wifi == wifi_link::STATE_CONNECTED ? KIND_NO_TIME : KIND_NO_WIFI;
}

Rest wantedRest(Kind kind) {
    if (kind == KIND_NUMBERS) return REST_DARK;
    if (!clock_engine::isWaiting()) return REST_CLOCK;
    const bool setup = kind == KIND_SETUP || kind == KIND_JOINED;
    return setup && wifi_link::ssid()[0] == '\0' ? REST_DARK : REST_RING;
}

uint8_t nodesFor(Kind kind) {
    switch (kind) {
        case KIND_NONE:
        case KIND_NUMBERS:  return 0;
        case KIND_SETUP:
        case KIND_JOINED:   return 3;
        case KIND_UPDATING: return gridWidth * gridHeight;
        default:            return 1;
    }
}

void showRest(mailbox::GridPos pos, Rest rest) {
    if (rest == REST_CLOCK) clock_engine::clockAt(pos);
    if (rest == REST_RING)  widget_engine::ring(pos);
    if (rest == REST_DARK)  widget_engine::dark(pos);
}

// Name and password of the AP as phones read them from a QR code. Neither
// contains a character with a meaning there (\ ; , " :).
void joinCode(mailbox::GridPos pos) {
    char text[protocol::MAX_QR_TEXT + 1];
    snprintf(text, sizeof(text), "WIFI:T:WPA;S:%s;P:%s;;", wifi_link::apName(), wifi_link::apPassword());
    widget_engine::qr(pos, text);
}

// By address, not by position: these two are right with any stored layout.
void showNumberNodes() {
    mailbox::Settings s = settings::toMailbox(settings::get());
    s.viewX = settings::view().x;
    s.viewY = settings::view().y;
    const grid_map::Map map = grid_map::build(s);
    for (uint8_t a = 0; a < 2 && a < map.nodeCount; a++) {
        const uint8_t i = map.gridIndexOf[a];
        widget_engine::text({uint8_t(i % gridWidth), uint8_t(i / gridWidth)}, a == 0 ? "1" : "2");
    }
}

// On a grid with fewer nodes the last texts are missing: widget_engine refuses
// a position outside the grid.
void show(Kind kind, Rest rest) {
    // Between two notices the other nodes stay as they are: one may show a text of the user.
    const uint8_t all     = gridWidth * gridHeight;
    const uint8_t touched = rest == REST_CLOCK && shownRest == REST_CLOCK ? usedNodes : all;
    const uint8_t used    = nodesFor(kind);
    for (uint8_t n = used; n < touched; n++) showRest(nodeAt(n), rest);
    shown     = kind;
    shownRest = rest;
    usedNodes = used;
    switch (kind) {
        case KIND_SETUP:
            joinCode(nodeAt(0));
            widget_engine::login(nodeAt(1), "Wi-Fi", wifi_link::apName(), "Password", wifi_link::apPassword());
            widget_engine::titled(nodeAt(2), "Open in browser", AP_ADDRESS);
            break;
        case KIND_JOINED:
            widget_engine::qr(nodeAt(0), AP_PAGE);
            widget_engine::titled(nodeAt(1), "Open in browser", AP_ADDRESS);
            showRest(nodeAt(2), rest);
            break;
        case KIND_CONNECTED: widget_engine::titled(nodeAt(0), "Connected", wifi_link::address()); break;
        case KIND_NO_WIFI:   widget_engine::text(nodeAt(0), "No Wi-Fi"); break;
        case KIND_NO_TIME:   widget_engine::text(nodeAt(0), "No time");  break;
        case KIND_NUMBERS:   showNumberNodes(); break;
        case KIND_UPDATING:  break;   // masterProgress() fills the nodes
        case KIND_NONE:      break;
    }
}

// True if the grid has another size. The mailbox has then set every node back
// to the clock, and the notice with it.
bool readGridSize() {
    const mailbox::Settings s = settings::toMailbox(settings::get());
    const bool changed = s.gridWidth != gridWidth || s.gridHeight != gridHeight;
    gridWidth  = s.gridWidth;
    gridHeight = s.gridHeight;
    return changed;
}

}  // namespace

void poll() {
    bool again = false;
    if (readGridSize()) {
        again     = shown != KIND_NONE || shownRest != REST_CLOCK;
        shown     = KIND_NONE;
        shownRest = REST_CLOCK;
        usedNodes = 0;
    }
    if (settings::revision() != revision) {        // another orientation moves the numbers
        revision = settings::revision();
        again   |= shown == KIND_NUMBERS;
    }
    const Kind kind = wantedKind();
    const Rest rest = wantedRest(kind);
    if (again || kind != shown || rest != shownRest) show(kind, rest);
}

void showNumbers(bool on) {
    numbers   = on;
    numbersMs = millis();
}

void masterProgress(uint8_t percent) {
    if (shown != KIND_UPDATING) show(KIND_UPDATING, shownRest);
    for (uint8_t n = 0; n < usedNodes; n++) {
        widget_engine::progress(nodeAt(n), "Updating", "master", percent);
    }
}

void masterFailed() {
    show(KIND_NONE, REST_CLOCK);   // poll() decides again
}

}  // namespace notice
