#pragma once
#include <stdint.h>

// Notices: short texts on the displays when the clock can't show the time, or
// needs the user. Core 0 only.
//
// Decides when which text is shown. widget_engine puts it on the nodes, as a
// small title with the value below it.
//
//   AP open                     node 1  Wi-Fi      <AP name>
//                               node 2  Password   <AP password>
//                               node 3  Open in browser  192.168.4.1
//   setup worked, for 30 s      node 1  Connected  <own address>
//   time unknown for 30 s       node 1  "No Wi-Fi" or "No time"
//   master update               all nodes  "Updating master", a bar, the percent
// Nodes are counted along the grid from the top left, row by row. Wi-Fi lost
// while the time is known shows nothing.
//
// When a notice ends, its nodes go back to the clock. A text widget that the
// user had on one of them is gone.

namespace notice {

// Watches wifi_link and time_source. Called in the control task loop.
void poll();

// From master_update. poll() does not run during an update, so these write at once.
void masterProgress(uint8_t percent);
void masterFailed();

}  // namespace notice
