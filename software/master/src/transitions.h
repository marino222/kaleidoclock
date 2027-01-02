#pragma once
#include <stdint.h>
#include "mailbox.h"

// The transitions of the minute change: which way the hands of a dial take to
// the new time. Core 0. No hardware and no time in here, so the unit tests run
// on the PC. clock_engine decides when a transition runs, clock_animator runs it.
//
// How fast a movement is at which moment (the feel) is not decided here: every
// segment uses CURVE_FEEL.

namespace transitions {

// New ones are added at the end: the numbers are stored in NVS.
enum Transition : uint8_t {
    DIRECT        = 0,   // the shortest way. Hands that stay the same stand still
    FULL_TURN     = 1,   // all clockwise, at least one turn
    OPPOSING      = 2,   // hand 1 clockwise, hand 2 against it, at least one turn
    LINE_UP       = 3,   // all hands form parallel lines, turn together, and split up again
    LEFT_TO_RIGHT = 4,   // a full turn, column after column
    FROM_CENTRE   = 5,   // a full turn, from the centre outwards
    WAVE_FIELD    = 6,   // as LINE_UP, but each dial's line is turned a bit further: a wave runs across
    COUNT         = 7
};

// Angle of the lines of LINE_UP, for Motion::lineDeg: one straight diagonal
// line through each dial.
constexpr float LINE_DEG[mailbox::HANDS] = {45, 225, 45};

// The same for Motion::lineShift of the dial at `pos`. 0 except in WAVE_FIELD.
int16_t lineShift(Transition t, mailbox::GridPos pos);

// What one dial does.
struct Plan {
    mailbox::Segment segments[mailbox::HANDS];   // one per hand
    mailbox::Fade    fade;
};

// How a dial looks at the end.
struct Target {
    float   deg[mailbox::HANDS];   // hand 3 unused: as hand 1, so it lies hidden under it
    uint8_t level12, level3;       // as in mailbox::Fade
    bool    same;                  // it already looks like this
    bool    swapped;               // digits::Dial::swapped. Only for the choreographies
};

// During a movement every dial has two hands. The third one of the old digit
// fades out first, and the one of the new digit comes in when the movement has
// nearly finished. Black dials take part too. Each fade takes 12 % of the time
// from startMs to endMs, 1.5 s at most.
mailbox::Fade fade(const Target& target, uint32_t startMs, uint32_t endMs);

// Plans the dial at `pos` on a grid of width x height.
// The movement ends exactly at startMs + durationMs. In the two waves each dial
// has its own start and takes 60 % of the time: only the last one ends then.
// A dial that stays the same in DIRECT doesn't fade either.
Plan plan(Transition t, mailbox::GridPos pos, uint8_t width, uint8_t height,
          const Target& target, uint32_t startMs, uint32_t durationMs);

// Picks one of the ticked transitions (bit n = transition n), never `last`
// unless it is the only one. random: any number. Nothing ticked: DIRECT.
Transition pick(uint8_t ticked, Transition last, uint32_t random);

// The same for any list of `count` entries: the number of the picked bit, 0 if
// nothing is ticked.
uint8_t pickBit(uint8_t ticked, uint8_t count, uint8_t last, uint32_t random);

// Short names for USB and the web page: direct turn oppose line right centre wave,
// and for the ending: smooth swing bounce. nullptr or false if there is no such one.
const char* name(Transition t);
bool        fromName(const char* text, Transition* out);
const char* name(mailbox::Ending e);
bool        fromName(const char* text, mailbox::Ending* out);

}  // namespace transitions
