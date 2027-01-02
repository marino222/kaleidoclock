#pragma once
#include <NetworkClient.h>

// The live replica in the web UI: sends what the displays show to every open
// page, about 20 times per second. Core 0 only.
//
// The page shows the whole grid, by grid position. So the 2x2 with the layout
// 8 x 3 still gives all 24 dials, whatever settings::setView() says.
//
// One open connection per page (GET /api/live, server-sent events).
// Messages:
//   look   JSON: grid size, colors and sizes of the hands, and
//          settings::revision(). First, and again after every change of a setting
//   colors the colors of the hands, while they travel with a minute change
//   hands  the angles and levels of all dials, and which dials show a widget
//
// Sending never waits. If a page is too slow, it misses an update and gets the
// next one. After 5 s without progress its connection is closed. Nothing is
// sent while no page is open, during a search for networks, and while memory is
// short.

namespace replica {

constexpr uint8_t  MAX_VIEWERS = 2;     // each one holds a connection and some RAM
constexpr uint32_t PERIOD_MS   = 50;

// Takes over the connection of a request from web_ui and keeps it open.
// False if MAX_VIEWERS pages are open already.
bool addViewer(NetworkClient client);

// Sends the next update when it is due. Called in the control task loop.
void poll();

}  // namespace replica
