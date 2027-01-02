// Unit tests for the parts of settings without hardware.
// Run: pio test -d software/master -e native
#include <unity.h>
#include <stdlib.h>
#include "color.h"
#include "settings.h"

void setUp() {}
void tearDown() {}

// --- gridSize ---

void test_grid_2x2() {
    const uint8_t rows[] = {2, 2};
    uint8_t w = 0, h = 0;
    TEST_ASSERT_EQUAL(settings::OK, settings::gridSize(rows, 2, false, &w, &h));
    TEST_ASSERT_EQUAL(2, w);
    TEST_ASSERT_EQUAL(2, h);
}

void test_grid_uneven_rows_use_the_longest() {
    const uint8_t rows[] = {3, 1, 2};
    uint8_t w = 0, h = 0;
    TEST_ASSERT_EQUAL(settings::OK, settings::gridSize(rows, 3, false, &w, &h));
    TEST_ASSERT_EQUAL(3, w);
    TEST_ASSERT_EQUAL(3, h);
}

void test_grid_vertical_swaps() {
    const uint8_t rows[] = {4, 4};
    uint8_t w = 0, h = 0;
    TEST_ASSERT_EQUAL(settings::OK, settings::gridSize(rows, 2, true, &w, &h));
    TEST_ASSERT_EQUAL(2, w);
    TEST_ASSERT_EQUAL(4, h);
}

void test_grid_72_fits() {
    uint8_t rows[8];
    for (uint8_t& r : rows) r = 9;   // 9 x 8 = 72
    uint8_t w = 0, h = 0;
    TEST_ASSERT_EQUAL(settings::OK, settings::gridSize(rows, 8, false, &w, &h));
    TEST_ASSERT_EQUAL(9, w);
    TEST_ASSERT_EQUAL(8, h);
}

void test_grid_more_than_72_positions_refused() {
    const uint8_t rows[] = {72, 1};   // 73 nodes, but 144 positions
    uint8_t w = 0, h = 0;
    TEST_ASSERT_EQUAL(settings::ERR_TOO_BIG, settings::gridSize(rows, 2, false, &w, &h));
}

void test_grid_bad_rows_refused() {
    const uint8_t rows[] = {2, 0};
    uint8_t w = 0, h = 0;
    TEST_ASSERT_EQUAL(settings::ERR_RANGE, settings::gridSize(rows, 2, false, &w, &h));
    TEST_ASSERT_EQUAL(settings::ERR_RANGE, settings::gridSize(rows, 0, false, &w, &h));
}

void test_sizes() {
    TEST_ASSERT_TRUE(settings::isSize(8, 3));
    TEST_ASSERT_TRUE(settings::isSize(6, 8));
    TEST_ASSERT_TRUE(settings::isSize(12, 6));
    TEST_ASSERT_TRUE(settings::isSize(6, 12));
    TEST_ASSERT_FALSE(settings::isSize(3, 8));
    TEST_ASSERT_FALSE(settings::isSize(2, 2));
    TEST_ASSERT_FALSE(settings::isSize(9, 8));
}

// --- brightnessToDuty ---

void test_duty_ends() {
    TEST_ASSERT_EQUAL(0, settings::brightnessToDuty(0));
    TEST_ASSERT_EQUAL(255, settings::brightnessToDuty(100));
    TEST_ASSERT_EQUAL(255, settings::brightnessToDuty(200));   // clamped
}

void test_duty_gamma() {
    TEST_ASSERT_EQUAL(55, settings::brightnessToDuty(50));    // 0.5^2.2 * 255 = 55.49
    TEST_ASSERT_EQUAL(116, settings::brightnessToDuty(70));   // 0.7^2.2 * 255 = 116.3
}

void test_duty_1_percent_stays_on() {
    TEST_ASSERT_EQUAL(1, settings::brightnessToDuty(1));
}

// --- toMailbox ---

