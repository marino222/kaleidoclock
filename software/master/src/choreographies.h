#pragma once
#include <stdint.h>
#include "mailbox.h"
#include "transitions.h"

// The choreographies of the minute change: the hands first form a figure, hold
// it, and then turn to the new time. Core 0. No hardware and no time in here, as
// in transitions.h. clock_engine decides when one runs, clock_animator runs it.
//
// The figures and the ways they end come from clockclock24-replica
// (github.com/marino222/clockclock24-replica, GPL-3.0, based on the work of
// Vallasc). There they are written for 8 x 3 motors, here for any grid.

namespace choreographies {

// New ones are added at the end: the numbers are stored in NVS.
enum Choreography : uint8_t {
    WAVES  = 0,   // all hands vertical. Then clockwise, column after column
    CIRCLE = 1,   // circles around the middle. Then the two hands of a dial turn against each other
    SPIRAL = 2,   // all hands point to the middle. Then clockwise, from the middle outwards
    LOOM   = 3,   // horizontal lines. Then against each other, the lower rows mirrored
    STAR   = 4,   // one X per digit. Then against each other, its left and right half mirrored
    COUNT  = 5
};

// Angles of hands 1 and 2 of the dial at `pos` in the figure. Also used as a
// resting pattern on grids without digits.
void figure(Choreography c, mailbox::GridPos pos, uint8_t width, uint8_t height, float deg[2]);

// What one dial does: to the figure, then to the target.
struct Plan {
    mailbox::Segment segments[mailbox::HANDS][2];
    mailbox::Fade    fade;
};

// Plans the dial at `pos`, as transitions::plan(). durationMs is for all of it,
// holdMs of it for the pause. Of the rest, 35 % is the way to the figure. It
// speeds up and brakes evenly: the feel is only for the turn to the time.
Plan plan(Choreography c, mailbox::GridPos pos, uint8_t width, uint8_t height,
          const transitions::Target& target, uint32_t startMs, uint32_t durationMs, uint32_t holdMs);

// As transitions::pick(). last: COUNT = none.
Choreography pick(uint8_t ticked, Choreography last, uint32_t random);

// Short names for USB and the web page: waves circle spiral loom star.
const char* name(Choreography c);
bool        fromName(const char* text, Choreography* out);

}  // namespace choreographies
