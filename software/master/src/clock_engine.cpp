#include "clock_engine.h"

#include <math.h>
#include <string.h>
#include <Arduino.h>
#include "digits.h"
#include "settings.h"
#include "time_source.h"

namespace clock_engine {

namespace {

using mailbox::Segment;

// The look of every node: two equal white hands on black, so the lines of a
// digit run on from dial to dial.
constexpr protocol::ClockInitData LOOK = {0xFFFF, 0xFFFF, 0x0000, 90, 90, 10, 10};

constexpr uint32_t TRANSITION_MS = 8000;    // a minute change, ready at second 0
constexpr uint32_t JUMP_MS       = 3000;    // straight to a time that is already right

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

// The time the hands show or are on their way to.
bool    hasTarget    = false;
uint8_t targetHour   = 0;
uint8_t targetMinute = 0;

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

// Hands 1 and 2 fully visible, hand 3 hidden. For the test motions.
void hideThird(uint32_t ms) {
    for (mailbox::Fade& f : motion.fades) f = {255, 0, millis(), ms};
}

void writeLook() {
    for (uint8_t y = 0; y < gridHeight; y++) {
        for (uint8_t x = 0; x < gridWidth; x++) mailbox::setClockInit({x, y}, LOOK);
    }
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

// Every hand the shortest way to its place in the target time. The fade runs
// along with the movement and ends with it.
// brake: as in buildMove().
void buildTime(uint32_t ms, bool brake) {
    const uint32_t now   = millis();
    const uint32_t start = brake ? now + BRAKE_MS : now;
    const bool closed = style == settings::STYLE_CLOSED;
    memset(&motion, 0, sizeof(motion));
    forEachPosition([&](uint8_t x, uint8_t y, mailbox::HandMotion* hands) {
        const digits::Dial dial  = digits::at(targetHour, targetMinute, x, y);
        const bool         third = closed && dial.hasThird;
        const float        deg[mailbox::HANDS] = {float(dial.deg1), float(dial.deg2),
                                                  float(third ? dial.deg3 : dial.deg1)};
        motion.fades[y * gridWidth + x] = {uint8_t(closed && dial.unused ? 0 : 255),
                                           uint8_t(third ? 255 : 0), start, ms};
        for (uint8_t k = 0; k < mailbox::HANDS; k++) {
            Segment* s = hands[k].segments;
            uint8_t  n = 0;
            if (brake) s[n++] = atSpeed(0, now, BRAKE_MS, mailbox::CURVE_EASE_IN_OUT);
            s[n] = toAngle(deg[k], start, ms, mailbox::CURVE_EASE_IN_OUT);
        }
    });
    mailbox::setMotion(motion);
}

// Starts a movement when the hands should show another time than they do.
// The last TRANSITION_MS of a minute already belong to the next one.
void followTime(bool brake) {
    if (gridWidth != digits::COLUMNS || gridHeight != digits::ROWS) return;
    time_source::LocalTime want;
    uint32_t minuteAt;
    if (!time_source::nextMinute(&want, &minuteAt)) return;   // time unknown: the hands rest

    const uint32_t leftMs = minuteAt - millis();
    uint32_t       ms     = leftMs > JUMP_MS ? leftMs : JUMP_MS;   // ends at second 0, or a bit late after a jump
    if (leftMs > TRANSITION_MS) {
        if (!time_source::now(&want)) return;
        ms = JUMP_MS;
    }
    if (hasTarget && want.hour == targetHour && want.minute == targetMinute) return;
    hasTarget    = true;
    targetHour   = want.hour;
    targetMinute = want.minute;
    buildTime(ms, brake);
}

// True while the wave turns the hands: the next motion has to brake first.
bool turning() { return running == RUNNING_WAVE && waveSpeed != 0; }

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
    writeLook();
}

const protocol::ClockInitData& look() { return LOOK; }

void poll() {
    const bool resized = readGridSize();
    if (resized) {
        writeLook();
        hasTarget = false;
    }
    if (settings::digitStyle() != style) {
        style     = settings::digitStyle();
        hasTarget = false;   // the same time again, in the other style
    }
    if (running == RUNNING_TIME) followTime(false);
    if (!resized) return;
    // The new grid has other positions: start the current motion again.
    if (running == RUNNING_WAVE) buildWave(waveSpeed, 0, mailbox::CURVE_LINEAR, true);
    if (running == RUNNING_MOVE) buildMove(false);
}

void showTime() {
    const bool brake = turning();
    running   = RUNNING_TIME;
    hasTarget = false;
    followTime(brake);
}

bool clockAt(mailbox::GridPos pos) {
    if (!settings::onGrid(pos)) return false;
    mailbox::setClockInit(pos, LOOK);
    return true;
}

bool wave(float degPerS, uint32_t rampMs, mailbox::Curve curve) {
    if (fabsf(degPerS) > MAX_SPEED || rampMs > MAX_MS) return false;
    const bool withOffset = running != RUNNING_WAVE;
    running   = RUNNING_WAVE;
    waveSpeed = degPerS;
    buildWave(degPerS, rampMs, curve, withOffset);
    return true;
}

bool move(float deg1, float deg2, uint32_t ms, mailbox::Curve curve) {
    if (deg1 < 0 || deg1 >= 360 || deg2 < 0 || deg2 >= 360 || ms > MAX_MS) return false;
    const bool brake = turning();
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
