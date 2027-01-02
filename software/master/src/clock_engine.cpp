#include "clock_engine.h"

#include <math.h>
#include <string.h>
#include <Arduino.h>
#include "color.h"
#include "choreographies.h"
#include "digits.h"
#include "night_mode.h"
#include "settings.h"
#include "time_source.h"
#include "transitions.h"

namespace clock_engine {

namespace {

using mailbox::Segment;
using movements::DIRECT;
using movements::Number;

constexpr uint32_t JUMP_MS       = 3000;    // straight to a time that is already right
constexpr uint32_t SHORTEST_MS   = 1000;    // a minute change that was noticed late
constexpr uint32_t REPLAY_BACK_MS = 1000;   // play(): back to the minute before
constexpr uint32_t REPLAY_REST_MS = 500;    // and a short rest there

// The ring while the time is unknown: hand 1 is its head, hand 2 its tail. They
// take turns at being the faster one, so the arc grows and shrinks.
constexpr float    SPIN_FAST     = 450;     // degrees per second
constexpr float    SPIN_SLOW     = 150;
constexpr uint32_t SPIN_HALF_MS  = 800;     // then the other hand is the faster one
constexpr uint32_t SPIN_RAMP_MS  = 300;
constexpr float    SPIN_ARC      = 40;      // degrees at the start
constexpr uint32_t SPIN_AHEAD_MS = 200;     // write the next two rounds this early, while the speeds are constant

constexpr float    WAVE_STEP_DEG  = 45;     // offset between neighbouring grid positions
constexpr uint32_t WAVE_SETTLE_MS = 1000;   // turning to the offsets
constexpr uint32_t BRAKE_MS       = 500;    // a running wave stops before a move
constexpr float    MAX_SPEED      = 720;    // degrees per second
constexpr uint32_t MAX_MS         = 60000;

enum Running : uint8_t { RUNNING_TIME, RUNNING_WAVE, RUNNING_MOVE };

// What runs now, so poll() can start it again on a new grid.
Running        running   = RUNNING_TIME;
float          waveSpeed = 0;
float          moveDeg[mailbox::HANDS];
uint32_t       moveMs    = 0;
mailbox::Curve moveCurve = mailbox::CURVE_LINEAR;

settings::DigitStyle style = settings::STYLE_MECHANICAL;   // the style of the hands now

settings::Look look{};      // the look the nodes have now

// The colors travel with the minute change `latest`.
bool     travelling  = false;
float    travelled   = 0;       // 0..1, see color::at()
uint32_t travelAtMs  = 0;       // the last step
uint16_t steps       = 0;       // colorSteps()
constexpr uint32_t TRAVEL_STEP_MS = 16;   // once per frame
Movement       latest{};    // movement()

// The time the hands show or are on their way to.
bool    hasTarget    = false;
uint8_t targetHour   = 0;
uint8_t targetMinute = 0;

// The time in the running motion: what the dials look like before the next one.
struct Shown {
    bool    valid;       // false: something else, or another style or grid
    uint8_t hour, minute;
};
Shown onDials{};

// Minute changes and play().
Number   lastPicked  = movements::NONE;
Number   wanted      = DIRECT;      // by play(), if hasWanted
bool     hasWanted   = false;
bool     isBack      = false;       // play() has shown the minute before
Number   upcoming    = DIRECT;      // the next minute change, if hasUpcoming
bool     hasUpcoming = false;
bool     isShort     = false;       // upcoming is DIRECT, because play() left no time for more
uint32_t restsAtMs   = 0;           // when the current movement ends

bool     spinning   = false;
uint32_t spinNextMs = 0;       // when the rounds written so far end

uint8_t gridWidth  = 0;
uint8_t gridHeight = 0;

mailbox::Motion motion;   // 15 KB: static, not on the control task's stack

Segment toAngle(float deg, uint32_t startMs, uint32_t ms, mailbox::Curve c) {
    return {mailbox::SEGMENT_TO_ANGLE, c, mailbox::DIRECTION_SHORTEST, 0, deg, startMs, ms};
}

Segment atSpeed(float degPerS, uint32_t startMs, uint32_t rampMs, mailbox::Curve c) {
    return {mailbox::SEGMENT_AT_SPEED, c, mailbox::DIRECTION_SHORTEST, 0, degPerS, startMs, rampMs};
}

// Calls fn(x, y, hands of that position) for every grid position.
template <typename Fn>
void forEachPosition(Fn fn) {
    for (uint8_t y = 0; y < gridHeight; y++) {
        for (uint8_t x = 0; x < gridWidth; x++) {
            fn(x, y, motion.hands[y * gridWidth + x]);
        }
    }
}

// Hands 1 and 2 fully visible, hand 3 hidden. For the motions that show no time.
void hideThird(uint32_t ms) {
    for (mailbox::Fade& f : motion.fades) f = {255, 0, millis(), ms, 0, 0};
    onDials.valid = false;
}

bool timeKnown() {
    time_source::LocalTime t;
    return time_source::now(&t);
}

// Turns the hands as a ring (widget_engine::ring), all in step. Called again and
// again: writes two rounds at a time. Each one starts exactly where the last
// one ended.
void spin() {
    const uint32_t now = millis();
    if (spinning && int32_t(spinNextMs - now) > int32_t(SPIN_AHEAD_MS)) return;
    memset(&motion, 0, sizeof(motion));
    const uint32_t start = spinning ? spinNextMs : now + 50;
    forEachPosition([&](uint8_t, uint8_t, mailbox::HandMotion* hands) {
        for (uint8_t k = 0; k < mailbox::HANDS; k++) {
            Segment* s = hands[k].segments;
            uint8_t  n = 0;
            if (!spinning) s[n++] = toAngle(k == 1 ? 0 : SPIN_ARC, now, 0, mailbox::CURVE_LINEAR);
            for (uint8_t half = 0; n < (spinning ? 4 : 3); n++, half++) {
                const bool fast = (half % 2 == 0) == (k != 1);
                s[n] = atSpeed(fast ? SPIN_FAST : SPIN_SLOW, start + half * SPIN_HALF_MS, SPIN_RAMP_MS, mailbox::CURVE_EASE_IN_OUT);
            }
        }
    });
    hideThird(0);
    mailbox::setMotion(motion);
    spinNextMs = start + (spinning ? 4 : 2) * SPIN_HALF_MS;
    spinning   = true;
}

// The user's look for the nodes. True if it changed.
bool readLook() {
    if (memcmp(&settings::look(), &look, sizeof(look)) == 0) return false;   // no padding
    look = settings::look();
    return true;
}

// Not to nodes with a widget: it would switch them back to the clock. They get
// the look from clockAt().
void writeLook() {
    for (uint8_t y = 0; y < gridHeight; y++) {
        for (uint8_t x = 0; x < gridWidth; x++) {
            if (!mailbox::showsWidget({x, y})) mailbox::setClockInit({x, y}, lookAt({x, y}));
        }
    }
}

// Moves the colors on. Only the nodes whose color changed get a new look: the display
// has 32 steps of red and blue, and 64 of green.
void travel() {
    if (!travelling || millis() - travelAtMs < TRAVEL_STEP_MS) return;
    travelAtMs = millis();
    const float before = travelled;
    const float p      = float(int32_t(millis() - latest.startMs)) / latest.ms;
    travelling = p < 1;
    // Starts and stops as softly as the hands. At the end as at the start.
    travelled = p <= 0 || p >= 1 ? 0 : p * p * p * (p * (6 * p - 15) + 10);
    bool changed = false;
    for (uint8_t y = 0; y < gridHeight; y++) {
        for (uint8_t x = 0; x < gridWidth; x++) {
            const mailbox::GridPos pos = {x, y};
            const auto hands = [&](float at) {
                return color::at(look.gradient, look.handColor, look.handColor2, x, y, gridWidth, gridHeight, at);
            };
            if (hands(before) == hands(travelled)) continue;
            changed = true;
            if (!mailbox::showsWidget(pos)) mailbox::setClockInit(pos, lookAt(pos));
        }
    }
    if (changed) steps++;
}

// withOffset: first turn every node to its offset, then start turning.
// Without: only change the speed. The pattern of a running wave stays.
void buildWave(float speed, uint32_t rampMs, mailbox::Curve c, bool withOffset) {
    const uint32_t now = millis();
    memset(&motion, 0, sizeof(motion));
    forEachPosition([&](uint8_t x, uint8_t y, mailbox::HandMotion* hands) {
        const float offset = fmodf((x + y) * WAVE_STEP_DEG, 360);
        const float speeds[mailbox::HANDS] = {speed, -speed / 2, speed};   // hand 2 backwards, half as
                                                                            // fast. 3 under hand 1
        for (uint8_t k = 0; k < mailbox::HANDS; k++) {
            Segment* s = hands[k].segments;
            if (withOffset) {
                s[0] = toAngle(offset, now, WAVE_SETTLE_MS, mailbox::CURVE_EASE_IN_OUT);
                s[1] = atSpeed(speeds[k], now + WAVE_SETTLE_MS, rampMs, c);
            } else {
                s[0] = atSpeed(speeds[k], now, rampMs, c);
            }
        }
    });
    hideThird(WAVE_SETTLE_MS);
    mailbox::setMotion(motion);
}

// brake: a wave is running. Stop it smoothly first: TO_ANGLE starts from speed 0.
void buildMove(bool brake) {
    const uint32_t now   = millis();
    const uint32_t start = brake ? now + BRAKE_MS : now;
    memset(&motion, 0, sizeof(motion));
    forEachPosition([&](uint8_t, uint8_t, mailbox::HandMotion* hands) {
        for (uint8_t k = 0; k < mailbox::HANDS; k++) {
            Segment* s = hands[k].segments;
            uint8_t  n = 0;
            if (brake) s[n++] = atSpeed(0, now, BRAKE_MS, mailbox::CURVE_EASE_IN_OUT);
            s[n] = toAngle(moveDeg[k], start, moveMs, moveCurve);
        }
    });
    hideThird(moveMs);
    mailbox::setMotion(motion);
}

bool hasDigits() { return gridWidth == digits::COLUMNS && gridHeight == digits::ROWS; }

// How the dial at `pos` looks at hour:minute. Without digits for this grid: a
// pattern, one of the figures of the choreographies, in turn.
transitions::Target targetAt(uint8_t hour, uint8_t minute, mailbox::GridPos pos) {
    transitions::Target t{};
    if (!hasDigits()) {
        choreographies::figure(choreographies::Choreography(minute % choreographies::COUNT), pos, gridWidth, gridHeight, t.deg);
        t.deg[2]  = t.deg[0];
        t.level12 = 255;
        return t;
    }
    const digits::Dial d      = digits::at(hour, minute, pos.x, pos.y);
    const bool         closed = style == settings::STYLE_CLOSED;
    const bool         third  = closed && d.hasThird;
    t.deg[0]  = d.deg1;
    t.deg[1]  = d.deg2;
    t.deg[2]  = third ? d.deg3 : d.deg1;
    t.level12 = closed && d.unused ? 0 : 255;
    t.level3  = third ? 255 : 0;
    t.swapped = d.swapped;
    return t;
}

bool looksSame(const transitions::Target& a, const transitions::Target& b) {
    return memcmp(a.deg, b.deg, sizeof(a.deg)) == 0 && a.level12 == b.level12 && a.level3 == b.level3;
}

// All hands to their place in the time hour:minute, within ms.
// brake: as in buildMove().
void buildTime(uint8_t hour, uint8_t minute, Number way, uint32_t ms, bool brake) {
    const uint32_t now   = millis();
    const uint32_t start = brake ? now + BRAKE_MS : now;
    const bool     isChoreography = movements::isChoreography(way);
    const auto     transition     = transitions::Transition(way);         // one of the two is meant
    const auto     choreography   = movements::choreographyOf(way);
    memset(&motion, 0, sizeof(motion));
    const movements::Movement& how = settings::movements().each[way];
    motion.feel = how.feel;
    memcpy(motion.lineDeg, transitions::LINE_DEG, sizeof(motion.lineDeg));

    choreographies::Course course{};
    if (isChoreography) {        // one speed for all hands: the longest way decides it
        float longest = 0;
        forEachPosition([&](uint8_t x, uint8_t y, mailbox::HandMotion*) {
            longest = fmaxf(longest, choreographies::longestWay(choreography, {x, y}, gridWidth, gridHeight,
                                                                targetAt(hour, minute, {x, y}), motion.feel));
        });
        course        = choreographies::course(longest, ms, how.holdS * 1000, motion.feel);
        motion.feelMs = course.feelMs;
    }
    forEachPosition([&](uint8_t x, uint8_t y, mailbox::HandMotion* hands) {
        const uint8_t       i      = y * gridWidth + x;
        transitions::Target target = targetAt(hour, minute, {x, y});
        target.same = onDials.valid && looksSame(target, targetAt(onDials.hour, onDials.minute, {x, y}));

        const uint8_t first = brake ? 1 : 0;
        if (brake) {
            for (uint8_t k = 0; k < mailbox::HANDS; k++) {
                hands[k].segments[0] = atSpeed(0, now, BRAKE_MS, mailbox::CURVE_EASE_IN_OUT);
            }
        }
        if (isChoreography) {
            const choreographies::Plan plan = choreographies::plan(choreography, {x, y}, gridWidth, gridHeight, target,
                                                                   motion.feel, course, start);
            for (uint8_t k = 0; k < mailbox::HANDS; k++) memcpy(&hands[k].segments[first], plan.segments[k], sizeof(plan.segments[k]));
            motion.fades[i] = plan.fade;
        } else {
            const transitions::Plan plan = transitions::plan(transition, {x, y}, gridWidth, gridHeight, target, start, ms);
            for (uint8_t k = 0; k < mailbox::HANDS; k++) hands[k].segments[first] = plan.segments[k];
            motion.fades[i]     = plan.fade;
            motion.lineShift[i] = transitions::lineShift(transition, {x, y});
        }
    });
    mailbox::setMotion(motion);
    restsAtMs = start + ms;
    onDials   = {true, hour, minute};
}

uint32_t durationOf(Number way) { return movements::durationMs(settings::movements(), way); }

// The way for the next minute change. Picked long before it: every movement has its
// own duration, so the way decides when the change begins.
Number nextWay() {
    if (isShort || night_mode::isCalm()) return DIRECT;
    const movements::Set allowed = movements::running(settings::movements());
    if (!hasUpcoming || !(allowed >> upcoming & 1)) {
        upcoming    = lastPicked = movements::pick(allowed, lastPicked, esp_random());
        hasUpcoming = true;
    }
    return upcoming;
}

// A minute change: buildTime(), and movement() tells about it.
void change(Number way, uint32_t ms, bool brake) {
    buildTime(targetHour, targetMinute, way, ms, brake);
    latest = {uint16_t(latest.id + 1), movements::name(way), targetHour, targetMinute, restsAtMs - ms, ms};
    travelling = look.travels && look.gradient != color::GRADIENT_NONE && look.handColor != look.handColor2 &&
                 !night_mode::isCalm();
}

bool rests() { return int32_t(millis() - restsAtMs) >= 0; }

// play() without waiting for the next minute: back to the minute before, then
// forward again with the wanted way. Only if the next minute change, which ends
// in `leftMs`, still has time for a short transition. Otherwise it takes this one.
void replay(uint32_t leftMs, uint32_t durationMs) {
    if (!rests()) return;
    if (!isBack) {
        const uint32_t neededMs = REPLAY_BACK_MS + REPLAY_REST_MS + durationMs;
        if (leftMs < neededMs + durationOf(DIRECT)) return;
        isShort = leftMs < neededMs + durationOf(nextWay());
        const uint16_t before = (targetHour * 60 + targetMinute + 24 * 60 - 1) % (24 * 60);
        buildTime(before / 60, before % 60, DIRECT, REPLAY_BACK_MS, false);
        restsAtMs += REPLAY_REST_MS;
        isBack = true;
        return;
    }
    change(wanted, durationMs, false);
    isBack    = false;
    hasWanted = false;
}

// Starts a movement when the hands should show another time than they do.
// The last seconds of a minute, as long as a minute change takes, already
// belong to the next one.
void followTime(bool brake) {
    time_source::LocalTime now, next;
    uint32_t minuteAt;
    // Time unknown: the hands rest
    if (!time_source::nextMinute(&next, &minuteAt) || !time_source::now(&now)) return;

    Number         way        = hasWanted ? wanted : nextWay();
    const uint32_t durationMs = durationOf(way);
    const int32_t  leftMs     = int32_t(minuteAt - millis());
    // Already on the way to the next minute: a shorter duration doesn't call the hands back.
    const bool     underWay   = hasTarget && next.hour == targetHour && next.minute == targetMinute &&
                                leftMs <= int32_t(movements::MAX_SECONDS * 1000);
    const bool     changing   = leftMs <= int32_t(durationMs) || underWay;
    const time_source::LocalTime& want = changing ? next : now;

    if (hasTarget && want.hour == targetHour && want.minute == targetMinute) {
        if (hasWanted && !changing) replay(leftMs, durationMs);
        return;
    }
    // One minute further, as usual? Anything else is a jump.
    const bool oneStep = hasTarget && changing && now.hour == targetHour && now.minute == targetMinute;
    hasTarget    = true;
    isBack       = false;
    targetHour   = want.hour;
    targetMinute = want.minute;
    if (!oneStep) {
        isShort = false;
        const uint32_t ms = changing && leftMs > int32_t(JUMP_MS) ? leftMs : JUMP_MS;
        buildTime(targetHour, targetMinute, DIRECT, ms, brake);
        return;
    }
    // A choreography that was switched on too late for this minute would have to rush.
    if (movements::isChoreography(way) && leftMs < int32_t(durationMs * 9 / 10)) way = DIRECT;
    else hasWanted = hasUpcoming = false;
    isShort = false;
    change(way, leftMs > int32_t(SHORTEST_MS) ? leftMs : SHORTEST_MS, brake);
}

// True while the wave turns the hands: the next motion has to brake first.
bool turning() { return spinning || (running == RUNNING_WAVE && waveSpeed != 0); }

// The time, or the ring while it is unknown.
void showTimeOrSpin(bool brake) {
    if (!timeKnown()) { spin(); return; }
    const bool ended = spinning;
    spinning = false;
    followTime(brake || ended);
}

// Reads the grid size from the settings. True if it changed.
bool readGridSize() {
    const mailbox::Settings s = settings::toMailbox(settings::get());
    const bool changed = s.gridWidth != gridWidth || s.gridHeight != gridHeight;
    gridWidth  = s.gridWidth;
    gridHeight = s.gridHeight;
    return changed;
}

}  // namespace

void begin() {
    readGridSize();
    style = settings::digitStyle();
    readLook();
    writeLook();
}

// Both hands are equal, so the lines of a digit run on from dial to dial.
protocol::ClockInitData lookAt(mailbox::GridPos pos) {
    const settings::Look& l = look;
    const uint16_t hands = color::at(l.gradient, l.handColor, l.handColor2, pos.x, pos.y, gridWidth, gridHeight, travelled);
    const uint16_t back  = color::at(l.gradient, l.backColor, l.backColor2, pos.x, pos.y, gridWidth, gridHeight);
    return {hands, hands, back, l.lengthPct, l.lengthPct, l.width, l.width};
}

const Movement& movement() { return latest; }

uint16_t colorSteps() { return steps; }

void poll() {
    const bool resized  = readGridSize();
    const bool newLook  = readLook();
    if (resized) hasTarget = onDials.valid = false;
    if (resized || newLook) writeLook();
    if (settings::digitStyle() != style) {
        style     = settings::digitStyle();
        hasTarget = onDials.valid = false;   // the same time again, in the other style
    }
    if (resized) spinning = false;   // the new positions need the ring too
    if (running == RUNNING_TIME) showTimeOrSpin(false);
    travel();
    if (!resized) return;
    // The new grid has other positions: start the current motion again.
    if (running == RUNNING_WAVE) buildWave(waveSpeed, 0, mailbox::CURVE_LINEAR, true);
    if (running == RUNNING_MOVE) buildMove(false);
}

void showTime() {
    const bool brake = turning();
    running   = RUNNING_TIME;
    hasTarget = false;
    showTimeOrSpin(brake);
}

bool isWaiting() { return running == RUNNING_TIME && !timeKnown(); }

bool play(Number way) {
    if (way >= movements::COUNT) return false;
    if (running != RUNNING_TIME) showTime();
    if (!hasTarget) return false;
    wanted    = way;
    hasWanted = true;
    return true;
}

const char* test() { return running == RUNNING_WAVE ? "wave" : running == RUNNING_MOVE ? "move" : ""; }

bool clockAt(mailbox::GridPos pos) {
    if (!settings::onGrid(pos)) return false;
    mailbox::setClockInit(pos, lookAt(pos));
    return true;
}

bool wave(float degPerS, uint32_t rampMs, mailbox::Curve curve) {
    if (fabsf(degPerS) > MAX_SPEED || rampMs > MAX_MS) return false;
    const bool withOffset = running != RUNNING_WAVE;
    spinning  = false;
    hasWanted = false;
    running   = RUNNING_WAVE;
    waveSpeed = degPerS;
    buildWave(degPerS, rampMs, curve, withOffset);
    return true;
}

bool move(float deg1, float deg2, uint32_t ms, mailbox::Curve curve) {
    if (deg1 < 0 || deg1 >= 360 || deg2 < 0 || deg2 >= 360 || ms > MAX_MS) return false;
    const bool brake = turning();
    spinning   = false;
    hasWanted  = false;
    running    = RUNNING_MOVE;
    moveDeg[0] = deg1;
    moveDeg[1] = deg2;
    moveDeg[2] = deg1;   // hand 3 under hand 1
    moveMs     = ms;
    moveCurve  = curve;
    buildMove(brake);
    return true;
}

}  // namespace clock_engine
