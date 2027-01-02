#pragma once
#include <stdint.h>
#include "mailbox.h"
#include "movements.h"

// Clock mode: decides what the hands do and when. Core 0.
//
// Writes the clock look (CLOCK_INIT) of every node and the motion into the
// mailbox. Never sees the angles: clock_animator on core 1 runs the motion.
//
// Three motions:
//   time   the digits (digits.h). Runs after power-on. Each minute change
//          starts early and ends exactly at second 0. Between them the hands rest.
//          movements.h says which ways there may run. The colors can travel
//          with them (settings::Look)
//          A grid without digits shows a pattern instead, another one every minute
//   wave   test pattern: shows ramps, sync and orientation in one movement
//   move   all hands to fixed angles
// wave and move are for tests. They run until showTime() or a restart.

namespace clock_engine {

// Writes the look to every node. The hands stand still at 0 degrees.
// Called once by main.cpp, after settings::begin().
void begin();

// The look of the node at `pos`: colors, lengths and widths of the hands. Hand 3
// looks like hand 1. With a gradient (settings::Look) every node has its own colors,
// and while they travel, its own color now.
protocol::ClockInitData lookAt(mailbox::GridPos pos);

// Counts up whenever travelling colors changed a node. For the web page's live view.
uint16_t colorSteps();

// The latest minute change, also one by play(). For the web page, which shows it.
struct Movement {
    uint16_t    id;             // counts up. 0 = none yet
    const char* name;           // as in movements::name()
    uint8_t     hour, minute;   // where the hands go
    uint32_t    startMs, ms;    // millis()
};
const Movement& movement();

// Called in the control task loop. Notices a change of the grid size and then
// writes the look to every node again and restarts the current motion.
// Shows the time: prepares the next minute change, and turns the hands straight
// to the right time within 3 s when it jumps (first NTP answer, time zone) or
// when the digit style changes (settings::setDigitStyle). Writes the look again
// when it changes (settings::setLook).
void poll();

// Back to the time after wave() or move(). Time unknown: the hands turn as the
// ring that widget_engine::ring() draws.
void showTime();

// True while the clock wants to show the time but doesn't know it yet. notice
// then puts the ring on the displays.
bool isWaiting();

// Shows a movement: the hands go back one minute and come
// forward again with it. If a minute change is running or comes too soon, they
// wait for it, or it takes this one. Ends a wave or a move.
// False if the time is unknown.
bool play(movements::Number movement);

// What runs instead of the time: "wave", "move", or "" for the time.
const char* test();

// The node at `pos` back to the clock, e.g. after a widget. Writes its look
// again: CLOCK_INIT also switches the mode. Its hands are already right, they
// kept turning under the widget. False if pos is outside the grid.
bool clockAt(mailbox::GridPos pos);

// Wave: each node first turns to an offset of (x + y) * 45 degrees (1 s,
// ease-in-out), then hand 1 turns at degPerS, hand 2 backwards at half of it.
// If a wave is already running, only the speed changes: within rampMs, along
// `curve`. rampMs = 0: at once. degPerS = 0 stops.
// False if degPerS is outside -720..720 or rampMs above 60000.
bool wave(float degPerS, uint32_t rampMs, mailbox::Curve curve);

// All hands to deg1 (hand 1) and deg2 (hand 2), the shortest way, within ms
// along `curve`. Ends a wave: a turning wave first brakes to 0 within 0.5 s,
// because a move starts from speed 0 (mailbox.h, Segment).
// False if an angle is outside 0..359 or ms above 60000.
bool move(float deg1, float deg2, uint32_t ms, mailbox::Curve curve);

}  // namespace clock_engine
