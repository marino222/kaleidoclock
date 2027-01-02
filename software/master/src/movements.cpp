#include "movements.h"

#include <string.h>

namespace movements {

namespace {

constexpr const char* LEVELS[]     = {"lively", "calm", "time", "mix"};
constexpr const char* CHARACTERS[] = {"soft", "even", "brisk", "playful"};
constexpr uint8_t     PACE_PCT[]   = {150, 125, 100, 75, 50};   // of the duration

constexpr Movement shortOne(uint8_t seconds, uint8_t sizeDeg) {
    return {seconds, 0, {40, 40, mailbox::ENDING_SMOOTH, sizeDeg}};
}
constexpr Movement longOne(uint8_t seconds) {
    return {seconds, 1, {15, 15, mailbox::ENDING_SMOOTH, 3}};
}

constexpr Set bit(Number n) { return Set(1 << n); }

bool valid(const Movement& m, Number n) {
    const mailbox::Feel& f = m.feel;
    return m.durationS >= minSeconds(n) && m.durationS <= maxSeconds(n) && m.holdS <= MAX_HOLD_S &&
           f.speedUp + f.brake <= maxRamps(n) && f.ending <= mailbox::ENDING_BOUNCE &&
           f.sizeDeg >= MIN_SIZE_DEG && f.sizeDeg <= MAX_SIZE_DEG;
}

// Looks up `text` in a list of names whose numbers are an enum.
template <typename Enum, size_t N>
bool find(const char* const (&names)[N], const char* text, Enum* out) {
    for (size_t i = 0; text != nullptr && i < N; i++) {
        if (strcmp(text, names[i]) == 0) { *out = Enum(i); return true; }
    }
    return false;
}

}  // namespace

// The durations make all movements turn at a similar speed: 30 to 95 degrees per
// second. The size fits it: a hand that arrives fast may bounce off further.
const Settings DEFAULTS = {
    bit(transitions::LINE_UP) | bit(transitions::LEFT_TO_RIGHT) |
        bit(numberOf(choreographies::WAVES)) | bit(numberOf(choreographies::STAR)),
    LEVEL_LIVELY, SOFT, NORMAL_PACE,
    {shortOne(5, 5),     // direct
     shortOne(12, 5),    // turn
     shortOne(12, 5),    // oppose
     shortOne(16, 3),    // line
     shortOne(16, 6),    // right
     shortOne(16, 6),    // centre
     shortOne(18, 4),    // wave
     longOne(35), longOne(35), longOne(35), longOne(35),   // waves, circle, spiral, loom
     longOne(45)}        // star: it turns once more
};

bool valid(const Settings& s) {
    for (Number n = 0; n < COUNT; n++) {
        if (!valid(s.each[n], n)) return false;
    }
    return s.mix != 0 && (s.mix & ~ALL) == 0 && s.level <= LEVEL_MIX && s.character <= PLAYFUL && s.pace <= MAX_PACE;
}

Set running(const Settings& s) {
    switch (s.level) {
        case LEVEL_LIVELY: return CHOREOGRAPHIES;
        case LEVEL_CALM:   return TRANSITIONS & ~ONLY_DIRECT;
        case LEVEL_MIX:    return s.mix;
        default:           return ONLY_DIRECT;
    }
}

uint32_t durationMs(const Settings& s, Number n) {
    const uint32_t seconds = (s.each[n].durationS * PACE_PCT[s.pace] + 50) / 100;
    return 1000 * (seconds < minSeconds(n) ? minSeconds(n) : seconds > maxSeconds(n) ? maxSeconds(n) : seconds);
}

Number pick(Set set, Number last, uint32_t random) {
    set &= ALL;
    if (last < COUNT && (set & ~bit(last))) set &= ~bit(last);   // there are others: not the same again
    uint8_t chosen = 0;
    for (Number n = 0; n < COUNT; n++) chosen += (set >> n) & 1;
    if (chosen == 0) return DIRECT;
    uint8_t skip = random % chosen;
    for (Number n = 0; n < COUNT; n++) {
        if (((set >> n) & 1) && skip-- == 0) return n;
    }
    return DIRECT;
}

const char* name(Number n) {
    return isChoreography(n) ? choreographies::name(choreographyOf(n)) : transitions::name(transitions::Transition(n));
}
const char* name(Level l)     { return l <= LEVEL_MIX ? LEVELS[l] : nullptr; }
const char* name(Character c) { return c <= PLAYFUL ? CHARACTERS[c] : nullptr; }

bool fromName(const char* text, Number* out) {
    for (Number n = 0; text != nullptr && n < COUNT; n++) {
        if (strcmp(text, name(n)) == 0) { *out = n; return true; }
    }
    return false;
}
bool fromName(const char* text, Level* out)     { return find(LEVELS, text, out); }
bool fromName(const char* text, Character* out) { return find(CHARACTERS, text, out); }

}  // namespace movements
