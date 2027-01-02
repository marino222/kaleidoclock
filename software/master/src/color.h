#pragma once
#include <stdint.h>

// Colors: the displays use RGB565, people and web pages write "ffffff".
// No hardware.

namespace color {

// "ffa500" or "#ffa500" -> RGB565. False if it is not such a color.
bool parse(const char* text, uint16_t* rgb565);

// RGB565 -> "ffa500". out needs 7 bytes.
void toHex(uint16_t rgb565, char out[7]);

// From one color to another across the whole clock. Every display has one color.
// 16 bit, so that settings::Look has no padding.
enum Gradient : uint16_t {
    GRADIENT_NONE     = 0,
    GRADIENT_RIGHT    = 1,   // from the left to the right
    GRADIENT_DOWN     = 2,   // from the top to the bottom
    GRADIENT_DIAGONAL = 3,   // from the top left to the lower right
    GRADIENT_CENTRE   = 4    // from the centre outwards
};
const char* name(Gradient g);                       // "none", "right", "down", "diagonal", "centre"
bool        fromName(const char* text, Gradient* out);

// The color of the display at column x, row y. `first` if there is no gradient.
// travelled 0..1: the gradient moves through the clock, and back in mirrored form, so
// there is never a hard edge. At 1 it looks as at 0 again.
uint16_t at(Gradient g, uint16_t first, uint16_t last, uint8_t x, uint8_t y, uint8_t width, uint8_t height,
            float travelled = 0);

}  // namespace color
