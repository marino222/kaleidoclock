// Unit tests for src/clock_animator.h: the third hand and the fade.
//   pio test -d software/master -e native
#include <unity.h>
#include <string.h>
#include "../../src/clock_animator.h"

namespace {

mailbox::Motion             motion;
protocol::GlobalClockUpdate out;

// Node 0 at the moment nowMs.
protocol::ClockNodeData at(uint32_t nowMs) {
    grid_map::Map map{};
    map.nodeCount = 1;
    clock_animator::step(int64_t(nowMs) * 1000);
    clock_animator::toFrame(map, out);
    return out.nodes[0];
}

// Hands to the given angles from 1000 ms on, within 1000 ms, linear.
void moveTo(float d1, float d2, float d3, uint8_t level12, uint8_t level3, uint32_t startMs, uint32_t setMs) {
    memset(&motion, 0, sizeof(motion));
    const float deg[3] = {d1, d2, d3};
    for (int k = 0; k < 3; k++) {
        motion.hands[0][k].segments[0] = {mailbox::SEGMENT_TO_ANGLE, mailbox::CURVE_LINEAR,
                                          mailbox::DIRECTION_SHORTEST, 0, deg[k], startMs, 1000};
    }
    motion.fades[0] = {level12, level3, startMs, 1000};
    clock_animator::setMotion(motion, int64_t(setMs) * 1000);
}

void test_third_hand_hidden_at_first() {
    const auto n = at(0);
    TEST_ASSERT_EQUAL(255, n.level12);
    TEST_ASSERT_EQUAL(0, n.level3);
}

void test_fade_runs_with_the_movement() {
    at(0);
    moveTo(90, 180, 100, 0, 255, 1000, 0);
    TEST_ASSERT_EQUAL(0, at(900).level3);          // not started
    TEST_ASSERT_EQUAL(255, at(900).level12);
    const auto half = at(1500);
    TEST_ASSERT_INT_WITHIN(1, 128, half.level3);
    TEST_ASSERT_INT_WITHIN(1, 128, half.level12);
    TEST_ASSERT_EQUAL(500, half.angle3DeciDeg);
    const auto end = at(2000);
    TEST_ASSERT_EQUAL(255, end.level3);
    TEST_ASSERT_EQUAL(0, end.level12);
    TEST_ASSERT_EQUAL(1000, end.angle3DeciDeg);
    TEST_ASSERT_EQUAL(255, at(9000).level3);       // stays
}

// A new motion in the middle of a fade goes on from there: no flicker.
void test_new_motion_starts_from_current_level() {
    at(0);
    moveTo(90, 180, 90, 255, 200, 1000, 0);
    const uint8_t before = at(1500).level3;
    moveTo(0, 0, 0, 255, 0, 1500, 1500);
    TEST_ASSERT_INT_WITHIN(1, before, at(1501).level3);
    TEST_ASSERT_EQUAL(0, at(2500).level3);
}

// The motion arrives 300 ms late: fade and movement still end together.
void test_late_motion() {
    at(0);
    moveTo(90, 90, 90, 0, 0, 1000, 1300);
    TEST_ASSERT_INT_WITHIN(1, 128, at(1800).level12);
    TEST_ASSERT_EQUAL(450, at(1800).angle1DeciDeg);
    TEST_ASSERT_EQUAL(0, at(2300).level12);
    TEST_ASSERT_EQUAL(900, at(2300).angle1DeciDeg);
}

// The replica gets the angles by grid position, the bus by address.
void test_shown_by_grid_position() {
    at(0);
    memset(&motion, 0, sizeof(motion));
    motion.hands[5][0].segments[0] = {mailbox::SEGMENT_TO_ANGLE, mailbox::CURVE_LINEAR,
                                      mailbox::DIRECTION_SHORTEST, 0, 90, 0, 0};
    clock_animator::setMotion(motion, 0);
    clock_animator::step(1000000);
    grid_map::Map map{};
    map.nodeCount      = 1;
    map.gridIndexOf[0] = 5;
    clock_animator::toFrame(map, out);
    mailbox::Shown shown;
    clock_animator::toShown(shown);
    TEST_ASSERT_EQUAL(900, out.nodes[0].angle1DeciDeg);
    TEST_ASSERT_EQUAL(900, shown.nodes[5].angle1DeciDeg);
    TEST_ASSERT_EQUAL(0, shown.nodes[0].angle1DeciDeg);
}

}  // namespace

void setUp() { clock_animator::begin(); }
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_third_hand_hidden_at_first);
    RUN_TEST(test_fade_runs_with_the_movement);
    RUN_TEST(test_new_motion_starts_from_current_level);
    RUN_TEST(test_late_motion);
    RUN_TEST(test_shown_by_grid_position);
    return UNITY_END();
}
