#pragma once
#include <stdint.h>

// Notices: short texts on the displays when the clock can't show the time, or
// needs the user. Core 0 only.
//
// Decides when what is shown. widget_engine puts it on the nodes.
//
//   time unknown, since power-on   all nodes  a turning ring
//   for more than 30 s             node 1     "No Wi-Fi" or "No time", the others the ring
//   AP open                        node 1     QR code: joins the clock's Wi-Fi
//                                  node 2     its name and password, to type them in
//                                  node 3     the address of the page
//   a phone has joined it          node 1     QR code: opens the page
//                                  node 2     its address
//   setup worked, for 30 s         node 1     Connected  <own address>
//   the page asks (arrangement)    the first node of the ADDR chain "1", the next one "2"
//   master update                  all nodes  "Updating master", a bar, the percent
// Nodes are counted along the grid from the top left, row by row. In the setup of
// a new clock the other nodes are dark: nothing is loading, it waits for the user.
// Wi-Fi lost while the time is known shows nothing.
//
// When a notice ends, its nodes go back to the clock. A text widget that the
// user had on one of them is gone.

namespace notice {

// Watches wifi_link and time_source. Called in the control task loop.
void poll();

// For the arrangement in the web UI: the numbers 1 and 2 on the first two nodes of
// the chain, all others dark. They are right even if the stored layout is wrong.
// Ends by itself after 10 minutes, in case the page was simply closed.
void showNumbers(bool on);

// From master_update. poll() does not run during an update, so these write at once.
void masterProgress(uint8_t percent);
void masterFailed();

}  // namespace notice
