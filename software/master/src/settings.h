#pragma once
#include <stdint.h>
#include "choreographies.h"
#include "color.h"
#include "mailbox.h"
#include "transitions.h"

// The user's settings. Core 0 only.
//
// Keeps the values in NVS (the ESP32's key-value store in flash). Every change
// is stored at once and written into the mailbox as mailbox::Settings.
// An NVS write pauses both cores for a few ms: one frame can be late.
//
// Core 1 never includes this file. It reads mailbox::Settings.

namespace settings {

// What the user sets, as stored in NVS.
struct Values {
    uint8_t               rowCount;
    uint8_t               rowLengths[protocol::MAX_ADDR_ROWS];   // nodes per row, as in TRUNK
    mailbox::Orientation  orientation;
    uint8_t               rotation;        // 0..3 = 0/90/180/270 degrees
    uint8_t               brightnessPct;   // 0..100
    uint8_t               repeatS;         // repeat period P, 1..60 s
};

// Without stored values: 8 x 3 out of eight columns of 3, from the top left.
// Rotation 0, 70 %, P = 5 s.
extern const Values DEFAULTS;

enum Result : uint8_t {
    OK = 0,
    ERR_RANGE,       // a value outside its range
    ERR_TOO_BIG,     // the grid would have more than mailbox::MAX_GRID positions
    ERR_SIZE         // not one of the sizes of isSize()
};

// Loads the values from NVS, or DEFAULTS if there are none, and writes them
// into the mailbox. Called once by main.cpp, after mailbox::init() and before
// core 1 starts.
void begin();

// Each one checks the value, stores it in NVS and writes the mailbox.
// On an error nothing changes.
// Layout and orientation together: only both make the grid size, and that has to be
// one of isSize(). A small test array uses the layout of a full clock: its slaves
// take the first addresses, the others are simply missing (see setView).
Result setLayout(const uint8_t* rowLengths, uint8_t rowCount, const mailbox::Orientation& orientation);
Result setRotation(uint8_t rotation);
Result setBrightness(uint8_t pct);
Result setRepeat(uint8_t seconds);

// Development, not stored: a small array shows another part of a large grid.
// view 6 0 on the 2x2 with the layout of 8 x 3: the top of the last digit.
// ERR_RANGE outside the grid. A new layout or orientation resets it to 0, 0.
Result           setView(mailbox::GridPos topLeft);
mailbox::GridPos view();

// The current values, for `info`.
const Values& get();

// Time zone as a POSIX TZ line with the summer time rules. Default: Zurich.
// Stored under its own NVS key, not in Values: if Values changes its size, the
// stored block no longer matches and every setting falls back to DEFAULTS.
// Not for core 1, so it is not in the mailbox. ERR_RANGE if it is empty, longer
// than MAX_TIME_ZONE or contains a space. Other mistakes are not noticed: the
// ESP32 then uses UTC.
constexpr uint8_t MAX_TIME_ZONE = 47;
constexpr const char* DEFAULT_TIME_ZONE = "CET-1CEST,M3.5.0,M10.5.0/3";
Result setTimeZone(const char* posixTz);
const char* timeZone();

// How the digits look (digits.h). Own NVS key, not for core 1, like the time
// zone. clock_engine notices a change.
enum DigitStyle : uint8_t {
    STYLE_MECHANICAL = 0,   // default. Two hands, unused dials rest
    STYLE_CLOSED     = 1    // third hand, unused dials are black
};
Result     setDigitStyle(DigitStyle style);
DigitStyle digitStyle();

// What runs at the minute change. Own NVS key, not for core 1. clock_engine reads
// it before every change.
enum Kind : uint8_t {
    KIND_TRANSITIONS    = 0,    // default
    KIND_CHOREOGRAPHIES = 1
};
Result setKind(Kind kind);
Kind   kind();

// The transitions. Own NVS key, not for core 1. clock_engine reads it before
// every change. ERR_RANGE: nothing ticked, or a value outside its range.
struct Transitions {
    uint8_t       ticked;       // bit n = transitions::Transition n. Several: a random one each
                                // time. Only one: always this one
    uint8_t       durationS;    // MIN..MAX_DURATION_S, for the whole change
    mailbox::Feel feel;
};
constexpr uint8_t     MIN_DURATION_S = 3, MAX_DURATION_S = 20;
constexpr uint8_t     MIN_SIZE_DEG = 3, MAX_SIZE_DEG = 20;   // Feel::sizeDeg
constexpr Transitions DEFAULT_TRANSITIONS = {(1 << transitions::COUNT) - 1, 8,
                                             {40, 40, mailbox::ENDING_SMOOTH, 10}};
Result             setTransitions(const Transitions& transitions);
const Transitions& transitions();

// The choreographies. Each one has its own timing and feel.
struct Dance {
    uint8_t       durationS;    // MIN..MAX_CHOREOGRAPHY_S, for all of it
    uint8_t       holdS;        // 0..MAX_HOLD_S of it: how long the figure stands
    mailbox::Feel feel;         // for the turn to the time. speedUp + brake <= MAX_RAMPS_PCT
};
struct Choreographies {
    uint8_t ticked;                              // bit n = choreographies::Choreography n
    Dance   dances[choreographies::COUNT];       // by choreographies::Choreography
};
constexpr uint8_t        MIN_CHOREOGRAPHY_S = 12, MAX_CHOREOGRAPHY_S = 45, MAX_HOLD_S = 5;
// About the replica's speed. There, only Star takes longer: it turns once more.
constexpr Dance          DEFAULT_DANCE = {35, 1, {15, 15, mailbox::ENDING_SMOOTH, 10}};
constexpr Dance          DEFAULT_STAR  = {45, 1, {15, 15, mailbox::ENDING_SMOOTH, 10}};
constexpr Choreographies DEFAULT_CHOREOGRAPHIES = {(1 << choreographies::COUNT) - 1,
                                                   {DEFAULT_DANCE, DEFAULT_DANCE, DEFAULT_DANCE, DEFAULT_DANCE, DEFAULT_STAR}};
Result                setChoreographies(const Choreographies& choreographies);
const Choreographies& choreographies();

// How the hands look. Both hands of a display are equal. Own NVS key, not for
// core 1. clock_engine notices a change.
struct Look {
    uint16_t        handColor;      // RGB565, as in protocol::ClockInitData
    uint16_t        handColor2;     // where the gradient ends. Without one it is not used
    uint16_t        backColor;
    uint16_t        backColor2;
    color::Gradient gradient;       // across the whole clock, for hands and background
    uint8_t         lengthPct;      // 30..100 % of the face radius
    uint8_t         width;          // 2..20 px
};
constexpr Look DEFAULT_LOOK = {0xFFFF, 0xFFFF, 0x0000, 0x0000, color::GRADIENT_NONE, 90, 10};
Result      setLook(const Look& look);
const Look& look();

// The night mode (night_mode.h). Own NVS key.
struct Night {
    uint8_t on;                     // 0 or 1
    uint8_t fromHour, fromMinute;   // local time. May be later than the end: over midnight
    uint8_t toHour, toMinute;       // not the same as the start
    uint8_t brightnessPct;          // 0..100, 0 = displays off
    uint8_t calm;                   // 1 = only the direct transition
};
constexpr Night DEFAULT_NIGHT = {0, 22, 0, 7, 0, 10, 1};
Result       setNight(const Night& night);
const Night& night();

// true: the displays use the brightness of the night. Not stored. Only night_mode
// calls this.
void setDimmed(bool dimmed);

// Counts up with every change of a setting, whoever made it. So an open page
// notices that another one changed something.
uint16_t revision();

// True if `pos` lies on the current grid. For the commands that name a node.
bool onGrid(mailbox::GridPos pos);

// --- No hardware, unit-tested on the PC ---

// Grid width and height for a layout. Rows horizontal: width = the longest
// row, height = the number of rows. Vertical: swapped.
// Returns ERR_TOO_BIG if width * height > mailbox::MAX_GRID.
Result gridSize(const uint8_t* rowLengths, uint8_t rowCount, bool rowsVertical,
                uint8_t* width, uint8_t* height);

// The sizes a clock can have: 8 x 3 (24 nodes), 6 x 8 (48), 12 x 6 and 6 x 12
// (72), as the ones Humans since 1982 build. Only 8 x 3 has digits (digits.h).
bool isSize(uint8_t width, uint8_t height);

// True from the start of the night until just before its end.
bool isNight(const Night& night, uint8_t hour, uint8_t minute);

// Brightness in % -> PWM duty 0..255, with gamma 2.2 as in the backlight test
// (phase 5.1), so equal steps in % look like equal steps to the eye.
uint8_t brightnessToDuty(uint8_t pct);

// Values -> what core 1 needs.
mailbox::Settings toMailbox(const Values& values);

}  // namespace settings
