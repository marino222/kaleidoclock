#include "notice.h"

#include <Arduino.h>
#include "clock_engine.h"
#include "settings.h"
#include "time_source.h"
#include "widget_engine.h"
#include "wifi_link.h"

namespace notice {

namespace {

constexpr uint32_t    NO_TIME_AFTER_MS = 30000;          // since power-on
constexpr const char* AP_ADDRESS       = "192.168.4.1";  // the ESP32's own address in its AP

enum Kind : uint8_t {
    KIND_NONE,
    KIND_SETUP,       // AP open: how to join
    KIND_CONNECTED,   // the setup worked
    KIND_NO_WIFI,
    KIND_NO_TIME,     // Wi-Fi is there, but no NTP answer
    KIND_UPDATING
};

Kind    shown      = KIND_NONE;
uint8_t usedNodes  = 0;       // the first n nodes carry the notice
uint8_t gridWidth  = 0;
uint8_t gridHeight = 0;

// The n-th node from the top left, row by row.
mailbox::GridPos nodeAt(uint8_t n) { return {uint8_t(n % gridWidth), uint8_t(n / gridWidth)}; }

// The table in the header. The first match wins.
Kind wanted() {
    const wifi_link::State wifi = wifi_link::state();
    if (wifi == wifi_link::STATE_AP) return KIND_SETUP;
    if (wifi == wifi_link::STATE_CONNECTED && wifi_link::apOpen()) return KIND_CONNECTED;

    time_source::LocalTime t;
    if (time_source::now(&t) || millis() < NO_TIME_AFTER_MS) return KIND_NONE;
    return wifi == wifi_link::STATE_CONNECTED ? KIND_NO_TIME : KIND_NO_WIFI;
}

uint8_t nodesFor(Kind kind) {
    switch (kind) {
        case KIND_NONE:     return 0;
        case KIND_SETUP:    return 3;
        case KIND_UPDATING: return gridWidth * gridHeight;
        default:            return 1;
    }
}

// On a grid with fewer nodes the last texts are missing: widget_engine refuses
// a position outside the grid.
void show(Kind kind) {
    for (uint8_t n = 0; n < usedNodes; n++) clock_engine::clockAt(nodeAt(n));
    shown     = kind;
    usedNodes = nodesFor(kind);
    switch (kind) {
        case KIND_SETUP:
            widget_engine::titled(nodeAt(0), "Wi-Fi",    wifi_link::apName());
            widget_engine::titled(nodeAt(1), "Password", wifi_link::apPassword());
            widget_engine::titled(nodeAt(2), "Open in browser", AP_ADDRESS);
            break;
        case KIND_CONNECTED: widget_engine::titled(nodeAt(0), "Connected", wifi_link::address()); break;
        case KIND_NO_WIFI:   widget_engine::text(nodeAt(0), "No Wi-Fi"); break;
        case KIND_NO_TIME:   widget_engine::text(nodeAt(0), "No time");  break;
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
    if (readGridSize()) {
        shown     = KIND_NONE;
        usedNodes = 0;
    }
    const Kind kind = wanted();
    if (kind != shown) show(kind);
}

void masterProgress(uint8_t percent) {
    if (shown != KIND_UPDATING) show(KIND_UPDATING);
    for (uint8_t n = 0; n < usedNodes; n++) {
        widget_engine::progress(nodeAt(n), "Updating", "master", percent);
    }
}

void masterFailed() {
    show(KIND_NONE);   // poll() decides again
}

}  // namespace notice