void test_to_mailbox_defaults() {
    const mailbox::Settings s = settings::toMailbox(settings::DEFAULTS);
    TEST_ASSERT_EQUAL(8, s.rowCount);
    TEST_ASSERT_EQUAL(3, s.rowLengths[0]);
    TEST_ASSERT_EQUAL(3, s.rowLengths[7]);
    TEST_ASSERT_EQUAL(8, s.gridWidth);
    TEST_ASSERT_EQUAL(3, s.gridHeight);
    TEST_ASSERT_EQUAL(0, s.display.rotation);
    TEST_ASSERT_EQUAL(116, s.display.brightness);
    TEST_ASSERT_EQUAL(5, s.repeatS);
}

// --- night ---

void test_night_over_midnight() {
    const settings::Night n = {1, 22, 30, 7, 0, 10, 1};
    TEST_ASSERT_FALSE(settings::isNight(n, 22, 29));
    TEST_ASSERT_TRUE(settings::isNight(n, 22, 30));
    TEST_ASSERT_TRUE(settings::isNight(n, 0, 0));
    TEST_ASSERT_TRUE(settings::isNight(n, 6, 59));
    TEST_ASSERT_FALSE(settings::isNight(n, 7, 0));
    TEST_ASSERT_FALSE(settings::isNight(n, 12, 0));
}

void test_night_within_a_day() {
    const settings::Night n = {1, 13, 0, 14, 15, 10, 1};
    TEST_ASSERT_FALSE(settings::isNight(n, 12, 59));
    TEST_ASSERT_TRUE(settings::isNight(n, 13, 0));
    TEST_ASSERT_TRUE(settings::isNight(n, 14, 14));
    TEST_ASSERT_FALSE(settings::isNight(n, 14, 15));
    TEST_ASSERT_FALSE(settings::isNight(n, 0, 0));
}

// --- gradients ---

void test_gradient_ends_exactly() {
    const uint16_t a = 0xFE34, b = 0x1ADF;
    TEST_ASSERT_EQUAL_HEX16(a, color::at(color::GRADIENT_NONE, a, b, 7, 2, 8, 3));
    TEST_ASSERT_EQUAL_HEX16(a, color::at(color::GRADIENT_RIGHT, a, b, 0, 2, 8, 3));
    TEST_ASSERT_EQUAL_HEX16(b, color::at(color::GRADIENT_RIGHT, a, b, 7, 0, 8, 3));
    TEST_ASSERT_EQUAL_HEX16(a, color::at(color::GRADIENT_DOWN, a, b, 7, 0, 8, 3));
    TEST_ASSERT_EQUAL_HEX16(b, color::at(color::GRADIENT_DOWN, a, b, 0, 2, 8, 3));
    TEST_ASSERT_EQUAL_HEX16(a, color::at(color::GRADIENT_DIAGONAL, a, b, 0, 0, 8, 3));
    TEST_ASSERT_EQUAL_HEX16(b, color::at(color::GRADIENT_DIAGONAL, a, b, 7, 2, 8, 3));
    TEST_ASSERT_EQUAL_HEX16(b, color::at(color::GRADIENT_CENTRE, a, b, 0, 0, 8, 3));
    TEST_ASSERT_EQUAL_HEX16(b, color::at(color::GRADIENT_CENTRE, a, b, 7, 2, 8, 3));
}

void test_gradient_middle() {
    TEST_ASSERT_EQUAL_HEX16(0x8410, color::at(color::GRADIENT_DOWN, 0x0000, 0xFFFF, 3, 1, 8, 3));
    TEST_ASSERT_EQUAL_HEX16(0x0000, color::at(color::GRADIENT_CENTRE, 0x0000, 0xFFFF, 1, 1, 3, 3));
}

// --- moving gradient ---

const color::Gradient GRADIENTS[] = {color::GRADIENT_RIGHT, color::GRADIENT_DOWN,
                                     color::GRADIENT_DIAGONAL, color::GRADIENT_CENTRE};

