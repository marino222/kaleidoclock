#pragma once
#include <stdint.h>
#include "box.h"        // geometry::Box
#include "mailbox.h"    // mailbox::ElementContent
#include "protocol.h"   // protocol::WidgetInitData, MAX_QR_TEXT

// The rules of ELEMENT_QR: its text and its place. Without hardware, so it is
// tested on the PC. widget_view encodes and draws the code.

namespace qr {

constexpr int16_t MARGIN_MODULES = 2;   // light border on every side

// Joins the content of element `index` and its params[1] following elements
// into `out` (MAX_QR_TEXT + 1 bytes, ends with 0). Returns the length.
// 0 = draw nothing: a part has no content yet or is missing, or it is too long.
uint8_t collectText(const protocol::WidgetInitData& form, const mailbox::ElementContent content[],
                    uint8_t index, char* out);

// A change in a following element must redraw its code: sets the bit of every
// QR element that has a changed part.
uint8_t addOwners(const protocol::WidgetInitData& form, uint8_t changed);

// The square of a code with `modules` modules per side, margin included,
// centred on (x, y). Empty if it does not fit on the round display of
// `diameter` pixels.
geometry::Box place(int16_t x, int16_t y, uint8_t modules, uint8_t pixelsPerModule,
                    int16_t diameter);

}  // namespace qr
