#include "clock_animator.h"

#include <math.h>
#include <string.h>

namespace clock_animator {

namespace {

using mailbox::Segment;

// One hand: where it is, how fast it turns, and the segment it runs.
struct Hand {
    float   angle;       // degrees, 0..360
    float   speed;       // degrees per second, + = clockwise. 0 during and after TO_ANGLE and LINE_UP
    int8_t  segment;     // index of the running segment, -1 = none yet
    int32_t delayMs;     // how late the motion arrived: added to every start time
    // Captured when the running segment started:
    float   fromAngle;   // TO_ANGLE, LINE_UP: angle at the start
    float   travel;      // TO_ANGLE: degrees to turn, signed, with direction and extra turns
    float   fromSpeed;   // AT_SPEED: speed at the start
};

// How visible the hands of one dial are, and where the running fade began.
struct Levels {
    float level12, level3;
    float from12,  from3;
};

Hand                   hands[mailbox::MAX_GRID][mailbox::HANDS];
Levels                 levels[mailbox::MAX_GRID];
const mailbox::Motion* motion  = nullptr;
int64_t                lastUs  = 0;
bool                   started = false;   // false until the first step()

// --- Curves: progress 0..1 -> position. 0 -> 0, 1 -> 1 ---

float easeInOut(float p) {   // cubic
    return p < 0.5f ? 4 * p * p * p : 1 - powf(-2 * p + 2, 3) / 2;
}

// Softer than easeInOut(): the top speed is 1.9 times the average one, not 3 times.
float gentle(float p) { return p * p * p * (p * (6 * p - 15) + 10); }

// As a stepper motor with the same acceleration for every way, CURVE_STEPPER.
float stepper(float p, float way) {
    const float share = sqrtf(fabsf(way) / 180);     // the time for this way, as a share of the one for 180
    if (p >= share) return 1;
    p /= share;
    return p < 0.5f ? 2 * p * p : 1 - 2 * (1 - p) * (1 - p);
}

float bounce(float p) {      // reaches the target, bounces back three times, smaller each time
    const float n = 7.5625f, d = 2.75f;
    if (p < 1 / d)   { return n * p * p; }
    if (p < 2 / d)   { p -= 1.5f / d;   return n * p * p + 0.75f; }
    if (p < 2.5f / d){ p -= 2.25f / d;  return n * p * p + 0.9375f; }
    p -= 2.625f / d;                    return n * p * p + 0.984375f;
}

// Speed rises from 0 to 1 as 3x^2 - 2x^3, without a corner. This is the way
// covered until x. At x = 1: half of what constant speed would cover.
float rampWay(float x) { return x * x * x * (1 - x / 2); }

// Speeds up during `up`, then constant speed, brakes during `down` (shares of
// the time, up + down <= 1).
float upAndDown(float p, float up, float down) {
    const float way = 1 - (up + down) / 2;      // at top speed 1
    if (p < up)        return up * rampWay(p / up) / way;
    if (p <= 1 - down) return (p - up / 2) / way;
    return 1 - down * rampWay((1 - p) / down) / way;
}

// --- Endings. Always equally quick, however long and far the movement is. A
// swing that lasts longer because the movement does looks like slow motion ---

constexpr float SWING_MS     = 900;
constexpr float SWING_BEAT   = 550;      // ms for one swing there and back
constexpr float SWING_DECAY  = 4.5f;     // per second
constexpr float BOUNCE_MS    = 790;
constexpr float BOUNCE1_MS   = 450;      // the next ones take half the time each
constexpr float MAX_SHARE    = 0.45f;    // of a short movement
constexpr float MAX_SIZE     = 0.25f;    // of a short way

// The distance to the target, + = too far, at x (0..1) of the ending. Size 1.
float endingAt(mailbox::Ending ending, float x) {
    if (x >= 1) return 0;
    if (ending == mailbox::ENDING_SWING) {      // a spring: starts at its farthest point, at rest
        const float t = x * SWING_MS / 1000, w = 2 * float(M_PI) * 1000 / SWING_BEAT;
        return expf(-SWING_DECAY * t) * (cosf(w * t) + SWING_DECAY / w * sinf(w * t)) * (1 - x * x * x * x);
    }
    float t = x * BOUNCE_MS, ms = BOUNCE1_MS, size = 1;
    while (t > ms && size > 0.01f) { t -= ms; ms /= 2; size /= 4; }   // half the time: a quarter of the height
    const float u = fminf(t / ms, 1);
    return -size * 4 * u * (1 - u);
}

float curve(mailbox::Curve c, float p) {
    switch (c) {
        case mailbox::CURVE_EASE_IN_OUT: return easeInOut(p);
        case mailbox::CURVE_BOUNCE:      return bounce(p);
        default:                         return p;   // linear, and curves this build does not know.
                                                     // CURVE_FEEL: withFeel(), CURVE_STEPPER: stepper()
    }
}

float wrap(float deg) {
    deg = fmodf(deg, 360.0f);
    return deg < 0 ? deg + 360.0f : deg;
}

constexpr float THERE = 0.05f;

// Degrees from `from` to `to` for a TO_ANGLE segment, signed (+ = clockwise).
float travelFor(const Segment& s, float from) {
    // A hand that is there has no way left: not a whole turn because of a rounding error.
    const float gap  = wrap(s.value - from);
    const float cw   = gap > 360 - THERE ? gap - 360 : gap;   // clockwise distance, 0..360
    const float ccw  = gap > THERE ? gap - 360 : gap;         // counterclockwise, -360..0
    const float turn = 360.0f * s.extraTurns;
    switch (s.direction) {
        case mailbox::DIRECTION_CW:  return cw + turn;
        case mailbox::DIRECTION_CCW: return ccw - turn;
        default:                     return cw <= 180 ? cw + turn : ccw - turn;   // shortest
    }
}

// Degrees the shortest way, -180..180.
float shortest(float deg) {
    deg = wrap(deg);
    return deg > 180 ? deg - 360 : deg;
}

// CURVE_FEEL: the share of the way after p of wayMs, without the ending.
float feelWay(const mailbox::Feel& f, float p, float wayMs) {
    const float percent = (motion->feelMs > 0 ? motion->feelMs / wayMs : 1) / 100;
    return upAndDown(p, f.speedUp * percent, f.ending == mailbox::ENDING_BOUNCE ? 0 : f.brake * percent);
}

constexpr float JOIN_TIME = 0.4f;    // LINE_UP: share of the time to join the line, and to leave it

// Where a hand of a LINE_UP segment is at p, on its way from `from` to `to`. The
// line turns all the time. The hand closes its distance to it, stays on it for a
// while, and leaves it towards its target. So nothing stops in between.
float lineUp(const Segment& s, float line, float from, float to, float p, float wayMs) {
    const float turn = 360.0f * s.extraTurns * (s.direction == mailbox::DIRECTION_CCW ? -1 : 1);
    float beside = 0;                // the hand's distance to the line
    if (p < JOIN_TIME)     beside = shortest(from - line) * (1 - gentle(p / JOIN_TIME));
    if (p > 1 - JOIN_TIME) beside = shortest(to - line) * gentle((p - 1 + JOIN_TIME) / JOIN_TIME);
    return line + turn * feelWay(motion->feel, p, wayMs) + beside;
}

// Where a hand is at `time` (0..1) of a segment with CURVE_FEEL: first the way,
// then the ending. Swinging, the way leads to the farthest point of the swing,
// so the hand comes to rest there and not on the target.
float withFeel(const Hand& h, const Segment& s, float line, float time) {
    const mailbox::Feel& f = motion->feel;
    const bool  lines  = s.kind == mailbox::SEGMENT_LINE_UP;
    const float travel = lines ? (s.direction == mailbox::DIRECTION_CCW ? -360 : 360) : h.travel;
    const float size   = copysignf(endingSize(f, travel), travel);
    const float total  = float(s.durationMs);
    const float wayMs  = total - endingMs(f, total);
    const float ms     = time * total;
    if (time >= 1) return s.value;
    if (ms >= wayMs) return s.value + size * endingAt(f.ending, (ms - wayMs) / (total - wayMs));

    const float beyond = f.ending == mailbox::ENDING_SWING ? size : 0;
    const float p      = ms / wayMs;
    if (lines) return lineUp(s, line, h.fromAngle, s.value + beyond, p, wayMs);
    return h.fromAngle + (h.travel + beyond) * feelWay(f, p, wayMs);
}

// The segments count in ms (millis()), the hands move in µs. Both from esp_timer.
uint32_t toMs(int64_t us) { return uint32_t(us / 1000); }

// Milliseconds since startMs, with the µs as a fraction for smooth movement.
// Negative before the start. Correct across the wrap of millis() after 49 days.
float elapsedMs(uint32_t startMs, int64_t nowUs) {
    return float(int32_t(toMs(nowUs) - startMs)) + float(nowUs % 1000) / 1000.0f;
}

// Progress 0..1 of something that starts at startMs. Duration 0: done at once.
float progress(uint32_t startMs, uint32_t durationMs, int64_t nowUs) {
    const float elapsed = elapsedMs(startMs, nowUs);
    if (elapsed < 0) return 0;
    if (elapsed >= float(durationMs)) return 1;
    return elapsed / float(durationMs);
}

// The segment that runs at nowUs: the last one that has started. -1 if none.
// Segments are in start order and end at the first SEGMENT_NONE.
int8_t activeSegment(const mailbox::HandMotion& hm, int32_t delayMs, int64_t nowUs) {
    int8_t active = -1;
    for (int8_t i = 0; i < mailbox::MAX_SEGMENTS; i++) {
        const Segment& s = hm.segments[i];
        if (s.kind == mailbox::SEGMENT_NONE || elapsedMs(s.startMs + delayMs, nowUs) < 0) break;
        active = i;
    }
    return active;
}

// line: where the line of this hand on this dial starts.
void stepHand(Hand& h, const mailbox::HandMotion& hm, float line, int64_t nowUs, float dt) {
    const int8_t active = activeSegment(hm, h.delayMs, nowUs);

    // A new segment starts from wherever the hand is now.
    if (active != h.segment) {
        h.segment = active;
        if (active >= 0) {
            const Segment& s = hm.segments[active];
            h.fromAngle = h.angle;
            h.fromSpeed = h.speed;
            h.travel    = s.kind == mailbox::SEGMENT_TO_ANGLE ? travelFor(s, h.angle) : 0;
        }
    }

    if (active < 0) {                          // nothing started yet: keep turning as before
        h.angle = wrap(h.angle + h.speed * dt);
        return;
    }

    const Segment& s = hm.segments[active];
    const float    time = progress(s.startMs + h.delayMs, s.durationMs, nowUs);
    const float    p    = s.curve == mailbox::CURVE_STEPPER ? stepper(time, h.travel) : curve(s.curve, time);
    if (s.curve == mailbox::CURVE_FEEL && s.kind != mailbox::SEGMENT_AT_SPEED) {
        h.speed = 0;
        h.angle = wrap(withFeel(h, s, line, time));
    } else if (s.kind == mailbox::SEGMENT_TO_ANGLE) {
        h.speed = 0;
        h.angle = wrap(h.fromAngle + h.travel * p);
    } else {                                   // SEGMENT_AT_SPEED: the curve shapes the ramp
        h.speed = h.fromSpeed + (s.value - h.fromSpeed) * p;
        h.angle = wrap(h.angle + h.speed * dt);
    }
}

void stepLevels(Levels& l, const mailbox::Fade& f, int32_t delayMs, int64_t nowUs) {
    const float p = progress(f.startMs + delayMs, f.durationMs, nowUs);
    const float open = f.openMs > 0 ? progress(f.openStartMs + delayMs, f.openMs, nowUs) : 0;
    const float from12 = l.from12 + (255 - l.from12) * open;
    const float from3  = l.from3 * (1 - open);
    l.level12 = from12 + (f.level12 - from12) * p;
    l.level3  = from3  + (f.level3  - from3)  * p;
}

// What the dial at grid index `i` shows now.
protocol::ClockNodeData nodeData(uint8_t i) {
    protocol::ClockNodeData n;
    n.angle1DeciDeg = uint16_t(lroundf(hands[i][0].angle * 10)) % 3600;
    n.angle2DeciDeg = uint16_t(lroundf(hands[i][1].angle * 10)) % 3600;
    n.angle3DeciDeg = uint16_t(lroundf(hands[i][2].angle * 10)) % 3600;
    n.level12       = uint8_t(lroundf(levels[i].level12));
    n.level3        = uint8_t(lroundf(levels[i].level3));
    return n;
}

}  // namespace

float endingMs(const mailbox::Feel& f, float durationMs) {
    if (f.ending == mailbox::ENDING_SMOOTH) return 0;
    return fminf(f.ending == mailbox::ENDING_SWING ? SWING_MS : BOUNCE_MS, durationMs * MAX_SHARE);
}

float endingSize(const mailbox::Feel& f, float way) {
    return f.ending == mailbox::ENDING_SMOOTH ? 0 : fminf(f.sizeDeg, fabsf(way) * MAX_SIZE);
}

void begin() {
    memset(hands, 0, sizeof(hands));
    for (Levels& l : levels) l = {255, 0, 255, 0};   // hand 3 hidden
    for (auto& node : hands) {
        for (Hand& h : node) h.segment = -1;
    }
    motion  = nullptr;
    started = false;
}

void setMotion(const mailbox::Motion& m, int64_t nowUs) {
    motion = &m;
    for (uint8_t i = 0; i < mailbox::MAX_GRID; i++) {
        levels[i].from12 = levels[i].level12;
        levels[i].from3  = levels[i].level3;
        for (uint8_t k = 0; k < mailbox::HANDS; k++) {
            Hand& h = hands[i][k];
            const Segment& first = m.hands[i][k].segments[0];
            h.segment = -1;
            // Late: shift the whole plan of this hand, so its steps keep their spacing.
            const int32_t lateMs = int32_t(toMs(nowUs) - first.startMs);
            h.delayMs = (first.kind != mailbox::SEGMENT_NONE && lateMs > 0) ? lateMs : 0;
        }
    }
}

void step(int64_t nowUs) {
    const float dt = started ? float(nowUs - lastUs) / 1e6f : 0;
    started = true;
    lastUs  = nowUs;

    for (uint8_t i = 0; i < mailbox::MAX_GRID; i++) {
        for (uint8_t k = 0; k < mailbox::HANDS; k++) {
            Hand& h = hands[i][k];
            if (motion == nullptr) h.angle = wrap(h.angle + h.speed * dt);
            else                   stepHand(h, motion->hands[i][k], motion->lineDeg[k] + motion->lineShift[i], nowUs, dt);
        }
        // Late by the same time as hand 1, so the fade ends with the movement.
        if (motion != nullptr) stepLevels(levels[i], motion->fades[i], hands[i][0].delayMs, nowUs);
    }
}

void toFrame(const grid_map::Map& map, protocol::GlobalClockUpdate& out) {
    memset(&out, 0, sizeof(out));
    for (uint8_t a = 0; a < map.nodeCount; a++) out.nodes[a] = nodeData(map.gridIndexOf[a]);
}

void toShown(mailbox::Shown& out) {
    for (uint8_t i = 0; i < mailbox::MAX_GRID; i++) out.nodes[i] = nodeData(i);
}

}  // namespace clock_animator