// Largest difference of one channel, in RGB565 steps.
int stepsApart(uint16_t a, uint16_t b) {
    const int r = abs((a >> 11) - (b >> 11)), g = abs((a >> 5 & 63) - (b >> 5 & 63)), bl = abs((a & 31) - (b & 31));
    return r > g ? (r > bl ? r : bl) : (g > bl ? g : bl);
}

void test_travelled_0_and_1_as_without() {
    const uint16_t a = 0xFE34, b = 0x1ADF;
    for (color::Gradient g : GRADIENTS) {
        for (uint8_t y = 0; y < 3; y++) {
            for (uint8_t x = 0; x < 8; x++) {
                const uint16_t still = color::at(g, a, b, x, y, 8, 3);
                TEST_ASSERT_EQUAL_HEX16(still, color::at(g, a, b, x, y, 8, 3, 0));
                TEST_ASSERT_EQUAL_HEX16(still, color::at(g, a, b, x, y, 8, 3, 1));
            }
        }
    }
}

void test_travelled_without_gradient() {
    for (float t : {0.0f, 0.25f, 0.5f, 0.9f, 1.0f}) {
        TEST_ASSERT_EQUAL_HEX16(0xFE34, color::at(color::GRADIENT_NONE, 0xFE34, 0x1ADF, 7, 2, 8, 3, t));
    }
}

void test_travelled_half_is_mirrored() {
    const uint16_t a = 0xFE34, b = 0x1ADF;
    for (uint8_t y = 0; y < 3; y++) {
        TEST_ASSERT_EQUAL_HEX16(b, color::at(color::GRADIENT_RIGHT, a, b, 0, y, 8, 3, 0.5f));
        TEST_ASSERT_EQUAL_HEX16(a, color::at(color::GRADIENT_RIGHT, a, b, 7, y, 8, 3, 0.5f));
        for (uint8_t x = 0; x < 8; x++) {
            TEST_ASSERT_LESS_OR_EQUAL_INT(1, stepsApart(color::at(color::GRADIENT_RIGHT, a, b, 7 - x, y, 8, 3),
                                                        color::at(color::GRADIENT_RIGHT, a, b, x, y, 8, 3, 0.5f)));
        }
    }
}

// In 500 steps once through, black to white: the largest difference there is.
void test_travelled_without_jumps() {
    for (color::Gradient g : GRADIENTS) {
        for (uint8_t y = 0; y < 3; y++) {
            for (uint8_t x = 0; x < 8; x++) {
                uint16_t before = color::at(g, 0x0000, 0xFFFF, x, y, 8, 3, 0);
                for (int i = 1; i <= 500; i++) {
                    const uint16_t now = color::at(g, 0x0000, 0xFFFF, x, y, 8, 3, i / 500.0f);
                    TEST_ASSERT_LESS_OR_EQUAL_INT(2, stepsApart(before, now));
                    before = now;
                }
            }
        }
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_grid_2x2);
    RUN_TEST(test_sizes);
    RUN_TEST(test_grid_uneven_rows_use_the_longest);
    RUN_TEST(test_grid_vertical_swaps);
    RUN_TEST(test_grid_72_fits);
    RUN_TEST(test_grid_more_than_72_positions_refused);
    RUN_TEST(test_grid_bad_rows_refused);
    RUN_TEST(test_duty_ends);
    RUN_TEST(test_duty_gamma);
    RUN_TEST(test_duty_1_percent_stays_on);
    RUN_TEST(test_to_mailbox_defaults);
    RUN_TEST(test_night_over_midnight);
    RUN_TEST(test_night_within_a_day);
    RUN_TEST(test_gradient_ends_exactly);
    RUN_TEST(test_gradient_middle);
    RUN_TEST(test_travelled_0_and_1_as_without);
    RUN_TEST(test_travelled_without_gradient);
    RUN_TEST(test_travelled_half_is_mirrored);
    RUN_TEST(test_travelled_without_jumps);
    return UNITY_END();
}
