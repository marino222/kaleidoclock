#pragma once
#include <stdint.h>
#include "choreographies.h"
#include "mailbox.h"
#include "transitions.h"

// All movements of the minute change in one list: first the transitions, then the
// choreographies. Also what the user can set about them: which ones run, how long
// each one takes and how it feels. Core 0. No hardware and no time in here, so the
// unit tests run on the PC. settings stores the values, clock_engine uses them.

namespace movements {

// The number of a movement: transitions::Transition, or transitions::COUNT +
// choreographies::Choreography.
using Number = uint8_t;
constexpr uint8_t COUNT  = uint8_t(transitions::COUNT) + uint8_t(choreographies::COUNT);
constexpr Number  DIRECT = transitions::DIRECT;
constexpr Number  NONE   = COUNT;

constexpr bool   isChoreography(Number n)                        { return n >= transitions::COUNT; }
constexpr Number numberOf(choreographies::Choreography c)        { return Number(transitions::COUNT) + Number(c); }
constexpr choreographies::Choreography choreographyOf(Number n)  { return choreographies::Choreography(n - transitions::COUNT); }

// Sets of movements: bit n = movement n.
using Set = uint16_t;
constexpr Set ALL            = (1 << COUNT) - 1;
constexpr Set TRANSITIONS    = (1 << transitions::COUNT) - 1;
constexpr Set CHOREOGRAPHIES = ALL & ~TRANSITIONS;
constexpr Set ONLY_DIRECT    = 1 << DIRECT;

// Which movements run.
enum Level : uint8_t {
    LEVEL_LIVELY = 0,    // the choreographies
    LEVEL_CALM   = 1,    // the transitions except DIRECT
    LEVEL_TIME   = 2,    // only DIRECT
    LEVEL_MIX    = 3     // the user's own choice, Settings::mix
};

// A finished feel for all movements. Only the web page knows its values. Stored, so
// that the page can set a single movement back to it.
enum Character : uint8_t { SOFT = 0, EVEN = 1, BRISK = 2, PLAYFUL = 3 };

// Timing and feel of one movement.
struct Movement {
    uint8_t       durationS;    // for all of it, at the normal pace. See minSeconds()
    uint8_t       holdS;        // 0..MAX_HOLD_S of it: how long a choreography shows its figure
    mailbox::Feel feel;         // of a choreography: for the turn to the time. See maxRamps()
};

struct Settings {
    Set       mix;              // for LEVEL_MIX, kept while another level runs. Never empty
    Level     level;
    Character character;
    uint16_t  pace;             // 0..MAX_PACE: very slow .. very fast. 16 bit: no padding
    Movement  each[COUNT];
};
static_assert(sizeof(Settings) == 6 + COUNT * 6, "Settings: no padding. Compared and stored as bytes");

constexpr uint8_t MAX_HOLD_S = 5;
constexpr uint8_t MIN_SIZE_DEG = 3, MAX_SIZE_DEG = 20;   // Feel::sizeDeg
constexpr uint8_t NORMAL_PACE = 2, MAX_PACE = 4;

// A long movement has to fit into its minute together with play().
constexpr uint8_t minSeconds(Number n) { return isChoreography(n) ? 12 : 3; }
constexpr uint8_t maxSeconds(Number n) { return isChoreography(n) ? 45 : 20; }
constexpr uint8_t MAX_SECONDS = 45;
// speedUp + brake at most.
constexpr uint8_t maxRamps(Number n)   { return isChoreography(n) ? choreographies::MAX_RAMPS_PCT : 100; }

// LEVEL_LIVELY, SOFT, normal pace.
extern const Settings DEFAULTS;

// True if every value is in its range.
bool valid(const Settings& s);

// The movements that may run. Never empty.
Set running(const Settings& s);

// How long movement `n` takes, with the pace.
uint32_t durationMs(const Settings& s, Number n);

// Picks one of `set`, never `last` unless it is the only one. random: any number.
// last: NONE = none yet. An empty set: DIRECT.
Number pick(Set set, Number last, uint32_t random);

// Short names for USB and the web page: those of transitions and choreographies,
// lively calm time mix, and soft even brisk playful. nullptr or false if there is
// no such one.
const char* name(Number n);
const char* name(Level l);
const char* name(Character c);
bool        fromName(const char* text, Number* out);
bool        fromName(const char* text, Level* out);
bool        fromName(const char* text, Character* out);

}  // namespace movements
