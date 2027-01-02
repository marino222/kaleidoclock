// Unit tests for src/movements.h: names, ranges, levels, pace and pick().
//   pio test -d software/master -e native
#include <unity.h>
#include <string.h>
#include "../../src/movements.h"

using namespace movements;

void setUp() {}
void tearDown() {}

namespace {

// --- names ---

void test_names_round_trip() {
    TEST_ASSERT_EQUAL(12, COUNT);
    for (Number n = 0; n < COUNT; n++) {
        TEST_ASSERT_NOT_NULL(name(n));
        Number back = NONE;
        TEST_ASSERT_TRUE(fromName(name(n), &back));
        TEST_ASSERT_EQUAL(n, back);
    }
    for (int i = 0; i <= LEVEL_MIX; i++) {
        Level back;
        TEST_ASSERT_TRUE(fromName(name(Level(i)), &back));
        TEST_ASSERT_EQUAL(i, back);
    }
    for (int i = 0; i <= PLAYFUL; i++) {
        Character back;
        TEST_ASSERT_TRUE(fromName(name(Character(i)), &back));
        TEST_ASSERT_EQUAL(i, back);
    }
}

void test_unknown_names_refused() {
    Number    n;
    Level     l;
    Character c;
    for (const char* bad : {static_cast<const char*>(nullptr), "", "nothing", "Star", "star "}) {
        TEST_ASSERT_FALSE(fromName(bad, &n));
        TEST_ASSERT_FALSE(fromName(bad, &l));
        TEST_ASSERT_FALSE(fromName(bad, &c));
    }
    TEST_ASSERT_NULL(name(Level(4)));
    TEST_ASSERT_NULL(name(Character(4)));
}

// --- valid ---

void test_defaults_are_valid() {
    TEST_ASSERT_TRUE(valid(DEFAULTS));
}

// DEFAULTS with one change.
template <typename Change>
bool validWith(Change change) {
    Settings s = DEFAULTS;
    change(s);
    return valid(s);
}

void test_valid_mix_level_pace() {
    TEST_ASSERT_FALSE(validWith([](Settings& s) { s.mix = 0; }));
    TEST_ASSERT_FALSE(validWith([](Settings& s) { s.mix = 1 << COUNT; }));
    TEST_ASSERT_FALSE(validWith([](Settings& s) { s.mix = ALL | 0x8000; }));
    TEST_ASSERT_TRUE(validWith([](Settings& s) { s.mix = ALL; }));
    TEST_ASSERT_TRUE(validWith([](Settings& s) { s.pace = MAX_PACE; }));
    TEST_ASSERT_FALSE(validWith([](Settings& s) { s.pace = 5; }));
    TEST_ASSERT_TRUE(validWith([](Settings& s) { s.level = LEVEL_MIX; }));
    TEST_ASSERT_FALSE(validWith([](Settings& s) { s.level = Level(4); }));
    TEST_ASSERT_FALSE(validWith([](Settings& s) { s.character = Character(4); }));
}

// Every movement: the ends of each range are fine, one further is not.
void test_valid_each_movement() {
    for (Number n = 0; n < COUNT; n++) {
        const bool    choreography = isChoreography(n);
        const uint8_t low = choreography ? 12 : 3, high = choreography ? 45 : 20, ramps = choreography ? 50 : 100;
        auto with = [n](auto change) {
            return validWith([n, change](Settings& s) { change(s.each[n]); });
        };
        TEST_ASSERT_TRUE(with([low](Movement& m) { m.durationS = low; }));
        TEST_ASSERT_TRUE(with([high](Movement& m) { m.durationS = high; }));
        TEST_ASSERT_FALSE(with([low](Movement& m) { m.durationS = low - 1; }));
        TEST_ASSERT_FALSE(with([high](Movement& m) { m.durationS = high + 1; }));
        TEST_ASSERT_TRUE(with([ramps](Movement& m) { m.feel.speedUp = ramps / 2; m.feel.brake = ramps / 2; }));
        TEST_ASSERT_FALSE(with([ramps](Movement& m) { m.feel.speedUp = ramps / 2; m.feel.brake = ramps / 2 + 1; }));
        TEST_ASSERT_TRUE(with([](Movement& m) { m.holdS = 5; }));
        TEST_ASSERT_FALSE(with([](Movement& m) { m.holdS = 6; }));
        TEST_ASSERT_TRUE(with([](Movement& m) { m.feel.sizeDeg = 3; }));
        TEST_ASSERT_TRUE(with([](Movement& m) { m.feel.sizeDeg = 20; }));
        TEST_ASSERT_FALSE(with([](Movement& m) { m.feel.sizeDeg = 2; }));
        TEST_ASSERT_FALSE(with([](Movement& m) { m.feel.sizeDeg = 21; }));
        TEST_ASSERT_FALSE(with([](Movement& m) { m.feel.ending = mailbox::Ending(mailbox::ENDING_BOUNCE + 1); }));
    }
}

// --- running ---

void test_running_per_level() {
    Settings s = DEFAULTS;
    s.mix = (1 << DIRECT) | (1 << numberOf(choreographies::LOOM));
    s.level = LEVEL_LIVELY;
    TEST_ASSERT_EQUAL_HEX16(0x0F80, running(s));       // the 5 choreographies
    s.level = LEVEL_CALM;
    TEST_ASSERT_EQUAL_HEX16(0x007E, running(s));       // the transitions except direct
    s.level = LEVEL_TIME;
    TEST_ASSERT_EQUAL_HEX16(0x0001, running(s));       // only direct
    s.level = LEVEL_MIX;
    TEST_ASSERT_EQUAL_HEX16(s.mix, running(s));
    for (int l = 0; l <= LEVEL_MIX; l++) {
        s = DEFAULTS;
        s.level = Level(l);
        TEST_ASSERT_NOT_EQUAL(0, running(s));
    }
}

// --- durationMs ---

void test_duration_normal_pace() {
    for (Number n = 0; n < COUNT; n++) {
        TEST_ASSERT_EQUAL_UINT32(DEFAULTS.each[n].durationS * 1000, durationMs(DEFAULTS, n));
    }
}

void test_duration_paces() {
    Settings s = DEFAULTS;
    s.each[DIRECT].durationS = 12;
    const uint32_t expected[] = {18000, 15000, 12000, 9000, 6000};
    for (uint16_t pace = 0; pace <= MAX_PACE; pace++) {
        s.pace = pace;
        TEST_ASSERT_EQUAL_UINT32(expected[pace], durationMs(s, DIRECT));
    }
}

void test_duration_clamped() {
    Settings s = DEFAULTS;
    const Number star = numberOf(choreographies::STAR);
    s.pace = 0;
    s.each[star].durationS = 45;
    TEST_ASSERT_EQUAL_UINT32(45000, durationMs(s, star));
    s.pace = 4;
    s.each[DIRECT].durationS = 5;
    TEST_ASSERT_EQUAL_UINT32(3000, durationMs(s, DIRECT));
    for (Number n = 0; n < COUNT; n++) {
        for (uint16_t pace = 0; pace <= MAX_PACE; pace++) {
            for (uint8_t seconds : {minSeconds(n), maxSeconds(n)}) {
                s.pace = pace;
                s.each[n].durationS = seconds;
                TEST_ASSERT_TRUE(durationMs(s, n) >= minSeconds(n) * 1000u);
                TEST_ASSERT_TRUE(durationMs(s, n) <= maxSeconds(n) * 1000u);
            }
        }
    }
}

// --- pick ---

// Short and long ones mixed: never the same twice, and every member comes up.
void test_pick_mixed() {
    const Set sets[] = {Set((1 << DIRECT) | (1 << transitions::WAVE_FIELD) | (1 << numberOf(choreographies::WAVES)) |
                            (1 << numberOf(choreographies::STAR))),
                        Set((1 << transitions::LINE_UP) | (1 << numberOf(choreographies::CIRCLE))), ALL};
    for (Set set : sets) {
        Number last = NONE;
        Set    seen = 0;
        for (uint32_t r = 0; r < 1000; r++) {
            const Number n = pick(set, last, r * 2654435761u >> 7);
            TEST_ASSERT_TRUE(n < COUNT);
            TEST_ASSERT_TRUE(set >> n & 1);
            TEST_ASSERT_NOT_EQUAL(last, n);
            seen |= 1 << n;
            last = n;
        }
        TEST_ASSERT_EQUAL_HEX16(set, seen);
    }
}

void test_pick_one_or_none() {
    for (Number n = 0; n < COUNT; n++) {
        for (uint32_t r : {0u, 7u, 0xFFFFFFFFu}) {
            TEST_ASSERT_EQUAL(n, pick(Set(1 << n), n, r));
            TEST_ASSERT_EQUAL(n, pick(Set(1 << n), NONE, r));
        }
    }
    TEST_ASSERT_EQUAL(DIRECT, pick(0, NONE, 7));
    TEST_ASSERT_EQUAL(DIRECT, pick(0, transitions::LINE_UP, 7));
}

}  // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_names_round_trip);
    RUN_TEST(test_unknown_names_refused);
    RUN_TEST(test_defaults_are_valid);
    RUN_TEST(test_valid_mix_level_pace);
    RUN_TEST(test_valid_each_movement);
    RUN_TEST(test_running_per_level);
    RUN_TEST(test_duration_normal_pace);
    RUN_TEST(test_duration_paces);
    RUN_TEST(test_duration_clamped);
    RUN_TEST(test_pick_mixed);
    RUN_TEST(test_pick_one_or_none);
    return UNITY_END();
}
