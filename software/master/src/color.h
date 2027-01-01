#pragma once
#include <stdint.h>

// Colors: the displays use RGB565, people and web pages write "ffffff".
// No hardware.

namespace color {

// "ffa500" or "#ffa500" -> RGB565. False if it is not such a color.
bool parse(const char* text, uint16_t* rgb565);

// RGB565 -> "ffa500". out needs 7 bytes.
void toHex(uint16_t rgb565, char out[7]);

}  // namespace color
