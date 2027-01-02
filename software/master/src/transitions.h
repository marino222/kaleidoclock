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

// Plans the dial at `pos` on a grid of width x height. target: the angles of its
// hands at the end, level12 and level3: how visible they are then.
// The movement ends exactly at startMs + durationMs. In the two waves each dial
// has its own start and takes 60 % of the time: only the last one ends then.
// Fading takes the last third of the dial's movement. Where all dials turn,
// black ones first become visible during the first third.
Plan plan(Transition t, mailbox::GridPos pos, uint8_t width, uint8_t height,
          const float target[mailbox::HANDS], uint8_t level12, uint8_t level3,
          uint32_t startMs, uint32_t durationMs);

// Picks one of the ticked transitions (bit n = transition n), never `last`
// unless it is the only one. random: any number. Nothing ticked: DIRECT.
Transition pick(uint8_t ticked, Transition last, uint32_t random);

// Short names for USB and the web page: direct turn oppose line right centre wave,
// and for the ending: smooth swing bounce. nullptr or false if there is no such one.
const char* name(Transition t);
bool        fromName(const char* text, Transition* out);
const char* name(mailbox::Ending e);
bool        fromName(const char* text, mailbox::Ending* out);

}  // namespace transitions
