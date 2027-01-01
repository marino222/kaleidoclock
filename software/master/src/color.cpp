#include "color.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace color {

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
