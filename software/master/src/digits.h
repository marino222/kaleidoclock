#pragma once
#include <stdint.h>

// The shapes of the digits: where both hands of a dial point. Core 0.
// No hardware and no time in here, so the unit tests run on the PC.
//
// A digit is 2 dials wide and 3 high. HH:MM needs 8 x 3 dials, without a colon.
// Angles in degrees, 0 = 12 o'clock, clockwise (as in mailbox.h).
//
// Two hands can't draw every digit completely. So there are two styles, and the
// table has what both need:
//   mechanical   two hands. Small gaps, unused dials rest at the lower left
//   closed       a third hand where three lines meet, unused dials are black
// The style is not decided here.

namespace digits {

constexpr uint8_t COLUMNS = 8;
constexpr uint8_t ROWS    = 3;

struct Dial {
    uint16_t deg1;       // hand 1, 0..359
    uint16_t deg2;       // hand 2
    uint16_t deg3;       // third hand, only valid if hasThird
    bool     hasThird;   // three lines meet here
    bool     unused;     // not part of the digit. deg1 and deg2: the rest position
    bool     swapped;    // for choreographies: hand 2 takes the part of the replica's hour hand
};

// The dial at column x, row y while the clock shows hour:minute.
// Values out of range: an unused dial.
Dial at(uint8_t hour, uint8_t minute, uint8_t x, uint8_t y);

}  // namespace digits
