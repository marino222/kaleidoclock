#include "choreographies.h"

#include "clock_animator.h"   // endingMs(), endingSize()

#include <math.h>
#include <string.h>

namespace choreographies {

namespace {

constexpr float GO_SHARE = 0.22f;   // of the time without the pause: the way to the figure

// CIRCLE: how far each hand is turned away from the middle. 90 would be exactly
// along the circle. Less looks rounder near the middle.
constexpr float CIRCLE_INNER = 70, CIRCLE_OUTER = 85;

constexpr const char* NAMES[COUNT] = {"waves", "circle", "spiral", "loom", "star"};

// Distance from the middle of the grid, 0..1 = the corner.
float fromMiddle(mailbox::GridPos pos, uint8_t width, uint8_t height) {
    const float cx = (width - 1) / 2.0f, cy = (height - 1) / 2.0f;
    const float farthest = hypotf(cx, cy);
    return farthest > 0 ? hypotf(pos.x - cx, pos.y - cy) / farthest : 0;
}

// Towards the middle of the grid, 0 = up, clockwise.
float toMiddle(mailbox::GridPos pos, uint8_t width, uint8_t height) {
    const float dx = (width - 1) / 2.0f - pos.x, dy = (height - 1) / 2.0f - pos.y;
    return atan2f(dx, -dy) * 180 / float(M_PI);
}

// To whole degrees, as the replica: then a hand that has nothing to turn has
// exactly nothing to turn.
float whole(float deg) { return float((lroundf(deg) + 720) % 360); }

// How the turn to the time differs between the dials. `first` is the replica's
// hour hand, `second` its minute hand.
struct Turn {
    float              lag;         // how far the first dial has turned when this one starts, in degrees
    mailbox::Direction first, second;
    uint8_t            extraTurns;
};

// From the replica: 400 steps per second, 4320 steps per turn. It starts column
// after column every 400 ms, and the circles 300 ms per dial of distance.
constexpr float REPLICA_DEG_PER_MS = 400.0f / 4320 * 360 / 1000;
constexpr float COLUMN_LAG = 400 * REPLICA_DEG_PER_MS, CIRCLE_LAG = 300 * REPLICA_DEG_PER_MS;

float circleLag(mailbox::GridPos pos, uint8_t width, uint8_t height) {
    const float dials = hypotf(pos.x - (width - 1) / 2.0f, pos.y - (height - 1) / 2.0f) - 0.5f;
    return dials > 0 ? dials * CIRCLE_LAG : 0;
}

Turn turnOf(Choreography c, mailbox::GridPos pos, uint8_t width, uint8_t height) {
    constexpr mailbox::Direction CW = mailbox::DIRECTION_CW, CCW = mailbox::DIRECTION_CCW;
    switch (c) {
        case WAVES:  return {pos.x * COLUMN_LAG, CW, CW, 1};
        case CIRCLE: return {circleLag(pos, width, height), CW, CCW, 1};
        case SPIRAL: return {circleLag(pos, width, height), CW, CW, 1};
        case LOOM:   return 2 * pos.y > height - 1 ? Turn{0, CW, CCW, 1} : Turn{0, CCW, CW, 1};
        default:     return pos.x % 2 == 0 ? Turn{0, CW, CCW, 2} : Turn{0, CCW, CW, 2};   // STAR
    }
}

// Hand k (0..2) plays the replica's minute hand. Hand 3 goes with hand 1.
bool isSecond(uint8_t k, const transitions::Target& target) { return (k == 1) != target.swapped; }

// Degrees hand k turns from the figure to the time.
float wayOf(uint8_t k, const Turn& turn, const float shape[2], const transitions::Target& target) {
    const bool  second = isSecond(k, target);
    const float cw     = whole(target.deg[k] - shape[second]);
    const bool  ccw    = (second ? turn.second : turn.first) == mailbox::DIRECTION_CCW;
    return 360.0f * turn.extraTurns + (ccw && cw > 0 ? 360 - cw : cw);
}

// Swinging, a hand first goes further than its target.
float beyond(const mailbox::Feel& feel, float way) {
    return feel.ending == mailbox::ENDING_SWING ? clock_animator::endingSize(feel, way) : 0;
}

}  // namespace

void figure(Choreography c, mailbox::GridPos pos, uint8_t width, uint8_t height, float deg[2]) {
    switch (c) {
        case WAVES:
            deg[0] = 180;
            deg[1] = 0;
            break;
        case CIRCLE: {
            const float away = CIRCLE_INNER + (CIRCLE_OUTER - CIRCLE_INNER) * fromMiddle(pos, width, height);
            deg[0] = whole(toMiddle(pos, width, height) - away);
            deg[1] = whole(toMiddle(pos, width, height) + away);
            break;
        }
        case SPIRAL:
            deg[0] = deg[1] = whole(toMiddle(pos, width, height));
            break;
        case LOOM:                            // every second row only half a line
            deg[0] = 90;
            deg[1] = pos.y % 2 == 0 ? 270 : 90;
            break;
        default: {                            // STAR: the arms of the X, row by row
            const bool left = pos.x % 2 == 0, down = pos.y % 3 != 1;
            deg[0] = deg[1] = left ? (down ? 135 : 45) : (down ? 225 : 315);
        }
    }
}

float longestWay(Choreography c, mailbox::GridPos pos, uint8_t width, uint8_t height,
                 const transitions::Target& target, const mailbox::Feel& feel) {
    const Turn turn = turnOf(c, pos, width, height);
    float shape[2];
    figure(c, pos, width, height, shape);
    const float way = fmaxf(wayOf(0, turn, shape, target), wayOf(1, turn, shape, target));
    return turn.lag + way + beyond(feel, way);
}

Course course(float longest, uint32_t durationMs, uint32_t holdMs, const mailbox::Feel& feel) {
    if (holdMs > durationMs) holdMs = durationMs;
    Course r;
    r.holdMs   = holdMs;
    r.goMs     = uint32_t((durationMs - holdMs) * GO_SHARE);
    const uint32_t turnMs = durationMs - holdMs - r.goMs;
    r.endingMs = uint32_t(clock_animator::endingMs(feel, turnMs));
    r.feelMs   = turnMs - r.endingMs;
    const uint8_t brake = feel.ending == mailbox::ENDING_BOUNCE ? 0 : feel.brake;
    r.rampMs   = r.feelMs * (feel.speedUp + brake) / 100.0f / 2;
    r.speed    = longest / (r.feelMs - r.rampMs);
    return r;
}

Plan plan(Choreography c, mailbox::GridPos pos, uint8_t width, uint8_t height,
          const transitions::Target& target, const mailbox::Feel& feel, const Course& course, uint32_t startMs) {
    const Turn turn = turnOf(c, pos, width, height);
    float shape[2];
    figure(c, pos, width, height, shape);

    const uint32_t turnAt = startMs + course.goMs + course.holdMs + uint32_t(turn.lag / course.speed);
    uint32_t moveMs[mailbox::HANDS];
    for (uint8_t k = 0; k < 2; k++) {
        const float way = wayOf(k, turn, shape, target);
        moveMs[k] = uint32_t((way + beyond(feel, way)) / course.speed + course.rampMs) + course.endingMs;
    }
    moveMs[2] = moveMs[0];                             // hand 3 is hidden and arrives with hand 1

    Plan p{};
    for (uint8_t k = 0; k < mailbox::HANDS; k++) {
        const bool second = isSecond(k, target);
        p.segments[k][0] = {mailbox::SEGMENT_TO_ANGLE, mailbox::CURVE_STEPPER, mailbox::DIRECTION_SHORTEST,
                            0, shape[second], startMs, course.goMs};
        p.segments[k][1] = {mailbox::SEGMENT_TO_ANGLE, mailbox::CURVE_FEEL, second ? turn.second : turn.first,
                            turn.extraTurns, target.deg[k], turnAt, moveMs[k]};
    }
    p.fade = transitions::fade(target, startMs, turnAt + (moveMs[0] > moveMs[1] ? moveMs[0] : moveMs[1]));
    return p;
}

Choreography pick(uint8_t ticked, Choreography last, uint32_t random) {
    return Choreography(transitions::pickBit(ticked, COUNT, last, random));
}

const char* name(Choreography c) { return c < COUNT ? NAMES[c] : nullptr; }

bool fromName(const char* text, Choreography* out) {
    for (uint8_t c = 0; text != nullptr && c < COUNT; c++) {
        if (strcmp(text, NAMES[c]) == 0) { *out = Choreography(c); return true; }
    }
    return false;
}

}  // namespace choreographies
