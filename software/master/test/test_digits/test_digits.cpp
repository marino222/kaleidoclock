// Unit tests for src/digits.h, on the PC:
//   pio test -d software/master -e native
#include <unity.h>
#include "../../src/digits.h"

void setUp() {}
void tearDown() {}

namespace {

// The dial of a single digit: shown as the last digit of 00:0d.
digits::Dial dial(uint8_t digit, uint8_t x, uint8_t y) { return digits::at(0, digit, 6 + x, y); }

bool pointsTo(const digits::Dial& d, uint16_t deg) {
    return !d.unused && (d.deg1 == deg || d.deg2 == deg || (d.hasThird && d.deg3 == deg));
}

// Every digit is on its place: 12:34 has the 1 at columns 0..1, the 4 at 6..7.
void test_digit_places() {
    for (uint8_t y = 0; y < digits::ROWS; y++) {
        for (uint8_t x = 0; x < 2; x++) {
            for (uint8_t place = 0; place < 4; place++) {
                const digits::Dial shown = digits::at(12, 34, place * 2 + x, y);
                const digits::Dial want  = dial(place + 1, x, y);
                TEST_ASSERT_EQUAL(want.deg1, shown.deg1);
                TEST_ASSERT_EQUAL(want.deg2, shown.deg2);
                TEST_ASSERT_EQUAL(want.hasThird, shown.hasThird);
                TEST_ASSERT_EQUAL(want.unused, shown.unused);
            }
        }
    }
}

// With the third hand no line ends at the edge between two dials: where one
// dial points to its neighbour, the neighbour points back. And none leaves the digit.
void test_lines_are_closed() {
    for (uint8_t d = 0; d < 10; d++) {
        for (uint8_t y = 0; y < 3; y++) {
            TEST_ASSERT_EQUAL_MESSAGE(pointsTo(dial(d, 0, y), 90), pointsTo(dial(d, 1, y), 270), "left-right");
            TEST_ASSERT_FALSE(pointsTo(dial(d, 0, y), 270));
            TEST_ASSERT_FALSE(pointsTo(dial(d, 1, y), 90));
        }
        for (uint8_t x = 0; x < 2; x++) {
            for (uint8_t y = 0; y < 2; y++) {
                TEST_ASSERT_EQUAL_MESSAGE(pointsTo(dial(d, x, y), 180), pointsTo(dial(d, x, y + 1), 0), "top-bottom");
            }
            TEST_ASSERT_FALSE(pointsTo(dial(d, x, 0), 0));
            TEST_ASSERT_FALSE(pointsTo(dial(d, x, 2), 180));
        }
    }
}

// Unused dials only in 1, 4 and 7, a third hand only in 3, 4, 6, 8 and 9.
void test_unused_and_third() {
    const uint8_t unused[10] = {0, 3, 0, 0, 1, 0, 0, 2, 0, 0};
    const uint8_t third[10]  = {0, 0, 0, 1, 1, 0, 1, 0, 2, 1};
    for (uint8_t d = 0; d < 10; d++) {
        uint8_t u = 0, t = 0;
        for (uint8_t i = 0; i < 6; i++) {
            u += dial(d, i % 2, i / 2).unused;
            t += dial(d, i % 2, i / 2).hasThird;
        }
        TEST_ASSERT_EQUAL(unused[d], u);
        TEST_ASSERT_EQUAL(third[d], t);
    }
}

void test_out_of_range() {
    TEST_ASSERT_TRUE(digits::at(24, 0, 0, 0).unused);
    TEST_ASSERT_TRUE(digits::at(0, 60, 0, 0).unused);
    TEST_ASSERT_TRUE(digits::at(0, 0, 8, 0).unused);
    TEST_ASSERT_TRUE(digits::at(0, 0, 0, 3).unused);
    TEST_ASSERT_EQUAL(225, digits::at(24, 0, 0, 0).deg1);
}

}  // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_digit_places);
    RUN_TEST(test_lines_are_closed);
    RUN_TEST(test_unused_and_third);
    RUN_TEST(test_out_of_range);
    return UNITY_END();
}
