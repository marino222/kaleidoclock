// Unit tests for src/transitions.h and the adjustable curve (CURVE_FEEL).
//   pio test -d software/master -e native
#include <unity.h>
#include <math.h>
#include <string.h>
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

// Plans the whole grid for a time in the closed style, as clock_engine does.
void show(uint8_t hour, uint8_t minute, transitions::Transition t, uint32_t startMs, uint32_t ms, mailbox::Feel feel) {
    memset(&motion, 0, sizeof(motion));
    motion.feel = feel;
    memcpy(motion.lineDeg, transitions::LINE_DEG, sizeof(motion.lineDeg));
    for (uint8_t y = 0; y < H; y++) {
        for (uint8_t x = 0; x < W; x++) {
            const digits::Dial d = digits::at(hour, minute, x, y);
            const float deg[3] = {float(d.deg1), float(d.deg2), float(d.hasThird ? d.deg3 : d.deg1)};
            const auto p = transitions::plan(t, {x, y}, W, H, deg, d.unused ? 0 : 255, d.hasThird ? 255 : 0, startMs, ms);
            for (uint8_t k = 0; k < 3; k++) motion.hands[y * W + x][k].segments[0] = p.segments[k];
            motion.fades[y * W + x] = p.fade;
        }
    }
    clock_animator::setMotion(motion, int64_t(startMs) * 1000);
}

// The clock stands at 12:39 and is about to change to 12:40.
void begin(transitions::Transition t, mailbox::Feel feel) {
    clock_animator::begin();
    at(0);
    show(12, 39, transitions::DIRECT, 0, 0, feel);
    at(1);
    at(START);
    show(12, 40, t, START, MS, feel);
}

const mailbox::Feel FEELS[] = {{50, 50, mailbox::ENDING_SMOOTH}, {0, 0, mailbox::ENDING_SMOOTH},
                               {100, 100, mailbox::ENDING_SMOOTH}, {100, 0, mailbox::ENDING_SMOOTH},
                               {50, 50, mailbox::ENDING_SWING}, {50, 50, mailbox::ENDING_BOUNCE}};

// Every transition with every feel: all dials show the new time at the end, and
// no hand ever jumps.
void test_all_arrive_without_a_jump() {
    for (uint8_t t = 0; t < transitions::COUNT; t++) {
        for (const mailbox::Feel& f : FEELS) {
            begin(transitions::Transition(t), f);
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
            TEST_ASSERT_LESS_THAN_FLOAT(8, fastest);   // degrees per frame: at most 720 in 4.8 s, twice as fast at the top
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

// A black dial takes part: visible in the middle, black at the end. In Direct it stays black.
void test_black_dials() {
    uint8_t black = 255;                     // black before and after: the left dials of the 1
    for (uint8_t i = 0; i < W * H; i++) {
        if (digits::at(12, 39, i % W, i / W).unused && digits::at(12, 40, i % W, i / W).unused) black = i;
    }
    TEST_ASSERT_NOT_EQUAL(255, black);
    begin(transitions::FULL_TURN, FEELS[0]);
    at(START);
    TEST_ASSERT_EQUAL(0, shown.nodes[black].level12);
    at(START + MS / 2);
    TEST_ASSERT_EQUAL(255, shown.nodes[black].level12);
    at(END);
    TEST_ASSERT_EQUAL(0, shown.nodes[black].level12);
    begin(transitions::DIRECT, FEELS[0]);
    at(START + MS / 2);
    TEST_ASSERT_EQUAL(0, shown.nodes[black].level12);
}

// One hand by 100 degrees: the three endings.
void test_endings() {
    const mailbox::Ending endings[] = {mailbox::ENDING_SMOOTH, mailbox::ENDING_SWING, mailbox::ENDING_BOUNCE};
    for (mailbox::Ending e : endings) {
        clock_animator::begin();
        at(0);
        memset(&motion, 0, sizeof(motion));
        motion.feel = {50, 50, e};
        motion.hands[0][0].segments[0] = {mailbox::SEGMENT_TO_ANGLE, mailbox::CURVE_FEEL, mailbox::DIRECTION_SHORTEST, 0, 100, 0, 1000};
        clock_animator::setMotion(motion, 0);
        uint16_t farthest = 0;
        uint8_t  turns    = 0;               // how often the hand changes its direction
        int      way = 1, last = 0;
        for (uint32_t ms = 1; ms <= 1000; ms++) {
            at(ms);
            const int now = shown.nodes[0].angle1DeciDeg;
            if (now > farthest) farthest = now;
            if ((now - last) * way < 0) { way = -way; turns++; }
            last = now;
        }
        TEST_ASSERT_EQUAL(1000, last);
        TEST_ASSERT_EQUAL(e == mailbox::ENDING_SWING ? 1050 : 1000, farthest);
        TEST_ASSERT_EQUAL(e == mailbox::ENDING_SMOOTH ? 0 : e == mailbox::ENDING_SWING ? 1 : 4, turns);
    }
}

void test_pick() {
    using namespace transitions;
    Transition last = DIRECT;
    uint8_t seen = 0;
    for (uint32_t r = 0; r < 1000; r++) {
        const Transition t = pick(0x3F, last, r * 2654435761u >> 7);
        TEST_ASSERT_NOT_EQUAL(last, t);
        seen |= 1 << t;
        last = t;
    }
    TEST_ASSERT_EQUAL(0x3F, seen);
    TEST_ASSERT_EQUAL(LINE_UP, pick(1 << LINE_UP, LINE_UP, 7));    // the only one: always
    TEST_ASSERT_EQUAL(DIRECT, pick(0, LINE_UP, 7));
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
    RUN_TEST(test_black_dials);
    RUN_TEST(test_endings);
    RUN_TEST(test_pick);
    RUN_TEST(test_colors);
    return UNITY_END();
}
