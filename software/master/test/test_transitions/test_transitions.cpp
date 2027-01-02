// Unit tests for src/transitions.h and the adjustable curve (CURVE_FEEL).
//   pio test -d software/master -e native
#include <unity.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../../src/choreographies.h"
#include "../../src/clock_animator.h"
#include "../../src/color.h"
#include "../../src/digits.h"
#include "../../src/transitions.h"

namespace {

constexpr uint8_t  W = digits::COLUMNS, H = digits::ROWS;
constexpr uint32_t START = 1000, MS = 8000, END = START + MS;

mailbox::Motion motion;
mailbox::Shown  shown;

void at(uint32_t ms) {
    clock_animator::step(int64_t(ms) * 1000);
    clock_animator::toShown(shown);
}

// Degrees between two angles in tenths, 0..180.
float apart(uint16_t a, uint16_t b) {
    const float d = fabsf(a / 10.0f - b / 10.0f);
    return d > 180 ? 360 - d : d;
}

// What the dial shows at hour:minute in the closed style, as in clock_engine.
transitions::Target target(uint8_t hour, uint8_t minute, uint8_t x, uint8_t y) {
    const digits::Dial d = digits::at(hour, minute, x, y);
    return {{float(d.deg1), float(d.deg2), float(d.hasThird ? d.deg3 : d.deg1)}, uint8_t(d.unused ? 0 : 255), uint8_t(d.hasThird ? 255 : 0), false, d.swapped};
}

constexpr uint32_t HOLD = 1000;

// Plans the whole grid for a time, as clock_engine does. way: a transition, or
// 100 + a choreography.
void show(uint8_t hour, uint8_t minute, int way, uint32_t startMs, uint32_t ms, mailbox::Feel feel) {
    memset(&motion, 0, sizeof(motion));
    motion.feel = feel;
    memcpy(motion.lineDeg, transitions::LINE_DEG, sizeof(motion.lineDeg));
    choreographies::Course course{};
    if (way >= 100) {
        if (feel.speedUp + feel.brake > choreographies::MAX_RAMPS_PCT) { feel.speedUp /= 2; feel.brake /= 2; }
        motion.feel = feel;
        float longest = 0;
        for (uint8_t i = 0; i < W * H; i++) {
            const mailbox::GridPos pos = {uint8_t(i % W), uint8_t(i / W)};
            longest = fmaxf(longest, choreographies::longestWay(choreographies::Choreography(way - 100), pos, W, H, target(hour, minute, pos.x, pos.y), feel));
        }
        course = choreographies::course(longest, ms, HOLD, feel);
        motion.feelMs = course.feelMs;
    }
    for (uint8_t y = 0; y < H; y++) {
        for (uint8_t x = 0; x < W; x++) {
            transitions::Target to = target(hour, minute, x, y);
            const transitions::Target before = target(12, 39, x, y);
            to.same = memcmp(to.deg, before.deg, sizeof(to.deg)) == 0 && to.level12 == before.level12 && to.level3 == before.level3;
            const uint8_t i = y * W + x;
            if (way >= 100) {
                const auto p = choreographies::plan(choreographies::Choreography(way - 100), {x, y}, W, H, to, feel, course, startMs);
                for (uint8_t k = 0; k < 3; k++) memcpy(motion.hands[i][k].segments, p.segments[k], sizeof(p.segments[k]));
                motion.fades[i] = p.fade;
                continue;
            }
            const auto t = transitions::Transition(way);
            const auto p = transitions::plan(t, {x, y}, W, H, to, startMs, ms);
            for (uint8_t k = 0; k < 3; k++) motion.hands[i][k].segments[0] = p.segments[k];
            motion.fades[i] = p.fade;
            motion.lineShift[i] = transitions::lineShift(t, {x, y});
        }
    }
    clock_animator::setMotion(motion, int64_t(startMs) * 1000);
}

// The clock stands at 12:39 and is about to change to 12:40.
void begin(int t, mailbox::Feel feel) {
    clock_animator::begin();
    at(0);
    show(12, 39, transitions::DIRECT, 0, 0, feel);
    at(1);
    at(START);
    show(12, 40, t, START, MS, feel);
}

const mailbox::Feel FEELS[] = {{40, 40, mailbox::ENDING_SMOOTH, 10}, {0, 0, mailbox::ENDING_SMOOTH, 10},
                               {50, 50, mailbox::ENDING_SMOOTH, 10}, {100, 0, mailbox::ENDING_SMOOTH, 10},
                               {40, 40, mailbox::ENDING_SWING, 20}, {40, 40, mailbox::ENDING_BOUNCE, 20}};

// Every transition and choreography with every feel: all dials show the new time
// at the end, and no hand ever jumps.
void test_all_arrive_without_a_jump() {
    for (int t = 0; t < 100 + choreographies::COUNT; t++) {
        if (t == transitions::COUNT) t = 100;
        for (const mailbox::Feel& f : FEELS) {
            begin(t, f);
            at(START);
            mailbox::Shown before = shown;
            float fastest = 0;
            for (uint32_t ms = START + 16; ms < END; ms += 16) {
                at(ms);
                for (uint8_t i = 0; i < W * H; i++) {
                    fastest = fmaxf(fastest, apart(shown.nodes[i].angle1DeciDeg, before.nodes[i].angle1DeciDeg));
                    fastest = fmaxf(fastest, apart(shown.nodes[i].angle2DeciDeg, before.nodes[i].angle2DeciDeg));
                }
                before = shown;
            }
            // Degrees per frame: at most 720 in 4.8 s, twice as fast at the top. The
            // choreographies turn in 5.4 of the 8 s here. In the clock they have 12 at least.
            TEST_ASSERT_LESS_THAN_FLOAT(t < 100 ? 8 : 14, fastest);
            at(END);
            for (uint8_t i = 0; i < W * H; i++) {
                const digits::Dial d = digits::at(12, 40, i % W, i / W);
                const auto& n = shown.nodes[i];
                TEST_ASSERT_LESS_THAN_FLOAT(0.2f, apart(n.angle1DeciDeg, d.deg1 * 10));
                TEST_ASSERT_LESS_THAN_FLOAT(0.2f, apart(n.angle2DeciDeg, d.deg2 * 10));
                if (d.hasThird) TEST_ASSERT_LESS_THAN_FLOAT(0.2f, apart(n.angle3DeciDeg, d.deg3 * 10));
                TEST_ASSERT_EQUAL(d.unused ? 0 : 255, n.level12);
                TEST_ASSERT_EQUAL(d.hasThird ? 255 : 0, n.level3);
            }
        }
    }
}

// Direct leaves alone what stays the same. All others move every dial.
void test_who_moves() {
    for (uint8_t t = 0; t < transitions::COUNT; t++) {
        begin(transitions::Transition(t), FEELS[0]);
        at(START);
        const mailbox::Shown before = shown;
        bool moved[W * H] = {};
        for (uint32_t ms = START; ms < END; ms += 50) {
            at(ms);
            for (uint8_t i = 0; i < W * H; i++) {
                moved[i] |= apart(shown.nodes[i].angle1DeciDeg, before.nodes[i].angle1DeciDeg) > 5;
            }
        }
        for (uint8_t i = 0; i < W * H; i++) {
            if (t == transitions::DIRECT) { if (i % W < 4) TEST_ASSERT_FALSE(moved[i]); }   // the 12 of 12:40
            else                          TEST_ASSERT_TRUE(moved[i]);
        }
    }
}

// In the middle all dials are one pattern of parallel lines, and it turns.
void test_line_up() {
    begin(transitions::LINE_UP, FEELS[0]);
    uint16_t last = 0;
    for (uint32_t ms = START + MS * 4 / 10; ms <= START + MS * 6 / 10; ms += 100) {
        at(ms);
        for (uint8_t i = 0; i < W * H; i++) {
            TEST_ASSERT_LESS_THAN_FLOAT(0.2f, apart(shown.nodes[i].angle1DeciDeg, shown.nodes[0].angle1DeciDeg));
            TEST_ASSERT_GREATER_THAN_FLOAT(179.8f, apart(shown.nodes[i].angle1DeciDeg, shown.nodes[i].angle2DeciDeg));
        }
        TEST_ASSERT_GREATER_THAN_FLOAT(2, apart(shown.nodes[0].angle1DeciDeg, last));
        last = shown.nodes[0].angle1DeciDeg;
    }
}

// Column 0 is there while the last one still moves.
void test_waves() {
    begin(transitions::LEFT_TO_RIGHT, FEELS[0]);
    at(START + MS * 7 / 10);
    TEST_ASSERT_LESS_THAN_FLOAT(0.2f, apart(shown.nodes[0].angle1DeciDeg, digits::at(12, 40, 0, 0).deg1 * 10));
    TEST_ASSERT_GREATER_THAN_FLOAT(5, apart(shown.nodes[W - 1].angle1DeciDeg, digits::at(12, 40, W - 1, 0).deg1 * 10));
}

// While the hands move there are two per dial. The third one and the black dials
// of the new digit only come when the movement has nearly finished.
void test_two_hands_while_moving() {
    for (int t = 1; t < 100 + choreographies::COUNT; t++) {
        if (t == transitions::COUNT) t = 100;
        begin(t, FEELS[0]);
        uint32_t last = 0;
        for (uint32_t ms = START + MS * 2 / 10; ms <= END; ms += 50) {
            at(ms);
            for (uint8_t i = 0; i < W * H; i++) {
                const mailbox::Fade& f = motion.fades[i];
                last = fmaxf(last, f.startMs + f.durationMs);
                if (ms < f.openStartMs + f.openMs || ms > f.startMs) continue;
                TEST_ASSERT_EQUAL(0, shown.nodes[i].level3);
                TEST_ASSERT_EQUAL(255, shown.nodes[i].level12);
            }
        }
        TEST_ASSERT_UINT32_WITHIN(5, END, last);      // the last dial arrives exactly at the end
    }
}

// What makes the choreographies: both hands of a dial turn equally fast, until the
// one with the shorter way brakes. So their angle stays as in the figure, or they
// mirror each other.
void test_hands_in_step() {
    const mailbox::Feel feels[] = {{15, 15, mailbox::ENDING_SMOOTH, 10}, {25, 0, mailbox::ENDING_BOUNCE, 12}, {20, 30, mailbox::ENDING_SWING, 6}};
    for (const mailbox::Feel& feel : feels) {
        for (uint8_t c = 0; c < choreographies::COUNT; c++) {
            begin(100 + c, feel);
            const bool together = c == choreographies::WAVES || c == choreographies::SPIRAL;
            uint32_t compared = 0;
            for (uint32_t ms = START; ms <= END; ms += 16) {
                at(ms);
                for (uint8_t i = 0; i < W * H; i++) {
                    const mailbox::Segment &a = motion.hands[i][0].segments[1], &b = motion.hands[i][1].segments[1];
                    TEST_ASSERT_EQUAL_UINT32(a.startMs, b.startMs);
                    const uint32_t shorter = a.durationMs < b.durationMs ? a.durationMs : b.durationMs;
                    const uint32_t ending  = feel.ending == mailbox::ENDING_SMOOTH ? 0 : 900;
                    if (ms < a.startMs || ms > a.startMs + shorter - ending - motion.feelMs * feel.brake / 100) continue;
                    const mailbox::Segment &fa = motion.hands[i][0].segments[0], &fb = motion.hands[i][1].segments[0];
                    const float ta = shown.nodes[i].angle1DeciDeg / 10.0f - fa.value, tb = shown.nodes[i].angle2DeciDeg / 10.0f - fb.value;
                    const float off = fabsf(remainderf(together ? ta - tb : ta + tb, 360));
                    TEST_ASSERT_LESS_THAN_FLOAT(0.4f, off);   // tenths, and whole ms at 130 degrees per second
                    compared++;
                }
            }
            TEST_ASSERT_GREATER_THAN_UINT32(1000, compared);
        }
    }
}

// Direct: a dial that stays the same doesn't change at all, not even its third hand.
void test_direct_leaves_the_same_alone() {
    clock_animator::begin();
    at(0);
    show(12, 39, transitions::DIRECT, 0, 0, FEELS[0]);
    at(START);
    const mailbox::Shown before = shown;
    show(12, 38, transitions::DIRECT, START, MS, FEELS[0]);   // the 3 stays, with its third hand
    for (uint32_t ms = START; ms <= END; ms += 100) {
        at(ms);
        for (uint8_t i = 0; i < W * H; i++) {
            if (i % W < 6) TEST_ASSERT_EQUAL_MEMORY(&before.nodes[i], &shown.nodes[i], sizeof(shown.nodes[i]));
        }
    }
    TEST_ASSERT_EQUAL(255, shown.nodes[W + 5].level3);        // right in the middle of the 3
}

// During the pause every dial stands in the figure.
void test_figures() {
    for (uint8_t c = 0; c < choreographies::COUNT; c++) {
        begin(100 + c, FEELS[0]);
        const uint32_t go = uint32_t((MS - HOLD) * 0.22f);
        for (uint32_t ms = START + go + 20; ms < START + go + HOLD; ms += 90) {
            at(ms);
            for (uint8_t i = 0; i < W * H; i++) {
                float deg[2];
                const bool swapped = target(12, 40, i % W, i / W).swapped;
                choreographies::figure(choreographies::Choreography(c), {uint8_t(i % W), uint8_t(i / W)}, W, H, deg);
                TEST_ASSERT_LESS_THAN_FLOAT(0.2f, apart(shown.nodes[i].angle1DeciDeg, deg[swapped] * 10));
                TEST_ASSERT_LESS_THAN_FLOAT(0.2f, apart(shown.nodes[i].angle2DeciDeg, deg[!swapped] * 10));
            }
        }
    }
}

// The figures on every size: angles in range, and the middle is where it should be.
void test_figures_on_every_size() {
    const uint8_t sizes[][2] = {{8, 3}, {6, 8}, {12, 6}, {6, 12}};
    for (const auto& s : sizes) {
        for (uint8_t c = 0; c < choreographies::COUNT; c++) {
            for (uint8_t y = 0; y < s[1]; y++) {
                for (uint8_t x = 0; x < s[0]; x++) {
                    float deg[2];
                    choreographies::figure(choreographies::Choreography(c), {x, y}, s[0], s[1], deg);
                    for (float d : deg) { TEST_ASSERT_TRUE(d >= 0); TEST_ASSERT_TRUE(d < 360); }
                }
            }
        }
        float deg[2];
        choreographies::figure(choreographies::SPIRAL, {0, 0}, s[0], s[1], deg);                              // top left: to the lower right
        TEST_ASSERT_TRUE(deg[0] > 90 && deg[0] < 180);
        choreographies::figure(choreographies::SPIRAL, {uint8_t(s[0] - 1), uint8_t(s[1] - 1)}, s[0], s[1], deg);   // and back
        TEST_ASSERT_TRUE(deg[0] > 270 && deg[0] < 360);
    }
}

// The endings, in every transition: each hand goes past its target, or back from
// it, by the chosen size, and never further. Only in the last second.
void test_endings() {
    for (uint8_t t = transitions::FULL_TURN; t < transitions::COUNT; t++) {
        for (mailbox::Ending e : {mailbox::ENDING_SWING, mailbox::ENDING_BOUNCE}) {
            begin(transitions::Transition(t), {40, 40, e, 10});
            // In the waves the other dials end earlier: look at the last column only.
            for (uint8_t i : {uint8_t(W - 1), uint8_t(W * H - 1)}) {
                const float target = digits::at(12, 40, i % W, i / W).deg1 * 10.0f;
                float farthest = 0;
                clock_animator::begin();
                begin(transitions::Transition(t), {40, 40, e, 10});
                for (uint32_t ms = END - 890; ms < END; ms += 5) {
                    at(ms);
                    if (e == mailbox::ENDING_BOUNCE && ms < END - 780) continue;   // not there yet
                    farthest = fmaxf(farthest, apart(shown.nodes[i].angle1DeciDeg, target));
                }
                TEST_ASSERT_FLOAT_WITHIN(0.6f, 10, farthest);
                at(END);
                TEST_ASSERT_LESS_THAN_FLOAT(0.2f, apart(shown.nodes[i].angle1DeciDeg, target));
            }
        }
    }
}

// A hand that hardly moves swings little, one that stands still not at all.
void test_small_ways() {
    for (float way : {0.0f, 20.0f}) {
        clock_animator::begin();
        at(0);
        memset(&motion, 0, sizeof(motion));
        motion.feel = {40, 40, mailbox::ENDING_SWING, 20};
        motion.hands[0][0].segments[0] = {mailbox::SEGMENT_TO_ANGLE, mailbox::CURVE_FEEL, mailbox::DIRECTION_SHORTEST, 0, way, 0, MS};
        clock_animator::setMotion(motion, 0);
        uint16_t farthest = 0;
        for (uint32_t ms = 1; ms <= MS; ms += 5) {
            at(ms);
            if (shown.nodes[0].angle1DeciDeg < 1800) farthest = fmaxf(farthest, shown.nodes[0].angle1DeciDeg);
        }
        TEST_ASSERT_FLOAT_WITHIN(1, way * 12.5f, farthest);   // tenths of a degree, a quarter more than the way
    }
}

// In the middle each dial is one straight line, and neighbours differ by the same angle.
void test_wave_field() {
    begin(transitions::WAVE_FIELD, FEELS[0]);
    at(START + MS / 2);
    for (uint8_t i = 0; i < W * H; i++) {
        TEST_ASSERT_GREATER_THAN_FLOAT(179.8f, apart(shown.nodes[i].angle1DeciDeg, shown.nodes[i].angle2DeciDeg));
        if (i % W > 0) TEST_ASSERT_FLOAT_WITHIN(0.2f, 45, apart(shown.nodes[i].angle1DeciDeg, shown.nodes[i - 1].angle1DeciDeg));
    }
}

// The two line movements at 16 s: over all minute changes of 12 hours, no hand
// turns faster than 110 degrees per second, and all arrive.
void test_line_speed() {
    constexpr uint32_t LONG = 16000, FRAME = 50;
    for (transitions::Transition t : {transitions::LINE_UP, transitions::WAVE_FIELD}) {
        float   fastest = 0;
        uint16_t worst  = 0;
        for (uint16_t m = 0; m < 720; m++) {
            const uint16_t next = (m + 1) % 720;
            clock_animator::begin();
            at(0);
            show(m / 60, m % 60, transitions::DIRECT, 0, 0, FEELS[0]);
            at(1);
            at(START);
            show(next / 60, next % 60, t, START, LONG, FEELS[0]);
            at(START);
            mailbox::Shown before = shown;
            for (uint32_t ms = START + FRAME; ms <= START + LONG; ms += FRAME) {
                at(ms);
                for (uint8_t i = 0; i < W * H; i++) {
                    const auto &n = shown.nodes[i], &b = before.nodes[i];
                    const float step = fmaxf(apart(n.angle1DeciDeg, b.angle1DeciDeg),
                                             fmaxf(apart(n.angle2DeciDeg, b.angle2DeciDeg), apart(n.angle3DeciDeg, b.angle3DeciDeg)));
                    if (step * 1000 / FRAME > fastest) { fastest = step * 1000 / FRAME; worst = m; }
                }
                before = shown;
            }
            for (uint8_t i = 0; i < W * H; i++) {
                const transitions::Target to = target(next / 60, next % 60, i % W, i / W);
                TEST_ASSERT_LESS_THAN_FLOAT(0.2f, apart(shown.nodes[i].angle1DeciDeg, uint16_t(to.deg[0] * 10)));
                TEST_ASSERT_LESS_THAN_FLOAT(0.2f, apart(shown.nodes[i].angle2DeciDeg, uint16_t(to.deg[1] * 10)));
                TEST_ASSERT_LESS_THAN_FLOAT(0.2f, apart(shown.nodes[i].angle3DeciDeg, uint16_t(to.deg[2] * 10)));
            }
        }
        char text[80];
        snprintf(text, sizeof(text), "%s: %.1f deg/s, from minute %u:%02u", transitions::name(t), fastest, worst / 60, worst % 60);
        TEST_MESSAGE(text);
        TEST_ASSERT_LESS_OR_EQUAL_FLOAT(110, fastest);
    }
}

// Every color the displays have survives the way to the page and back.
void test_colors() {
    for (uint32_t c = 0; c <= 0xFFFF; c++) {
        char     hex[7];
        uint16_t back;
        color::toHex(uint16_t(c), hex);
        TEST_ASSERT_TRUE(color::parse(hex, &back));
        TEST_ASSERT_EQUAL_HEX16(c, back);
    }
    uint16_t out;
    TEST_ASSERT_TRUE(color::parse("#ffffff", &out));
    TEST_ASSERT_EQUAL_HEX16(0xFFFF, out);
    for (const char* bad : {"", "fff", "#12345g", "1234567", "-12345"}) TEST_ASSERT_FALSE(color::parse(bad, &out));
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_all_arrive_without_a_jump);
    RUN_TEST(test_who_moves);
    RUN_TEST(test_line_up);
    RUN_TEST(test_waves);
    RUN_TEST(test_two_hands_while_moving);
    RUN_TEST(test_hands_in_step);
    RUN_TEST(test_direct_leaves_the_same_alone);
    RUN_TEST(test_figures);
    RUN_TEST(test_figures_on_every_size);
    RUN_TEST(test_endings);
    RUN_TEST(test_small_ways);
    RUN_TEST(test_wave_field);
    RUN_TEST(test_line_speed);
    RUN_TEST(test_colors);
    return UNITY_END();
}
