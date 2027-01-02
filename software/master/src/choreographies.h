#pragma once
#include <stdint.h>
#include "mailbox.h"
#include "transitions.h"

// The choreographies of the minute change: the hands first form a figure, hold
// it, and then turn to the new time. Core 0. No hardware and no time in here, as
// in transitions.h. clock_engine decides when one runs, clock_animator runs it.
//
// The figures and the movements come from clockclock24-replica
// (github.com/marino222/clockclock24-replica, GPL-3.0, based on the work of
// Vallasc). There they are written for 8 x 3 motors, here for any grid.
//
// What makes them beautiful there: a stepper motor drives every hand with the same
// speed and the same acceleration. So the two hands of a dial keep their angle to
// each other while they turn, and the hand with the shorter way stops first. Here
// it is the same. Only the speed differs: it is chosen so that the last hand
// arrives exactly at the end.

namespace choreographies {

// New ones are added at the end: the numbers are stored in NVS.
enum Choreography : uint8_t {
    WAVES  = 0,   // each dial a vertical line. Then clockwise, column after column
    CIRCLE = 1,   // circles around the middle. Then the two hands of a dial turn against each other
    SPIRAL = 2,   // all hands point to the middle. Then clockwise, from the middle outwards
    LOOM   = 3,   // horizontal lines. Then against each other, the lower rows mirrored
    STAR   = 4,   // one X per digit. Then against each other, its left and right half mirrored
    COUNT  = 5
};

// Angles of hands 1 and 2 of the dial at `pos` in the figure. Also used as a
// resting pattern on grids without digits.
void figure(Choreography c, mailbox::GridPos pos, uint8_t width, uint8_t height, float deg[2]);

// The timing, the same for all dials.
struct Course {
    uint32_t goMs;       // for a hand that is 180 degrees away from the figure. The others are there earlier
    uint32_t holdMs;     // from then on everything stands
    uint32_t feelMs;     // for Motion::feelMs: the turn to the time, without the ending
    uint32_t endingMs;
    float    speed;      // of every hand, degrees per ms
    float    rampMs;     // how much longer a hand takes because it speeds up and brakes
};

// The longest way of the two hands of a dial to the time, in degrees. Includes how
// far the first dial has turned before this one starts.
float longestWay(Choreography c, mailbox::GridPos pos, uint8_t width, uint8_t height,
                 const transitions::Target& target, const mailbox::Feel& feel);

// longest: the largest longestWay() of all dials. durationMs: for all of it, holdMs
// of it for the pause. Of the rest, 22 % is the way to the figure, as in the replica.
// The feel is for the turn to the time: its percents count from the last hand's time.
Course course(float longest, uint32_t durationMs, uint32_t holdMs, const mailbox::Feel& feel);

// speedUp + brake at most. Then the shortest way is long enough for both.
constexpr uint8_t MAX_RAMPS_PCT = 50;

// What one dial does: to the figure, then to the target.
struct Plan {
    mailbox::Segment segments[mailbox::HANDS][2];
    mailbox::Fade    fade;
};

// Plans the dial at `pos`, as transitions::plan().
Plan plan(Choreography c, mailbox::GridPos pos, uint8_t width, uint8_t height,
          const transitions::Target& target, const mailbox::Feel& feel, const Course& course, uint32_t startMs);

// As transitions::pick(). last: COUNT = none.
Choreography pick(uint8_t ticked, Choreography last, uint32_t random);

// Short names for USB and the web page: waves circle spiral loom star.
const char* name(Choreography c);
bool        fromName(const char* text, Choreography* out);

}  // namespace choreographies
