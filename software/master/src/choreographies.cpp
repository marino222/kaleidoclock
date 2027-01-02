#include "choreographies.h"

#include <math.h>
#include <string.h>

namespace choreographies {

namespace {

constexpr float GO_SHARE = 0.35f;   // of the time without the pause: the way to the figure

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

float wrap(float deg) { return deg < 0 ? deg + 360 : deg >= 360 ? deg - 360 : deg; }

// How the turn to the time differs between the dials.
struct Turn {
    float              spread;      // share of the turn's time between the first and the last start
    float              order;       // 0 = this dial starts first, 1 = last
    mailbox::Direction hand1, hand2;
    uint8_t            extraTurns;
};

Turn turnOf(Choreography c, mailbox::GridPos pos, uint8_t width, uint8_t height) {
    constexpr mailbox::Direction CW = mailbox::DIRECTION_CW, CCW = mailbox::DIRECTION_CCW;
    switch (c) {
        case WAVES:  return {0.25f, width > 1 ? float(pos.x) / (width - 1) : 0, CW, CW, 1};
        case CIRCLE: return {0.12f, fromMiddle(pos, width, height), CW, CCW, 1};
        case SPIRAL: return {0.12f, fromMiddle(pos, width, height), CW, CW, 1};
        case LOOM:   return 2 * pos.y > height - 1 ? Turn{0, 0, CW, CCW, 1} : Turn{0, 0, CCW, CW, 1};
        default:     return pos.x % 2 == 0 ? Turn{0, 0, CW, CCW, 2} : Turn{0, 0, CCW, CW, 2};   // STAR
    }
}

}  // namespace

void figure(Choreography c, mailbox::GridPos pos, uint8_t width, uint8_t height, float deg[2]) {
    switch (c) {
        case WAVES:
            deg[0] = 0;
            deg[1] = 180;
            break;
        case CIRCLE: {
            const float away = CIRCLE_INNER + (CIRCLE_OUTER - CIRCLE_INNER) * fromMiddle(pos, width, height);
            deg[0] = wrap(toMiddle(pos, width, height) - away);
            deg[1] = wrap(toMiddle(pos, width, height) + away);
            break;
        }
        case SPIRAL:
            deg[0] = deg[1] = wrap(toMiddle(pos, width, height));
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

Plan plan(Choreography c, mailbox::GridPos pos, uint8_t width, uint8_t height,
          const transitions::Target& target, uint32_t startMs, uint32_t durationMs, uint32_t holdMs) {
    if (holdMs > durationMs) holdMs = durationMs;
    const uint32_t goMs    = uint32_t((durationMs - holdMs) * GO_SHARE);
    const uint32_t turnMs  = durationMs - holdMs - goMs;
    const Turn     turn    = turnOf(c, pos, width, height);
    const uint32_t lateMs  = uint32_t(turnMs * turn.spread * turn.order);
    const uint32_t ownMs   = uint32_t(turnMs * (1 - turn.spread));
    const uint32_t turnAt  = startMs + goMs + holdMs + lateMs;
    // The last dials need the whole rest: no rounding error at the end.
    const uint32_t lastMs  = lateMs + ownMs > turnMs ? turnMs - lateMs : ownMs;

    float shape[2];
    figure(c, pos, width, height, shape);

    Plan p{};
    for (uint8_t k = 0; k < mailbox::HANDS; k++) {     // hand 3 goes the way of hand 1, hidden
        const mailbox::Direction way = k == 1 ? turn.hand2 : turn.hand1;
        p.segments[k][0] = {mailbox::SEGMENT_TO_ANGLE, mailbox::CURVE_EASE_IN_OUT, mailbox::DIRECTION_SHORTEST,
                            0, shape[k == 1], startMs, goMs};
        p.segments[k][1] = {mailbox::SEGMENT_TO_ANGLE, mailbox::CURVE_FEEL, way,
                            turn.extraTurns, target.deg[k], turnAt, lastMs};
    }
    p.fade = transitions::fade(target, startMs, turnAt + lastMs);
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
