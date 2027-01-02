#include "transitions.h"

#include <math.h>
#include <string.h>

namespace transitions {

namespace {

// Waves: each dial moves for this share of the time. The rest is the spread
// between the first and the last one.
constexpr float WAVE_MOVE = 0.6f;

// fade()
constexpr float FADE_SHARE = 0.12f, MAX_FADE_MS = 1500;

// When a dial starts within a wave, 0 = first, 1 = last.
float waveOrder(Transition t, mailbox::GridPos pos, uint8_t width, uint8_t height) {
    if (t == LEFT_TO_RIGHT) return width > 1 ? float(pos.x) / (width - 1) : 0;
    const float cx = (width - 1) / 2.0f, cy = (height - 1) / 2.0f;
    const float farthest = hypotf(cx, cy);
    return farthest > 0 ? hypotf(pos.x - cx, pos.y - cy) / farthest : 0;
}

// WAVE_FIELD: against the direction of the turn, so the wave runs to the right
// and slightly down. One wave is as long as 8 columns.
constexpr int16_t SHIFT_X = -45, SHIFT_Y = -20;

constexpr const char* NAMES[COUNT] = {"direct", "turn", "oppose", "line", "right", "centre", "wave"};
constexpr const char* ENDINGS[]    = {"smooth", "swing", "bounce"};

}  // namespace

int16_t lineShift(Transition t, mailbox::GridPos pos) {
    return t == WAVE_FIELD ? (pos.x * SHIFT_X + pos.y * SHIFT_Y) % 360 : 0;
}

mailbox::Fade fade(const Target& target, uint32_t startMs, uint32_t endMs) {
    const uint32_t part = uint32_t(fminf((endMs - startMs) * FADE_SHARE, MAX_FADE_MS));
    return {target.level12, target.level3, endMs - part, part, startMs, part};
}

Plan plan(Transition t, mailbox::GridPos pos, uint8_t width, uint8_t height,
          const Target& target, uint32_t startMs, uint32_t durationMs) {
    if (t == LEFT_TO_RIGHT || t == FROM_CENTRE) {
        const uint32_t endMs = startMs + durationMs;
        const uint32_t ownMs = uint32_t(durationMs * WAVE_MOVE);
        startMs += uint32_t((durationMs - ownMs) * waveOrder(t, pos, width, height));
        // The last dials need the whole rest: no rounding error at the end.
        durationMs = int32_t(endMs - startMs - ownMs) < 0 ? endMs - startMs : ownMs;
    }

    Plan p{};
    for (uint8_t k = 0; k < mailbox::HANDS; k++) {
        mailbox::Segment& s = p.segments[k];
        s.kind       = t == LINE_UP || t == WAVE_FIELD ? mailbox::SEGMENT_LINE_UP : mailbox::SEGMENT_TO_ANGLE;
        s.curve      = mailbox::CURVE_FEEL;
        s.value      = target.deg[k];
        s.startMs    = startMs;
        s.durationMs = durationMs;
        if (t == DIRECT) continue;                        // DIRECTION_SHORTEST, no extra turn
        s.extraTurns = t == WAVE_FIELD ? 2 : 1;
        s.direction  = (t == OPPOSING && k == 1) ? mailbox::DIRECTION_CCW : mailbox::DIRECTION_CW;
    }

    p.fade = fade(target, startMs, startMs + durationMs);
    if (t == DIRECT && target.same) p.fade.openMs = 0;    // nothing moves: nothing blinks
    return p;
}

uint8_t pickBit(uint8_t ticked, uint8_t count, uint8_t last, uint32_t random) {
    ticked &= (1 << count) - 1;
    if (last < count && (ticked & ~(1 << last))) ticked &= ~(1 << last);   // others are ticked: not the same again
    uint8_t chosen = 0;
    for (uint8_t i = 0; i < count; i++) chosen += (ticked >> i) & 1;
    if (chosen == 0) return 0;
    uint8_t n = random % chosen;
    for (uint8_t i = 0; i < count; i++) {
        if (((ticked >> i) & 1) && n-- == 0) return i;
    }
    return 0;
}

Transition pick(uint8_t ticked, Transition last, uint32_t random) {
    return Transition(pickBit(ticked, COUNT, last, random));
}

const char* name(Transition t)      { return t < COUNT ? NAMES[t] : nullptr; }
const char* name(mailbox::Ending e) { return e <= mailbox::ENDING_BOUNCE ? ENDINGS[e] : nullptr; }

bool fromName(const char* text, Transition* out) {
    for (uint8_t t = 0; text != nullptr && t < COUNT; t++) {
        if (strcmp(text, NAMES[t]) == 0) { *out = Transition(t); return true; }
    }
    return false;
}

bool fromName(const char* text, mailbox::Ending* out) {
    for (uint8_t e = 0; text != nullptr && e <= mailbox::ENDING_BOUNCE; e++) {
        if (strcmp(text, ENDINGS[e]) == 0) { *out = mailbox::Ending(e); return true; }
    }
    return false;
}

}  // namespace transitions
