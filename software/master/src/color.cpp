#include "color.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace color {

namespace {

constexpr const char* NAMES[] = {"none", "right", "down", "diagonal", "centre"};

// 0 = the first color, 1 = the last one.
float share(Gradient g, uint8_t x, uint8_t y, uint8_t width, uint8_t height) {
    const float right = width > 1 ? float(x) / (width - 1) : 0, down = height > 1 ? float(y) / (height - 1) : 0;
    const float half  = hypotf(width - 1, height - 1) / 2;
    switch (g) {
        case GRADIENT_RIGHT:    return right;
        case GRADIENT_DOWN:     return down;
        case GRADIENT_DIAGONAL: return (right + down) / 2;
        case GRADIENT_CENTRE:   return half > 0 ? hypotf(x - (width - 1) / 2.0f, y - (height - 1) / 2.0f) / half : 0;
        default:                return 0;
    }
}

// Between two values of `bits` bits that start at bit `shift`.
uint16_t between(uint16_t a, uint16_t b, float p, uint8_t shift, uint8_t bits) {
    const int mask = (1 << bits) - 1, from = a >> shift & mask, to = b >> shift & mask;
    return uint16_t(lroundf(from + (to - from) * p)) << shift;
}

}  // namespace

const char* name(Gradient g) { return g <= GRADIENT_CENTRE ? NAMES[g] : nullptr; }

bool fromName(const char* text, Gradient* out) {
    for (uint8_t g = 0; text != nullptr && g <= GRADIENT_CENTRE; g++) {
        if (strcmp(text, NAMES[g]) == 0) { *out = Gradient(g); return true; }
    }
    return false;
}

uint16_t at(Gradient g, uint16_t first, uint16_t last, uint8_t x, uint8_t y, uint8_t width, uint8_t height, float travelled) {
    if (g == GRADIENT_NONE) return first;
    // A triangle wave with a period of 2: 0..1 is the gradient, 1..2 its mirror image.
    float p = share(g, x, y, width, height) - 2 * travelled;
    p -= 2 * floorf(p / 2);
    if (p > 1) p = 2 - p;
    return between(first, last, p, 11, 5) | between(first, last, p, 5, 6) | between(first, last, p, 0, 5);
}

bool parse(const char* text, uint16_t* rgb565) {
    if (text == nullptr) return false;
    if (*text == '#') text++;
    if (strlen(text) != 6 || strspn(text, "0123456789abcdefABCDEF") != 6) return false;
    const uint32_t c = strtoul(text, nullptr, 16);
    // To the nearest step the display has, not simply cut off.
    const uint32_t r = ((c >> 16) * 31 + 127) / 255;
    const uint32_t g = ((c >> 8 & 255) * 63 + 127) / 255;
    const uint32_t b = ((c & 255) * 31 + 127) / 255;
    *rgb565 = uint16_t(r << 11 | g << 5 | b);
    return true;
}

void toHex(uint16_t c, char out[7]) {
    const unsigned r = c >> 11, g = (c >> 5) & 63, b = c & 31;
    snprintf(out, 7, "%02x%02x%02x", (r * 255 + 15) / 31, (g * 255 + 31) / 63, (b * 255 + 15) / 31);
}

}  // namespace color
