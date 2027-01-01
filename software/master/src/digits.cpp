#include "digits.h"

namespace digits {

namespace {

// How a dial is written in the table below.
constexpr Dial two(uint16_t a, uint16_t b)               { return {a, b, 0, false, false}; }
constexpr Dial three(uint16_t a, uint16_t b, uint16_t c) { return {a, b, c, true, false}; }

constexpr uint16_t REST_DEG = 225;   // lower left
constexpr Dial     UNUSED   = {REST_DEG, REST_DEG, 0, false, true};

constexpr uint8_t DIGIT_COLUMNS = 2;

// Per digit 6 dials, row by row: top left, top right, middle left, ...
// 0 = up, 90 = right, 180 = down, 270 = left. The same angle twice: the end of a line.
constexpr Dial SHAPES[10][DIGIT_COLUMNS * ROWS] = {
    {two(90, 180),  two(270, 180), two(0, 180),        two(0, 180),        two(0, 90),  two(0, 270)},     // 0
    {UNUSED,        two(180, 180), UNUSED,             two(0, 180),        UNUSED,      two(0, 0)},       // 1
    {two(90, 90),   two(270, 180), two(90, 180),       two(270, 0),        two(0, 90),  two(270, 270)},   // 2
    {two(90, 90),   two(270, 180), two(90, 90),        three(0, 180, 270), two(90, 90), two(0, 270)},     // 3
    {two(180, 180), two(180, 180), two(0, 90),         three(0, 180, 270), UNUSED,      two(0, 0)},       // 4
    {two(90, 180),  two(270, 270), two(0, 90),         two(270, 180),      two(90, 90), two(0, 270)},     // 5
    {two(90, 180),  two(270, 270), three(0, 180, 90),  two(270, 180),      two(0, 90),  two(0, 270)},     // 6
    {two(90, 90),   two(270, 180), UNUSED,             two(0, 180),        UNUSED,      two(0, 0)},       // 7
    {two(90, 180),  two(270, 180), three(90, 180, 0),  three(270, 180, 0), two(0, 90),  two(0, 270)},     // 8
    {two(90, 180),  two(270, 180), two(0, 90),         three(0, 180, 270), two(90, 90), two(0, 270)},     // 9
};

}  // namespace

Dial at(uint8_t hour, uint8_t minute, uint8_t x, uint8_t y) {
    if (hour > 23 || minute > 59 || x >= COLUMNS || y >= ROWS) return UNUSED;
    const uint8_t shown[] = {uint8_t(hour / 10), uint8_t(hour % 10), uint8_t(minute / 10), uint8_t(minute % 10)};
    return SHAPES[shown[x / DIGIT_COLUMNS]][y * DIGIT_COLUMNS + x % DIGIT_COLUMNS];
}

}  // namespace digits
